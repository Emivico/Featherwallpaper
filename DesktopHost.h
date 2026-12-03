#pragma once
#include <windows.h>
#include <dwmapi.h>

inline BOOL CALLBACK FindWorker(HWND window, LPARAM data) {
    if (FindWindowExW(window,nullptr,L"SHELLDLL_DefView",nullptr)) {
        HWND worker = FindWindowExW(nullptr,window,L"WorkerW",nullptr);
        if (worker) { *reinterpret_cast<HWND*>(data) = worker; return FALSE; }
    }
    return TRUE;
}

class DesktopHost {
    HWND parent = nullptr, above = nullptr;
public:
    HWND window = nullptr;
    ~DesktopHost() { Close(); }
    bool Valid() const { return IsWindow(window) && GetParent(window) == parent; }
    void Close() { if (Valid()) DestroyWindow(window); window = nullptr; }
    bool Layout() const {
        POINT origin{};
        MapWindowPoints(nullptr,parent,&origin,1);
        return SetWindowPos(window,above,origin.x,origin.y,GetSystemMetrics(SM_CXSCREEN),GetSystemMetrics(SM_CYSCREEN),SWP_NOACTIVATE|SWP_SHOWWINDOW);
    }
    bool Attach(HINSTANCE instance) {
        if (Valid()) return true;
        parent = above = nullptr;
        HWND root = FindWindowW(L"Progman",nullptr);
        if (!root) return false;
        DWORD_PTR response;
        SendMessageTimeoutW(root,0x052C,13,1,SMTO_ABORTIFHUNG,900,&response);
        HWND icons = FindWindowExW(root,nullptr,L"SHELLDLL_DefView",nullptr);
        if (icons && (GetWindowLongW(root,GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP)) {
            parent = root; above = icons;
        } else EnumWindows(FindWorker,reinterpret_cast<LPARAM>(&parent));
        if (!parent) return false;
        DWORD ex = WS_EX_NOACTIVATE|WS_EX_TRANSPARENT|(above ? WS_EX_LAYERED : 0);
        window = CreateWindowExW(ex,L"CanliDuvar.Video",L"Featherwallpaper • Video",WS_CHILD,0,0,1,1,parent,nullptr,instance,nullptr);
        if (!window) return false;
        if ((above && !SetLayeredWindowAttributes(window,0,255,LWA_ALPHA)) || !Layout()) { Close(); return false; }
        return true;
    }
};

struct Coverage { RECT area{}; bool covered = false; };
inline BOOL CALLBACK CheckCover(HWND window, LPARAM data) {
    auto& check = *reinterpret_cast<Coverage*>(data);
    if (!IsWindowVisible(window) || IsIconic(window)) return TRUE;
    wchar_t cls[80]{};
    GetClassNameW(window,cls,80);
    if (!wcscmp(cls,L"Progman") || (!wcscmp(cls,L"WorkerW") && FindWindowExW(window,nullptr,L"SHELLDLL_DefView",nullptr))) return FALSE;
    if (!wcscmp(cls,L"WorkerW") || !wcscmp(cls,L"Shell_TrayWnd")) return TRUE;
    RECT rect;
    if (!GetWindowRect(window,&rect) || rect.left > check.area.left+1 || rect.top > check.area.top+1 ||
        rect.right < check.area.right-1 || rect.bottom < check.area.bottom-1) return TRUE;
    int cloaked = 0;
    DwmGetWindowAttribute(window,DWMWA_CLOAKED,&cloaked,sizeof(cloaked));
    LONG ex = GetWindowLongW(window,GWL_EXSTYLE);
    if (cloaked || (ex & WS_EX_TRANSPARENT) || ((ex & (WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW)) == (WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW))) return TRUE;
    check.covered = true;
    return FALSE;
}
inline bool DesktopCovered() {
    Coverage check;
    SystemParametersInfoW(SPI_GETWORKAREA,0,&check.area,0);
    EnumWindows(CheckCover,reinterpret_cast<LPARAM>(&check));
    return check.covered;
}
