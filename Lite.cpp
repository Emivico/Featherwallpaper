#define _WIN32_WINNT 0x0A00
#define WINVER 0x0A00
#define _UNICODE
#include "DesktopHost.h"
#include "Frames.h"
#include "FeatherPanel.h"
#include <shellapi.h>
#include <commdlg.h>
#include <shlobj.h>
#include <wtsapi32.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

using std::wstring;
constexpr UINT FrameTimer=1, MonitorTimer=2, ImportTimer=3, TrayMessage=WM_APP+1, OpenPanel=WM_APP+42;
constexpr ULONGLONG MaxImportMs=5ull*60*1000, MinFreeImportBytes=512ull*1024*1024;
constexpr wchar_t PanelClass[]=L"CanliDuvar.Light.Panel";
const GUID DisplayState={0x6fe69556,0x704a,0x47a0,{0x8f,0x24,0xc2,0x8d,0x93,0x6f,0xda,0x47}};
HINSTANCE instance;
HWND panel;
HPOWERNOTIFY powerRegistration;
UINT taskbarCreated;
DesktopHost desktop;
FeatherPanel ui;
ComPtr<IWICImagingFactory> imaging;
std::unique_ptr<Frames> video;
HANDLE importJob, importer, pickerProcess;
wstring directory, source, sourceStamp, importing, importStamp, warning;
wstring statusText=L"The first import creates a local playback copy.";
int slot;
bool fill=true, onBattery=true, manual, locked, screenOff, suspended, playing;
ULONGLONG started, offset, importStarted;

wstring Quoted(const wstring& s) { return L"\""+s+L"\""; }
wstring Base(const wstring& s) { return s.substr(s.find_last_of(L"\\/")+1); }
wstring Cache(int index) { return directory+(index ? L"\\video-b.avi" : L"\\video-a.avi"); }
wstring Partial() { return directory+L"\\import.tmp"; }
wstring Stamp(const wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&data) || (data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)) return {};
    return std::to_wstring(data.ftLastWriteTime.dwHighDateTime)+L"-"+std::to_wstring(data.ftLastWriteTime.dwLowDateTime)+L"-"+
           std::to_wstring(data.nFileSizeHigh)+L"-"+std::to_wstring(data.nFileSizeLow);
}
PanelState BuildState() {
    PanelState s;
    s.hasVideo=(video!=nullptr);
    s.filename=video ? Base(source) : L"";
    s.status=statusText;
    s.paused=manual;
    s.fill=fill;
    s.battery=onBattery;
    s.canRemove=(video!=nullptr || importer!=nullptr);
    return s;
}
void PushState() { ui.SetState(BuildState()); }
void Status(const wstring& s) { statusText=s; PushState(); }
wstring Ini(const wchar_t* key,const wchar_t* fallback=L"") {
    std::vector<wchar_t> value(32768);
    GetPrivateProfileStringW(L"Wallpaper",key,fallback,value.data(),value.size(),(directory+L"\\lite.ini").c_str());
    return value.data();
}
bool Save() {
    wstring temp=directory+L"\\lite.new";
    DeleteFileW(temp.c_str());
    HANDLE file=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE) return false;
    wstring data=L"\ufeff[Wallpaper]\r\nPath="+source+L"\r\nStamp="+sourceStamp+L"\r\nSlot="+std::to_wstring(slot)+
                 L"\r\nFill="+(fill?L"1":L"0")+L"\r\nBattery="+(onBattery?L"1":L"0")+L"\r\n";
    DWORD length=DWORD(data.size()*sizeof(wchar_t)),written=0;
    bool ok=WriteFile(file,data.data(),length,&written,nullptr) && written==length;
    CloseHandle(file);
    return ok && MoveFileExW(temp.c_str(),(directory+L"\\lite.ini").c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}
