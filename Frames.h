#pragma once
#include <windows.h>
#include <vfw.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <vector>

using Microsoft::WRL::ComPtr;

class Frames {
    PAVISTREAM stream = nullptr;
    AVISTREAMINFOW info{};
    std::vector<BYTE> encoded;
    HDC buffer = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ previous = nullptr;
    BYTE* pixels = nullptr;
    UINT stride = 0;
public:
    LONG count = 0, current = -1;
    UINT width = 0, height = 0;
    double fps = 0;
    ~Frames() {
        if (buffer && previous) SelectObject(buffer, previous);
        if (bitmap) DeleteObject(bitmap);
        if (buffer) DeleteDC(buffer);
        if (stream) AVIStreamRelease(stream);
    }
    bool Open(const wchar_t* path, IWICImagingFactory* factory) {
        if (AVIStreamOpenFromFileW(&stream,path,streamtypeVIDEO,0,OF_READ|OF_SHARE_DENY_WRITE,nullptr) != 0 ||
            AVIStreamInfoW(stream,&info,sizeof(info)) != 0 || !info.dwScale) return false;
        count = AVIStreamLength(stream);
        fps = static_cast<double>(info.dwRate) / info.dwScale;
        return count > 0 && fps > 0 && fps <= 25 && Decode(0,factory);
    }
    bool Decode(LONG index, IWICImagingFactory* factory) {
        if (index == current) return true;
        if (index < 0 || index >= count) return false;
        LONG start = AVIStreamStart(stream);
        if (start < 0 || index > LONG_MAX - start) return false;
        LONG size = 0, samples = 0, position = start + index;
        if (AVIStreamRead(stream,position,1,nullptr,0,&size,&samples) != 0 || size <= 0 || size > 32*1024*1024) return false;
        encoded.resize(size);
        if (AVIStreamRead(stream,position,1,encoded.data(),size,&size,&samples) != 0 || samples != 1 || size <= 0 || size_t(size) > encoded.size()) return false;
        ComPtr<IWICStream> bytes;
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(factory->CreateStream(&bytes)) || FAILED(bytes->InitializeFromMemory(encoded.data(),size)) ||
            FAILED(factory->CreateDecoder(GUID_ContainerFormatJpeg,nullptr,&decoder)) ||
            FAILED(decoder->Initialize(bytes.Get(),WICDecodeMetadataCacheOnDemand)) ||
            FAILED(decoder->GetFrame(0,&frame))) return false;
        UINT w, h;
        if (FAILED(frame->GetSize(&w,&h)) || !w || !h || w > 1920 || h > 1920) return false;
        if (!buffer) {
            width = w; height = h;
            stride = (width*3+3) & ~3u;
            BITMAPINFO dib{};
            dib.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            dib.bmiHeader.biWidth = w; dib.bmiHeader.biHeight = -LONG(h);
            dib.bmiHeader.biPlanes = 1; dib.bmiHeader.biBitCount = 24;
            buffer = CreateCompatibleDC(nullptr);
            bitmap = CreateDIBSection(buffer,&dib,DIB_RGB_COLORS,reinterpret_cast<void**>(&pixels),nullptr,0);
            if (!buffer || !bitmap || !pixels) return false;
            previous = SelectObject(buffer,bitmap);
        }
        if (w != width || h != height) return false;
        ComPtr<IWICBitmapSource> bgr;
        if (FAILED(WICConvertBitmapSource(GUID_WICPixelFormat24bppBGR,frame.Get(),&bgr))) return false;
        GdiFlush();
        if (FAILED(bgr->CopyPixels(nullptr,stride,stride*height,pixels))) return false;
        current = index;
        return true;
    }
    void Draw(HDC dc, const RECT& box, bool fill) const {
        int w = box.right-box.left, h = box.bottom-box.top;
        if (current < 0 || w < 1 || h < 1) return;
        int targetW = w, targetH = MulDiv(w,height,width);
        if ((fill && targetH < h) || (!fill && targetH > h)) {
            targetH = h; targetW = MulDiv(h,width,height);
        }
        int x = (w-targetW)/2, y = (h-targetH)/2;
        if (x>0 || y>0) {
            ExcludeClipRect(dc,x,y,x+targetW,y+targetH);
            FillRect(dc,&box,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
            SelectClipRgn(dc,nullptr);
        }
        if (targetW == int(width) && targetH == int(height)) {
            BitBlt(dc,x,y,width,height,buffer,0,0,SRCCOPY);
        } else {
            SetStretchBltMode(dc,HALFTONE);
            SetBrushOrgEx(dc,0,0,nullptr);
            StretchBlt(dc,x,y,targetW,targetH,buffer,0,0,width,height,SRCCOPY);
        }
    }
};