void PaintVideo() {
    if(desktop.Valid()) RedrawWindow(desktop.window,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_NOERASE);
}
void StopClock() {
    if(playing) offset+=GetTickCount64()-started;
    playing=false;
    KillTimer(panel,FrameTimer);
}
void FrameTick() {
    if(!playing || !video) return;
    double elapsed=double(offset+GetTickCount64()-started);
    double frameNumber=elapsed*video->fps/1000.0;
    LONG index=LONG(static_cast<ULONGLONG>(frameNumber)%video->count);
    if(index!=video->current) {
        if(!video->Decode(index,imaging.Get())) {
            StopClock(); manual=true; warning=L"Could not read a cached frame. Select the MP4 again.";
            Status(warning); return;
        }
        PaintVideo();
    }
    double next=(std::floor(frameNumber)+1)*1000.0/video->fps;
    double remaining=next-double(offset+GetTickCount64()-started);
    SetTimer(panel,FrameTimer,UINT(std::max(10.0,std::ceil(remaining))),nullptr);
}
void Refresh() {
    const wchar_t* reason=L"Choose an MP4 or drop it here.";
    if(video) {
        SYSTEM_POWER_STATUS power{};
        bool battery=GetSystemPowerStatus(&power) && power.ACLineStatus==0;
        if(manual) reason=L"Paused manually.";
        else if(locked||screenOff||suspended) reason=L"Paused while the display or session is inactive.";
        else if(onBattery&&battery) reason=L"Paused on battery power.";
        else if(DesktopCovered()) reason=L"Paused while the desktop is covered.";
        else if(!desktop.Attach(instance)) reason=L"Waiting for the Windows desktop...";
        else reason=nullptr;
        if(reason) StopClock();
        else if(!playing) { started=GetTickCount64(); playing=true; PaintVideo(); FrameTick(); }
    }
    if(importer) Status(L"Preparing the video for playback...");
    else if(!warning.empty()) Status(warning);
    else Status(reason?reason:L"Playing on the desktop (muted, looping)");
}
void CancelImport() {
    KillTimer(panel,ImportTimer);
    if(importJob) { CloseHandle(importJob); importJob=nullptr; }
    if(importer) { WaitForSingleObject(importer,3000); CloseHandle(importer); importer=nullptr; }
    DeleteFileW(Partial().c_str());
    importing.clear();
    importStarted=0;
}
bool LocalPath(const wstring& path) {
    if(path.size()<4 || path.size()>32760 || path[1]!=L':' || path[2]!=L'\\' ||
       !((path[0]>=L'A' && path[0]<=L'Z') || (path[0]>=L'a' && path[0]<=L'z'))) return false;
    if(path.find_first_of(L"/:\"<>|?*",2)!=wstring::npos ||
       std::any_of(path.begin(),path.end(),[](wchar_t ch){return ch<32;})) return false;
    UINT drive=GetDriveTypeW(path.substr(0,3).c_str());
    if(drive!=DRIVE_FIXED && drive!=DRIVE_REMOVABLE && drive!=DRIVE_RAMDISK) return false;
    for(size_t start=3; start<path.size();) {
        size_t end=path.find(L'\\',start);
        wstring part=path.substr(start,end-start);
        if(part.empty() || part.back()==L'.' || part.back()==L' ') return false;
        WIN32_FIND_DATAW info{};
        HANDLE entry=FindFirstFileW(path.substr(0,end).c_str(),&info);
        if(entry==INVALID_HANDLE_VALUE) return false;
        FindClose(entry);
        if((info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(info.dwReserved0)) return false;
        if(end==wstring::npos) return true;
        start=end+1;
    }
    return false;
}

wstring FindFFmpeg() {
    wchar_t folder[MAX_PATH];
    for(int id : {CSIDL_PROGRAM_FILES,CSIDL_LOCAL_APPDATA}) {
        if(FAILED(SHGetFolderPathW(nullptr,id,nullptr,0,folder))) continue;
        if(id==CSIDL_PROGRAM_FILES) {
            wstring installed=wstring(folder)+L"\\FFmpeg\\bin\\ffmpeg.exe";
            if(LocalPath(installed)) return installed;
        }
        wstring root=wstring(folder)+(id==CSIDL_LOCAL_APPDATA?L"\\Microsoft":L"")+L"\\WinGet\\Packages\\Gyan.FFmpeg_Microsoft.Winget.Source_8wekyb3d8bbwe";
        if(!LocalPath(root)) continue;
        WIN32_FIND_DATAW info{};
        HANDLE entries=FindFirstFileW((root+L"\\ffmpeg-*").c_str(),&info);
        if(entries==INVALID_HANDLE_VALUE) continue;
        wstring choice;
        FILETIME newest{};
        do {
            if(!(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)) continue;
            wstring binary=root+L"\\"+info.cFileName+L"\\bin\\ffmpeg.exe";
            if(LocalPath(binary) && (choice.empty() || CompareFileTime(&info.ftLastWriteTime,&newest)>0)) {
                choice=binary;
                newest=info.ftLastWriteTime;
            }
        } while(FindNextFileW(entries,&info));
        FindClose(entries);
        if(!choice.empty()) return choice;
    }
    return {};
}
bool ActivateVideo(std::unique_ptr<Frames> next) {
    if(!desktop.Attach(instance)) { warning=L"Could not attach the video to the desktop."; return false; }
    StopClock(); offset=0; manual=false; video=std::move(next); warning.clear();
    PaintVideo(); SetTimer(panel,MonitorTimer,1500,nullptr);
    return true;
}
void FinishImport() {
    if(!importer) return;
    if(WaitForSingleObject(importer,0)!=WAIT_OBJECT_0) {
        if(importStarted && GetTickCount64()-importStarted>=MaxImportMs) {
            CancelImport(); warning=L"Import timed out after 5 minutes."; Refresh(); return;
        }
        ULARGE_INTEGER available{};
        if(GetDiskFreeSpaceExW(directory.c_str(),&available,nullptr,nullptr) && available.QuadPart<MinFreeImportBytes) {
            CancelImport(); warning=L"Import stopped because free disk space is low."; Refresh();
        }
        return;
    }
    DWORD code=1;
    GetExitCodeProcess(importer,&code);
    wstring selected=importing, stamp=importStamp;
    KillTimer(panel,ImportTimer);
    CloseHandle(importer); importer=nullptr;
    CloseHandle(importJob); importJob=nullptr;
    importing.clear();
    importStarted=0;
    auto candidate=std::make_unique<Frames>();
    int nextSlot=1-slot;
    wstring dest=Cache(nextSlot);
    if(code || Stamp(selected)!=stamp || !MoveFileExW(Partial().c_str(),dest.c_str(),MOVEFILE_REPLACE_EXISTING) ||
       !LocalPath(dest) || !candidate->Open(dest.c_str(),imaging.Get())) {
        warning=L"Import failed. Check the video and available disk space.";
        candidate.reset(); DeleteFileW(Partial().c_str()); DeleteFileW(dest.c_str());
    } else if(ActivateVideo(std::move(candidate))) {
        source=selected; sourceStamp=stamp; slot=nextSlot;
        if(Save()) DeleteFileW(Cache(1-slot).c_str());
        else warning=L"Wallpaper applied. Settings could not be saved.";
    }
    Refresh();
}
void OpenMP4(const wstring& path) {
    wstring stamp=LocalPath(path) ? Stamp(path) : L"";
    if(path.size()<4 || _wcsicmp(path.c_str()+path.size()-4,L".mp4") || stamp.empty()) {
        warning=L"Choose a local MP4 file."; Refresh(); return;
    }
    CancelImport();
    if(video && source==path && sourceStamp==stamp && warning.empty()) { manual=false; Refresh(); return; }
    wstring exe=FindFFmpeg();
    if(exe.empty()) { warning=L"Install Gyan.FFmpeg with WinGet to import videos."; Refresh(); return; }
    wstring filter=L"scale=trunc(iw*sar/2)*2:trunc(ih/2)*2,setsar=1,scale=w='min(iw,if(gte(iw,ih),1920,1080))':h='min(ih,if(gte(iw,ih),1080,1920))':force_original_aspect_ratio=decrease:force_divisible_by=2,setsar=1";
    wstring cmd=Quoted(exe)+L" -hide_banner -nostdin -v error -xerror -n -protocol_whitelist file -f mov -enable_drefs 0 -use_absolute_path 0 -max_pixels 67108864 -threads 2 -i "+Quoted(path)+
        L" -map 0:v:0 -an -sn -dn -filter_threads 1 -vf "+Quoted(filter)+L" -fpsmax 24 -fps_mode cfr -c:v mjpeg -threads 2 -q:v 2 -pix_fmt yuvj420p -fs 850M -f avi "+Quoted(Partial());
    wchar_t windows[MAX_PATH], system[MAX_PATH];
    UINT nw=GetWindowsDirectoryW(windows,MAX_PATH), ns=GetSystemDirectoryW(system,MAX_PATH);
    if(!nw || nw>=MAX_PATH || !ns || ns>=MAX_PATH) {
        warning=L"Could not locate the Windows system folder."; Refresh(); return;
    }
    wstring environment=L"SystemRoot="+wstring(windows);
    environment.push_back(L'\0');
    environment+=L"TEMP="+directory;
    environment.push_back(L'\0');
    environment+=L"TMP="+directory;
    environment.push_back(L'\0');
    importJob=CreateJobObjectW(nullptr,nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE|JOB_OBJECT_LIMIT_ACTIVE_PROCESS|JOB_OBJECT_LIMIT_PROCESS_MEMORY;
    limits.BasicLimitInformation.ActiveProcessLimit=1;
    limits.ProcessMemoryLimit=1024ull*1024*1024;
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION child{};
    bool ok=importJob && SetInformationJobObject(importJob,JobObjectExtendedLimitInformation,&limits,sizeof(limits)) &&
        CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW|CREATE_SUSPENDED|BELOW_NORMAL_PRIORITY_CLASS|CREATE_UNICODE_ENVIRONMENT,environment.data(),system,&startup,&child);
    if(ok) {
        ok=AssignProcessToJobObject(importJob,child.hProcess) && ResumeThread(child.hThread)!=DWORD(-1);
        if(!ok) TerminateProcess(child.hProcess,1);
        CloseHandle(child.hThread); importer=child.hProcess;
    }
    if(!ok) { CancelImport(); warning=L"Could not start the video converter."; }
    else { importing=path; importStamp=stamp; importStarted=GetTickCount64(); warning.clear(); SetTimer(panel,ImportTimer,200,nullptr); }
    Refresh();
}
void ClearVideo() {
    CancelImport(); StopClock(); KillTimer(panel,MonitorTimer);
    video.reset(); desktop.Close();
    source.clear(); sourceStamp.clear(); warning.clear(); manual=false;
    if(Save()) { DeleteFileW(Cache(0).c_str()); DeleteFileW(Cache(1).c_str()); }
    Refresh();
}
void Load() {
    fill=Ini(L"Fill",L"1")!=L"0"; onBattery=Ini(L"Battery",L"1")!=L"0";
    slot=Ini(L"Slot")==L"1"; source=Ini(L"Path"); sourceStamp=Ini(L"Stamp");
    if(GetFileAttributesW((directory+L"\\lite.ini").c_str())==INVALID_FILE_ATTRIBUTES) {
        HANDLE old=CreateFileW((directory+L"\\panel.txt").c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
        if(old!=INVALID_HANDLE_VALUE) {
            DWORD size=GetFileSize(old,nullptr),read=0;
            if(size>0 && size<131072) {
                std::vector<char> bytes(size);
                if(ReadFile(old,bytes.data(),size,&read,nullptr) && read==size) {
                    wstring lines(size,0);
                    int chars=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes.data(),read,lines.data(),size);
                    lines.resize(chars);
                    if(!lines.empty() && lines.front()==0xfeff) lines.erase(0,1);
                    lines.erase(std::remove(lines.begin(),lines.end(),L'\r'),lines.end());
                    size_t a=lines.find(L'\n'),b=a==wstring::npos?a:lines.find(L'\n',a+1);
                    if(b!=wstring::npos) {
                        source=lines.substr(0,a); fill=lines.substr(a+1,b-a-1)!=L"fit";
                        onBattery=lines.substr(b+1,2)!=L"no";
                    }
                }
            }
            CloseHandle(old);
        }
    }
    if(!source.empty()) {
        auto cached=std::make_unique<Frames>();
        wstring now=LocalPath(source) ? Stamp(source) : L"";
        if((now.empty()||now==sourceStamp) && LocalPath(Cache(slot)) && cached->Open(Cache(slot).c_str(),imaging.Get()) && ActivateVideo(std::move(cached))) Refresh();
        else OpenMP4(source);
    } else {
        PushState();
    }
}
void ShowPanel() {
    PushState();
    ui.Show();
}
void Notify(DWORD action) {
    NOTIFYICONDATAW data{sizeof(data)};
    data.hWnd=panel; data.uID=1;
    data.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP; data.uCallbackMessage=TrayMessage;
    data.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(1)); wcscpy_s(data.szTip,L"Featherwallpaper");
    Shell_NotifyIconW(action,&data);
}
bool SameProgram(HWND window) {
    DWORD pid=0;
    GetWindowThreadProcessId(window,&pid);
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!process) return false;
    wchar_t remote[32768], own[32768];
    DWORD size=32768;
    bool match=QueryFullProcessImageNameW(process,0,remote,&size) &&
        GetModuleFileNameW(nullptr,own,32768) && !_wcsicmp(remote,own);
    CloseHandle(process);
    return match;
}
void Choose(HWND owner) {
    wchar_t path[32768]{};
    OPENFILENAMEW o{sizeof(o)};
    o.hwndOwner=IsWindowVisible(owner)?owner:nullptr; o.lpstrTitle=L"Choose a wallpaper video";
    o.lpstrFilter=L"MP4 video (*.mp4)\0*.mp4\0\0"; o.lpstrFile=path; o.nMaxFile=32768;
    o.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_EXPLORER;
    if(GetOpenFileNameW(&o) && SameProgram(owner)) {
        COPYDATASTRUCT d{1,DWORD((wcslen(path)+1)*sizeof(wchar_t)),path};
        SendMessageW(owner,WM_COPYDATA,0,reinterpret_cast<LPARAM>(&d));
    }
}
void LaunchPicker() {
    if(pickerProcess) {
        if(WaitForSingleObject(pickerProcess,0)==WAIT_TIMEOUT) return;
        CloseHandle(pickerProcess); pickerProcess=nullptr;
    }
    wchar_t exe[32768]; GetModuleFileNameW(nullptr,exe,32768);
    wstring args=Quoted(exe)+L" --pick "+std::to_wstring(reinterpret_cast<UINT_PTR>(panel));
    STARTUPINFOW si{sizeof(si)}; PROCESS_INFORMATION pi{};
    if(CreateProcessW(exe,args.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi)) {
        CloseHandle(pi.hThread); pickerProcess=pi.hProcess;
    } else Choose(panel);
}
LRESULT CALLBACK VideoProc(HWND window,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_PAINT) {
        PAINTSTRUCT paint; HDC dc=BeginPaint(window,&paint); RECT area; GetClientRect(window,&area);
        if(video) video->Draw(dc,area,fill); else FillRect(dc,&area,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        EndPaint(window,&paint); return 0;
    }
    if(msg==WM_ERASEBKGND) return 1;
    if(msg==WM_NCHITTEST) return HTTRANSPARENT;
    return DefWindowProcW(window,msg,w,l);
}
LRESULT CALLBACK PanelProc(HWND window,UINT msg,WPARAM w,LPARAM l) {
    switch(msg) {
    case WM_CREATE:
        panel=window; Notify(NIM_ADD); WTSRegisterSessionNotification(window,NOTIFY_FOR_THIS_SESSION);
        powerRegistration=RegisterPowerSettingNotification(window,&DisplayState,DEVICE_NOTIFY_WINDOW_HANDLE); return 0;
    case WM_COPYDATA: {
        auto d=reinterpret_cast<COPYDATASTRUCT*>(l);
        if(d && d->dwData==1 && d->cbData>=sizeof(wchar_t) && d->cbData<=65536 && d->cbData%2==0 && d->lpData) {
            auto path=static_cast<const wchar_t*>(d->lpData);
            if(wcsnlen(path,d->cbData/2)==d->cbData/2-1) OpenMP4(path);
        } return TRUE;
    }
    case OpenPanel: ShowPanel(); return 0;
    case WM_TIMER:
        if(w==FrameTimer) FrameTick(); else if(w==ImportTimer) FinishImport(); else if(w==MonitorTimer) Refresh(); return 0;
    case WM_WTSSESSION_CHANGE: if(w==WTS_SESSION_LOCK) locked=true; if(w==WTS_SESSION_UNLOCK) locked=false; Refresh(); return 0;
    case WM_POWERBROADCAST:
        if(w==PBT_APMSUSPEND) suspended=true;
        if(w==PBT_APMRESUMEAUTOMATIC || w==PBT_APMRESUMESUSPEND) suspended=false;
        if(w==PBT_POWERSETTINGCHANGE && l) {
            auto p=reinterpret_cast<POWERBROADCAST_SETTING*>(l);
            if(IsEqualGUID(p->PowerSetting,DisplayState) && p->DataLength>=4) screenOff=p->Data[0]==0;
        } Refresh(); return TRUE;
    case WM_DISPLAYCHANGE: if(desktop.Valid()) desktop.Layout(); Refresh(); PaintVideo(); return 0;
    case TrayMessage:
        if(l==WM_LBUTTONDBLCLK) ShowPanel();
        if(l==WM_RBUTTONUP) {
            HMENU menu=CreatePopupMenu();
            AppendMenuW(menu,MF_STRING,1,L"Open Featherwallpaper"); AppendMenuW(menu,MF_STRING,2,L"Exit");
            POINT pt; GetCursorPos(&pt); SetForegroundWindow(window);
            int choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,window,nullptr);
            DestroyMenu(menu); if(choice==1) ShowPanel(); if(choice==2) DestroyWindow(window);
        } return 0;
    case WM_DESTROY:
        ui.Destroy();
        if(pickerProcess) { CloseHandle(pickerProcess); pickerProcess=nullptr; }
        CancelImport(); StopClock(); video.reset(); desktop.Close(); Notify(NIM_DELETE);
        if(powerRegistration) UnregisterPowerSettingNotification(powerRegistration);
        WTSUnRegisterSessionNotification(window); PostQuitMessage(0); return 0;
    }
    if(msg==taskbarCreated && taskbarCreated) { Notify(NIM_ADD); Refresh(); }
    return DefWindowProcW(window,msg,w,l);
}
int WINAPI wWinMain(HINSTANCE module,HINSTANCE,PWSTR,int) {
    instance=module;
    if(!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32)) return 1;
    int argc=0; LPWSTR* argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    wstring first=argc>1?argv[1]:L"";
    if(argc==3 && first==L"--pick") {
        HWND owner=reinterpret_cast<HWND>(_wcstoui64(argv[2],nullptr,10));
        wchar_t cls[64]{}; GetClassNameW(owner,cls,64);
        if(!wcscmp(cls,PanelClass) && SameProgram(owner)) { CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED); Choose(owner); CoUninitialize(); }
        LocalFree(argv); return 0;
    }
    LocalFree(argv);
    HANDLE mutex=CreateMutexW(nullptr,FALSE,L"Local\\CanliDuvar.Light.1");
    if(GetLastError()==ERROR_ALREADY_EXISTS) {
        HWND existing=FindWindowW(PanelClass,nullptr);
        if(existing && SameProgram(existing)) { PostMessageW(existing,OpenPanel,0,0);
            if(!first.empty()) { COPYDATASTRUCT d{1,DWORD((first.size()+1)*2),first.data()}; SendMessageW(existing,WM_COPYDATA,0,reinterpret_cast<LPARAM>(&d)); } }
        CloseHandle(mutex); return 0;
    }
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&imaging)))) {
        MessageBoxW(nullptr,L"Could not start Windows Imaging Component.",L"Featherwallpaper",MB_ICONERROR); return 1;
    }
    AVIFileInit();
    wchar_t local[MAX_PATH];
    if(FAILED(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,0,local))) return 1;
    directory=wstring(local)+L"\\CanliDuvar";
    CreateDirectoryW(directory.c_str(),nullptr);
    if(!LocalPath(directory)) { MessageBoxW(nullptr,L"Could not open the local data folder.",L"Featherwallpaper",MB_ICONERROR); return 1; }
    taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
    WNDCLASSW wc{}; wc.hInstance=module; wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.hIcon=LoadIconW(module,MAKEINTRESOURCEW(1)); wc.hbrBackground=GetSysColorBrush(COLOR_BTNFACE);
    wc.lpfnWndProc=PanelProc; wc.lpszClassName=PanelClass; RegisterClassW(&wc);
    wc.lpfnWndProc=VideoProc; wc.hbrBackground=nullptr; wc.lpszClassName=L"CanliDuvar.Video"; RegisterClassW(&wc);
    CreateWindowExW(0,PanelClass,L"Featherwallpaper",WS_OVERLAPPED,0,0,0,0,nullptr,nullptr,module,nullptr);
    if(!panel) return 1;
    PanelCallbacks cb;
    cb.onBrowse=[]{ LaunchPicker(); };
    cb.onLayout=[](bool f){ fill=f; PaintVideo(); Save(); PushState(); };
    cb.onBattery=[](bool b){ onBattery=b; Save(); Refresh(); };
    cb.onTogglePause=[]{ if(video) { manual=!manual; warning.clear(); Refresh(); } };
    cb.onRemove=[]{ if(video||importer) ClearVideo(); };
    cb.onDropFile=[](const wstring& path){ OpenMP4(path); };
    ui.Init(module,imaging.Get(),directory,std::move(cb));
    Load(); if(!first.empty()) OpenMP4(first);
    ShowPanel();
    MSG msg;
    while(GetMessageW(&msg,nullptr,0,0)>0) {
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    ui.Destroy(); imaging.Reset(); AVIFileExit(); CoUninitialize(); CloseHandle(mutex);
    return 0;
}
