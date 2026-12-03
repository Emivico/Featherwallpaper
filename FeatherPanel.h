#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <ole2.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "LiquidGlass.h"

struct PanelState {
    bool hasVideo = false;
    std::wstring filename;
    std::wstring status;
    bool paused = false;
    bool fill = true;
    bool battery = true;
    bool canRemove = false;
};

struct PanelCallbacks {
    std::function<void()> onBrowse;
    std::function<void(bool fill)> onLayout;
    std::function<void(bool enabled)> onBattery;
    std::function<void()> onTogglePause;
    std::function<void()> onRemove;
    std::function<void(const std::wstring& path)> onDropFile;
};

class FeatherPanel {
public:
    enum ControlId : int {
        CTRL_NONE = -1,
        CTRL_THEME_LIGHT = 0,
        CTRL_THEME_DARK = 1,
        CTRL_HIDE = 2,
        CTRL_BROWSE = 3,
        CTRL_FILL = 4,
        CTRL_FIT = 5,
        CTRL_BATTERY = 6,
        CTRL_GITHUB = 7,
        CTRL_GUIDE = 8,
        CTRL_PAUSE = 9,
        CTRL_REMOVE = 10,
        CTRL_TUT_START = 11,
        CTRL_COUNT = 12
    };

    FeatherPanel() = default;
    ~FeatherPanel() { Destroy(); }

    FeatherPanel(const FeatherPanel&) = delete;
    FeatherPanel& operator=(const FeatherPanel&) = delete;

    bool Init(HINSTANCE inst, IWICImagingFactory* wic, const std::wstring& dataDir, PanelCallbacks cb) {
        hInst_ = inst;
        wic_ = wic;
        dataDir_ = dataDir;
        cb_ = std::move(cb);

        darkTheme_ = LoadTheme();
        themeMix_ = themeMixT_ = darkTheme_ ? 1.0f : 0.0f;
        slideTheme_ = slideThemeT_ = darkTheme_ ? 1.0f : 0.0f;
        needsFirstRun_ = NeedsTutorial();

        RegisterPanelClass();
        return true;
    }

    void Show() {
        if (hwnd_ && IsWindow(hwnd_)) {
            if (!EnsureFactories()) return;
            if (IsWindowVisible(hwnd_)) {
                if (fadeMode_ == FADE_OUT) {
                    if (PrefersReducedMotion()) {
                        fadeMode_ = FADE_NONE;
                        winAlpha_ = 1.0f;
                        ClearLayeredStyle(true);
                    } else {
                        fadeMode_ = FADE_IN;
                        fadeStartAlpha_ = std::clamp(winAlpha_, 0.0f, 1.0f);
                        fadeDurationMs_ = std::max(32.0f, kFadeInMs * (1.0f - fadeStartAlpha_));
                        fadeStartTick_ = GetTickCount64();
                        StartAnimTimer();
                    }
                }
                if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
                SetForegroundWindow(hwnd_);
                return;
            }

            dpi_ = SafeGetWindowDpi(hwnd_);
            dpr_ = static_cast<float>(dpi_) / 96.0f;
            int physW = ScalePx(kLogicalW, dpi_);
            int physH = ScalePx(kLogicalH, dpi_);
            if (hasSavedPos_) {
                int posX = 0, posY = 0;
                ComputeInitialPosition(physW, physH, posX, posY);
                SetWindowPos(hwnd_, nullptr, posX, posY, physW, physH, SWP_NOZORDER | SWP_NOACTIVATE);
            }
            themeMix_ = themeMixT_ = darkTheme_ ? 1.0f : 0.0f;
            slideTheme_ = slideThemeT_ = darkTheme_ ? 1.0f : 0.0f;
            slideLayout_ = slideLayoutT_ = state_.fill ? 0.0f : 1.0f;
            checkedBattery_ = checkedBatteryT_ = state_.battery ? 1.0f : 0.0f;
            tutorialOpen_ = needsFirstRun_;
            tutorialFirstRun_ = needsFirstRun_;
            tutMix_ = tutMixT_ = needsFirstRun_ ? 1.0f : 0.0f;
            hoverId_ = CTRL_NONE;
            pressId_ = CTRL_NONE;
            focusId_ = CTRL_NONE;
            focusVisible_ = false;
            dropOverlay_ = false;
            ResetInteractiveAnim();
            EnsureSurface(physW, physH);
            ComputeLayout();
            RenderToSurface();
            PresentWithFadeIn();
            return;
        }

        if (!EnsureFactories()) return;

        dpi_ = SafeGetSystemDpi();
        dpr_ = static_cast<float>(dpi_) / 96.0f;
        int physW = ScalePx(kLogicalW, dpi_);
        int physH = ScalePx(kLogicalH, dpi_);

        int posX = 0, posY = 0;
        ComputeInitialPosition(physW, physH, posX, posY);

        hwnd_ = CreateWindowExW(
            WS_EX_APPWINDOW,
            kWindowClass,
            L"Featherwallpaper",
            WS_POPUP | WS_CLIPCHILDREN,
            posX, posY, physW, physH,
            nullptr, nullptr, hInst_, this);
        if (!hwnd_) return;

        UINT winDpi = SafeGetWindowDpi(hwnd_);
        if (winDpi != dpi_) {
            dpi_ = winDpi;
            dpr_ = static_cast<float>(dpi_) / 96.0f;
            physW = ScalePx(kLogicalW, dpi_);
            physH = ScalePx(kLogicalH, dpi_);
            ComputeInitialPosition(physW, physH, posX, posY);
            SetWindowPos(hwnd_, nullptr, posX, posY, physW, physH, SWP_NOZORDER | SWP_NOACTIVATE);
        }

        ApplyBackdrop();
        SetupDragDrop();

        themeMix_ = themeMixT_ = darkTheme_ ? 1.0f : 0.0f;
        slideTheme_ = slideThemeT_ = darkTheme_ ? 1.0f : 0.0f;
        slideLayout_ = slideLayoutT_ = state_.fill ? 0.0f : 1.0f;
        checkedBattery_ = checkedBatteryT_ = state_.battery ? 1.0f : 0.0f;

        if (needsFirstRun_) {
            tutorialOpen_ = true;
            tutorialFirstRun_ = true;
            tutMix_ = tutMixT_ = 1.0f;
        } else {
            tutorialOpen_ = false;
            tutorialFirstRun_ = false;
            tutMix_ = tutMixT_ = 0.0f;
        }

        hoverId_ = CTRL_NONE;
        pressId_ = CTRL_NONE;
        focusId_ = CTRL_NONE;
        focusVisible_ = false;
        dropOverlay_ = false;
        ResetInteractiveAnim();

        EnsureSurface(physW, physH);
        ComputeLayout();
        RenderToSurface();

        PresentWithFadeIn();
    }

    void Hide() {
        if (!hwnd_ || !IsWindow(hwnd_) || !IsWindowVisible(hwnd_)) {
            FinishHide();
            return;
        }
        if (fadeMode_ == FADE_OUT) return;

        RECT rc{};
        if (GetWindowRect(hwnd_, &rc) && !IsIconic(hwnd_)) {
            savedX_ = rc.left;
            savedY_ = rc.top;
            hasSavedPos_ = true;
        }

        trackingMouse_ = false;
        hoverId_ = CTRL_NONE;
        pressId_ = CTRL_NONE;
        if (GetCapture() == hwnd_) ReleaseCapture();

        for (int i = 0; i < CTRL_COUNT; ++i) {
            hoverT_[i] = hover_[i];
            pressT_[i] = press_[i];
        }
        segThemeHoverT_ = segThemeHover_;
        segThemePressT_ = segThemePress_;
        segLayoutHoverT_ = segLayoutHover_;
        segLayoutPressT_ = segLayoutPress_;
        swHoverT_ = swHover_;
        swPressT_ = swPress_;

        if (PrefersReducedMotion() || winAlpha_ <= 0.01f) {
            FinishHide();
            return;
        }

        const bool wasLayered = layeredStyle_;
        const float startA = std::clamp(winAlpha_, 0.0f, 1.0f);
        const uint8_t curByte = static_cast<uint8_t>(std::lround(startA * 255.0f));
        EnableLayeredAlpha(curByte, !wasLayered);

        fadeMode_ = FADE_OUT;
        fadeStartAlpha_ = startA;
        fadeDurationMs_ = std::max(24.0f, kFadeOutMs * startA);
        fadeStartTick_ = GetTickCount64();
        StartAnimTimer();
    }

    void Destroy() {
        fadeMode_ = FADE_NONE;
        winAlpha_ = 0.0f;
        layeredStyle_ = false;
        StopAnimTimer();
        if (hwnd_ && IsWindow(hwnd_)) {
            TeardownDragDrop();
            DestroyWindow(hwnd_);
        }
        hwnd_ = nullptr;
        ReleaseVisualResources(true);
        cb_ = {};
        wic_.Reset();
    }

    void SetState(const PanelState& state) {
        bool fillChanged = (state_.fill != state.fill);
        bool battChanged = (state_.battery != state.battery);
        state_ = state;

        slideLayoutT_ = state_.fill ? 0.0f : 1.0f;
        checkedBatteryT_ = state_.battery ? 1.0f : 0.0f;

        if (!IsVisible() || fadeMode_ == FADE_OUT) {
            slideLayout_ = slideLayoutT_;
            checkedBattery_ = checkedBatteryT_;
            layoutDirty_ = true;
            return;
        }

        if (!state_.hasVideo && hoverId_ == CTRL_PAUSE) hoverId_ = CTRL_NONE;
        if (!state_.canRemove && hoverId_ == CTRL_REMOVE) hoverId_ = CTRL_NONE;

        layoutDirty_ = true;
        InvalidateTileCache();
        if (fillChanged || battChanged) {
            StartAnimTimer();
        }
        RedrawNow();
    }

    bool IsVisible() const {
        return hwnd_ != nullptr && IsWindow(hwnd_) && IsWindowVisible(hwnd_);
    }

    HWND Handle() const {
        return hwnd_;
    }

    bool RenderOffscreen(const PanelState& state, bool dark, bool tutorial,
                         int widthPx, int heightPx, float dpr, const wchar_t* pngPath,
                         int hoverId = CTRL_NONE, bool opaqueBackdrop = false) {
        if (!pngPath || widthPx < 64 || heightPx < 64) return false;
        dpr = std::clamp(dpr, 0.5f, 4.0f);

        ComPtr<IWICImagingFactory> localWic = wic_;
        if (!localWic) {
            if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                        IID_PPV_ARGS(&localWic)))) {
                return false;
            }
        }

        ComPtr<ID2D1Factory> localD2D = d2d_;
        ComPtr<IDWriteFactory> localDW = dwrite_;
        if (!localD2D) {
            D2D1_FACTORY_OPTIONS opts{};
            if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory),
                                         &opts, reinterpret_cast<void**>(localD2D.GetAddressOf())))) return false;
        }
        if (!localDW) {
            if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                           reinterpret_cast<IUnknown**>(localDW.GetAddressOf())))) return false;
        }

        ComPtr<IWICBitmap> bmp;
        if (FAILED(localWic->CreateBitmap(static_cast<UINT>(widthPx), static_cast<UINT>(heightPx),
                                          GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &bmp))) {
            return false;
        }

        D2D1_RENDER_TARGET_PROPERTIES rtProps{};
        rtProps.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
        rtProps.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
        rtProps.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
        rtProps.dpiX = 96.0f * dpr;
        rtProps.dpiY = 96.0f * dpr;
        rtProps.usage = D2D1_RENDER_TARGET_USAGE_NONE;
        rtProps.minLevel = D2D1_FEATURE_LEVEL_DEFAULT;

        ComPtr<ID2D1RenderTarget> rt;
        if (FAILED(localD2D->CreateWicBitmapRenderTarget(bmp.Get(), rtProps, &rt))) return false;
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

        RenderSnapshot snap{};
        snap.state = state;
        snap.vpW = static_cast<float>(widthPx) / dpr;
        snap.vpH = static_cast<float>(heightPx) / dpr;
        snap.dpr = dpr;
        snap.themeMix = dark ? 1.0f : 0.0f;
        snap.tutMix = tutorial ? 1.0f : 0.0f;
        snap.slideTheme = dark ? 1.0f : 0.0f;
        snap.slideLayout = state.fill ? 0.0f : 1.0f;
        snap.checkedBattery = state.battery ? 1.0f : 0.0f;
        snap.hoverId = hoverId;
        snap.pressId = CTRL_NONE;
        snap.focusId = CTRL_NONE;
        snap.focusVisible = false;
        snap.dropOverlay = false;
        snap.glassActive = !opaqueBackdrop;
        for (int i = 0; i < CTRL_COUNT; ++i) {
            snap.hover[i] = (i == hoverId) ? 1.0f : 0.0f;
            snap.press[i] = 0.0f;
            snap.ptrX[i] = -12.0f;
            snap.ptrY[i] = -4.0f;
        }
        if (hoverId == CTRL_FILL || hoverId == CTRL_FIT) snap.segLayoutHover = 1.0f;
        if (hoverId == CTRL_THEME_LIGHT || hoverId == CTRL_THEME_DARK) snap.segThemeHover = 1.0f;
        if (hoverId == CTRL_BATTERY) snap.swHover = 1.0f;

        IconGeometries icons;
        BuildIconGeometries(localD2D.Get(), icons);

        std::wstring fontDisp, fontText;
        ResolveFonts(localDW.Get(), fontDisp, fontText);

        LayoutData lay{};
        ComputeLayoutFor(localDW.Get(), fontDisp, fontText, snap.state, snap.vpW, snap.vpH, lay);

        GlassTileSet tiles;
        std::vector<uint8_t> scratch;
        DrawScene(rt.Get(), localDW.Get(), icons, fontDisp, fontText, snap, lay, tiles, scratch);

        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapEncoder> encoder;
        ComPtr<IWICBitmapFrameEncode> frame;
        if (FAILED(localWic->CreateStream(&stream)) ||
            FAILED(stream->InitializeFromFilename(pngPath, GENERIC_WRITE)) ||
            FAILED(localWic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
            FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
            FAILED(encoder->CreateNewFrame(&frame, nullptr)) ||
            FAILED(frame->Initialize(nullptr)) ||
            FAILED(frame->SetSize(static_cast<UINT>(widthPx), static_cast<UINT>(heightPx)))) {
            return false;
        }
        WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
        frame->SetPixelFormat(&fmt);
        if (FAILED(frame->WriteSource(bmp.Get(), nullptr)) ||
            FAILED(frame->Commit()) ||
            FAILED(encoder->Commit())) {
            return false;
        }
        return true;
    }

private:
    template <typename T>
    using ComPtr = Microsoft::WRL::ComPtr<T>;

    static constexpr const wchar_t* kWindowClass = L"Featherwallpaper.Native.Panel";
    static constexpr const wchar_t* kAuthorUrl = L"https://github.com/emivico";
    static constexpr int kLogicalW = 504;
    static constexpr int kLogicalH = 372;
    static constexpr int kMinLogicalW = 450;
    static constexpr int kMinLogicalH = 352;
    static constexpr UINT_PTR kAnimTimerId = 101;
    static constexpr UINT kAnimIntervalMs = 10;
    static constexpr float kFadeInMs = 220.0f;
    static constexpr float kFadeOutMs = 150.0f;

    enum FadeMode : int {
        FADE_NONE = 0,
        FADE_IN = 1,
        FADE_OUT = 2
    };

    static constexpr DWORD kDwmTransitionsForceDisabled = 3;
    static constexpr DWORD kDwmDarkModeLegacy = 19;
    static constexpr DWORD kDwmDarkMode = 20;
    static constexpr DWORD kDwmCornerPreference = 33;
    static constexpr DWORD kDwmSystemBackdrop = 38;
    static constexpr int kDwmCornerRound = 2;
    static constexpr int kDwmBackdropAcrylic = 3;
    static constexpr int kWcaAccentPolicy = 19;
    static constexpr int kAccentBlurBehind = 3;
    static constexpr int kAccentAcrylicBlurBehind = 4;

    struct AccentPolicy {
        int AccentState;
        int AccentFlags;
        uint32_t GradientColor;
        int AnimationId;
    };

    struct WindowCompositionAttributeData {
        int Attribute;
        void* Data;
        size_t SizeOfData;
    };

    struct IconGeometries {
        ComPtr<ID2D1PathGeometry> feather;
        ComPtr<ID2D1PathGeometry> octocat;
        ComPtr<ID2D1PathGeometry> moon;
        ComPtr<ID2D1PathGeometry> questionHook;
        ComPtr<ID2D1PathGeometry> playTri;
        ComPtr<ID2D1PathGeometry> bolt;
        ComPtr<ID2D1StrokeStyle> roundStroke;
        ComPtr<ID2D1StrokeStyle> dashedStroke;
    };

    struct GlassTile {
        ComPtr<ID2D1Bitmap> bmp;
        LiquidGlass::TileMetrics metrics{};
        int capW = 0;
        int capH = 0;
        uint64_t hash = 0;
        bool valid = false;

        void Reset() {
            bmp.Reset();
            capW = capH = 0;
            hash = 0;
            valid = false;
        }
    };

    struct GlassTileSet {
        GlassTile shellBg;
        GlassTile themeSeg;
        GlassTile layoutSeg;
        GlassTile batterySwitch;
        GlassTile browseBtn;
        GlassTile pauseBtn;
        GlassTile removeBtn;
        GlassTile hideBtn;
        GlassTile tutStartBtn;

        void Reset() {
            shellBg.Reset();
            themeSeg.Reset();
            layoutSeg.Reset();
            batterySwitch.Reset();
            browseBtn.Reset();
            pauseBtn.Reset();
            removeBtn.Reset();
            hideBtn.Reset();
            tutStartBtn.Reset();
        }
    };

    struct LayoutData {
        bool compactH = false;
        bool compactW = false;
        float padL = 26.0f, padR = 26.0f, padT = 18.0f, padB = 18.0f;

        float headerBottom = 61.0f;
        float headerCenterY = 32.0f;
        LiquidGlass::RectF markRect{};
        float brandTextX = 0.0f;

        LiquidGlass::RectF themeTrack{};
        LiquidGlass::RectF themeLight{};
        LiquidGlass::RectF themeDark{};
        LiquidGlass::RectF hideRect{};

        float heroTop = 61.0f;
        float heroBottom = 148.0f;
        float nameMaxW = 280.0f;
        float h1Y = 0.0f;
        float h1H = 26.0f;
        float statusY = 0.0f;
        float statusH = 18.0f;
        LiquidGlass::RectF browseRect{};

        float settingsTop = 148.0f;
        float row1MidY = 0.0f;
        float rowSepY = 0.0f;
        float row2MidY = 0.0f;
        float settingsBottom = 0.0f;
        LiquidGlass::RectF layoutTrack{};
        LiquidGlass::RectF fillRect{};
        LiquidGlass::RectF fitRect{};
        LiquidGlass::RectF batteryRect{};

        float footCenterY = 0.0f;
        float footNoteX = 0.0f;
        float footNoteW = 0.0f;
        float sep1X = 0.0f;
        LiquidGlass::RectF githubRect{};
        float sep2X = 0.0f;
        LiquidGlass::RectF guideRect{};
        LiquidGlass::RectF pauseRect{};
        LiquidGlass::RectF removeRect{};

        LiquidGlass::RectF tutMark{};
        float tutTitleY = 0.0f;
        float tutSubY = 0.0f;
        float tutListX = 0.0f;
        float tutListW = 388.0f;
        float tutRowY[3] = {};
        float tutRowH = 34.0f;
        LiquidGlass::RectF tutStartRect{};

        LiquidGlass::RectF ctrlRect[CTRL_COUNT]{};
    };

    struct RenderSnapshot {
        PanelState state;
        float vpW = 504.0f;
        float vpH = 372.0f;
        float dpr = 1.0f;
        float themeMix = 0.0f;
        float tutMix = 0.0f;
        float slideTheme = 0.0f;
        float slideLayout = 0.0f;
        float checkedBattery = 1.0f;
        int hoverId = CTRL_NONE;
        int pressId = CTRL_NONE;
        int focusId = CTRL_NONE;
        bool focusVisible = false;
        bool dropOverlay = false;
        bool glassActive = true;
        float hover[CTRL_COUNT]{};
        float press[CTRL_COUNT]{};
        float ptrX[CTRL_COUNT]{};
        float ptrY[CTRL_COUNT]{};
        float segThemeHover = 0.0f, segThemePress = 0.0f, segThemePtrX = 0.0f, segThemePtrY = 0.0f;
        float segLayoutHover = 0.0f, segLayoutPress = 0.0f, segLayoutPtrX = 0.0f, segLayoutPtrY = 0.0f;
        float swHover = 0.0f, swPress = 0.0f, swPtrX = 0.0f, swPtrY = 0.0f;
    };

    class DropTarget final : public IDropTarget {
        LONG refCount_ = 1;
        FeatherPanel* owner_ = nullptr;
        bool validFiles_ = false;
    public:
        explicit DropTarget(FeatherPanel* owner) : owner_(owner) {}

        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
            if (!ppv) return E_POINTER;
            if (riid == IID_IUnknown || riid == IID_IDropTarget) {
                *ppv = static_cast<IDropTarget*>(this);
                AddRef();
                return S_OK;
            }
            *ppv = nullptr;
            return E_NOINTERFACE;
        }
        ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount_)); }
        ULONG STDMETHODCALLTYPE Release() override {
            ULONG c = static_cast<ULONG>(InterlockedDecrement(&refCount_));
            if (c == 0) delete this;
            return c;
        }
        HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* pDataObj, DWORD, POINTL, DWORD* pdwEffect) override {
            validFiles_ = false;
            if (pDataObj) {
                FORMATETC fmt{ CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
                if (SUCCEEDED(pDataObj->QueryGetData(&fmt))) validFiles_ = true;
            }
            if (pdwEffect) *pdwEffect = validFiles_ ? DROPEFFECT_COPY : DROPEFFECT_NONE;
            if (owner_ && validFiles_) owner_->SetDropOverlay(true);
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL, DWORD* pdwEffect) override {
            if (pdwEffect) *pdwEffect = validFiles_ ? DROPEFFECT_COPY : DROPEFFECT_NONE;
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE DragLeave() override {
            validFiles_ = false;
            if (owner_) owner_->SetDropOverlay(false);
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE Drop(IDataObject* pDataObj, DWORD, POINTL, DWORD* pdwEffect) override {
            bool hadFiles = validFiles_;
            validFiles_ = false;
            if (owner_) owner_->SetDropOverlay(false);
            if (pdwEffect) *pdwEffect = DROPEFFECT_NONE;
            if (!hadFiles || !pDataObj || !owner_) return S_OK;

            FORMATETC fmt{ CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
            STGMEDIUM med{};
            if (SUCCEEDED(pDataObj->GetData(&fmt, &med))) {
                if (med.tymed == TYMED_HGLOBAL && med.hGlobal) {
                    HDROP hdrop = static_cast<HDROP>(med.hGlobal);
                    owner_->HandleDroppedFiles(hdrop, false);
                    if (pdwEffect) *pdwEffect = DROPEFFECT_COPY;
                }
                ReleaseStgMedium(&med);
            }
            return S_OK;
        }
    };

    HINSTANCE hInst_ = nullptr;
    HWND hwnd_ = nullptr;
    std::wstring dataDir_;
    PanelCallbacks cb_{};
    PanelState state_{};

    ComPtr<IWICImagingFactory> wic_;
    ComPtr<ID2D1Factory> d2d_;
    ComPtr<IDWriteFactory> dwrite_;
    ComPtr<ID2D1DCRenderTarget> dcRt_;
    IconGeometries icons_{};
    GlassTileSet tiles_{};
    std::vector<uint8_t> tileScratch_;
    std::wstring fontDisplay_ = L"Segoe UI";
    std::wstring fontText_ = L"Segoe UI";

    HDC dibDc_ = nullptr;
    HBITMAP dibBmp_ = nullptr;
    HGDIOBJ dibOld_ = nullptr;
    uint8_t* dibBits_ = nullptr;
    int surfW_ = 0;
    int surfH_ = 0;

    UINT dpi_ = 96;
    float dpr_ = 1.0f;
    bool glassActive_ = false;
    bool darkTheme_ = false;
    bool needsFirstRun_ = false;
    bool tutorialOpen_ = false;
    bool tutorialFirstRun_ = false;
    bool dropOverlay_ = false;
    bool trackingMouse_ = false;
    bool animRunning_ = false;
    bool layoutDirty_ = true;
    bool oleInit_ = false;
    bool dropRegistered_ = false;
    bool hasSavedPos_ = false;
    int savedX_ = 0;
    int savedY_ = 0;

    ULONGLONG lastAnimTick_ = 0;
    FadeMode fadeMode_ = FADE_NONE;
    float winAlpha_ = 0.0f;
    float fadeStartAlpha_ = 0.0f;
    float fadeDurationMs_ = 0.0f;
    ULONGLONG fadeStartTick_ = 0;
    bool layeredStyle_ = false;
    float themeMix_ = 0.0f, themeMixT_ = 0.0f;
    float tutMix_ = 0.0f, tutMixT_ = 0.0f;
    float slideTheme_ = 0.0f, slideThemeT_ = 0.0f;
    float slideLayout_ = 0.0f, slideLayoutT_ = 0.0f;
    float checkedBattery_ = 1.0f, checkedBatteryT_ = 1.0f;

    int hoverId_ = CTRL_NONE;
    int pressId_ = CTRL_NONE;
    int focusId_ = CTRL_NONE;
    bool focusVisible_ = false;

    float hover_[CTRL_COUNT]{};
    float hoverT_[CTRL_COUNT]{};
    float press_[CTRL_COUNT]{};
    float pressT_[CTRL_COUNT]{};
    float ptrX_[CTRL_COUNT]{};
    float ptrY_[CTRL_COUNT]{};

    float segThemeHover_ = 0.0f, segThemeHoverT_ = 0.0f, segThemePress_ = 0.0f, segThemePressT_ = 0.0f;
    float segThemePtrX_ = 0.0f, segThemePtrY_ = 0.0f;
    float segLayoutHover_ = 0.0f, segLayoutHoverT_ = 0.0f, segLayoutPress_ = 0.0f, segLayoutPressT_ = 0.0f;
    float segLayoutPtrX_ = 0.0f, segLayoutPtrY_ = 0.0f;
    float swHover_ = 0.0f, swHoverT_ = 0.0f, swPress_ = 0.0f, swPressT_ = 0.0f;
    float swPtrX_ = 0.0f, swPtrY_ = 0.0f;

    LayoutData layout_{};

    static float Lerp(float a, float b, float t) { return a + (b - a) * t; }

    static float EaseOutCubic(float u) {
        float inv = 1.0f - std::clamp(u, 0.0f, 1.0f);
        return 1.0f - inv * inv * inv;
    }

    static float EaseInOutSine(float u) {
        u = std::clamp(u, 0.0f, 1.0f);
        return 0.5f * (1.0f - std::cos(3.14159265f * u));
    }

    static D2D1_COLOR_F GrayColor(float v, float a = 1.0f) {
        return D2D1_COLOR_F{ v, v, v, a };
    }

    static D2D1_COLOR_F MixGray(float lightVal, float darkVal, float t, float lightA = 1.0f, float darkA = -1.0f) {
        float v = Lerp(lightVal, darkVal, t);
        float a = (darkA < 0.0f) ? lightA : Lerp(lightA, darkA, t);
        return D2D1_COLOR_F{ v, v, v, a };
    }

    static D2D1_COLOR_F MixRGBA(float r0, float g0, float b0, float a0,
                                float r1, float g1, float b1, float a1, float t) {
        return D2D1_COLOR_F{ Lerp(r0, r1, t), Lerp(g0, g1, t), Lerp(b0, b1, t), Lerp(a0, a1, t) };
    }

    static D2D1_RECT_F ToD2DRect(const LiquidGlass::RectF& r) {
        return D2D1_RECT_F{ r.x, r.y, r.x + r.w, r.y + r.h };
    }

    static bool HitRect(const LiquidGlass::RectF& r, float x, float y) {
        return r.w > 0.0f && r.h > 0.0f && x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
    }

    static int ScalePx(int logical, UINT dpi) {
        return static_cast<int>(std::lround(static_cast<double>(logical) * static_cast<double>(dpi) / 96.0));
    }

    static UINT SafeGetSystemDpi() {
        using Fn = UINT(WINAPI*)();
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        if (u32) {
            auto fn = reinterpret_cast<Fn>(GetProcAddress(u32, "GetDpiForSystem"));
            if (fn) {
                UINT d = fn();
                if (d >= 48) return d;
            }
        }
        return 96;
    }

    static UINT SafeGetWindowDpi(HWND w) {
        using Fn = UINT(WINAPI*)(HWND);
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        if (u32 && w) {
            auto fn = reinterpret_cast<Fn>(GetProcAddress(u32, "GetDpiForWindow"));
            if (fn) {
                UINT d = fn(w);
                if (d >= 48) return d;
            }
        }
        return SafeGetSystemDpi();
    }

    static bool PrefersReducedMotion() {
        BOOL anim = TRUE;
        if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &anim, 0)) {
            return anim == FALSE;
        }
        return false;
    }

    static uint64_t HashInit() { return 14695981039346656037ull; }
    static void HashMix(uint64_t& h, uint64_t v) {
        h ^= v;
        h *= 1099511628211ull;
    }
    static void HashFloat(uint64_t& h, float f, float scale = 1000.0f) {
        int64_t q = static_cast<int64_t>(std::llround(static_cast<double>(f) * static_cast<double>(scale)));
        HashMix(h, static_cast<uint64_t>(q));
    }
    static uint64_t HashParams(const LiquidGlass::Params& p) {
        uint64_t h = HashInit();
        HashFloat(h, p.vpW, 10.0f);
        HashFloat(h, p.vpH, 10.0f);
        HashFloat(h, p.dpr, 100.0f);
        HashFloat(h, p.x, 20.0f);
        HashFloat(h, p.y, 20.0f);
        HashFloat(h, p.w, 20.0f);
        HashFloat(h, p.h, 20.0f);
        HashFloat(h, p.radius, 20.0f);
        HashFloat(h, p.theme, 500.0f);
        HashFloat(h, p.hover, 500.0f);
        HashFloat(h, p.press, 500.0f);
        HashFloat(h, p.disabled, 10.0f);
        HashFloat(h, p.opacity, 500.0f);
        HashFloat(h, p.pointerX, 4.0f);
        HashFloat(h, p.pointerY, 4.0f);
        HashMix(h, p.isTrack ? 1ull : 0ull);
        HashFloat(h, p.tint[0], 500.0f);
        HashFloat(h, p.alpha[0], 500.0f);
        return h;
    }

    std::wstring ThemePath() const { return dataDir_ + L"\\theme.txt"; }
    std::wstring OnboardedPath() const { return dataDir_ + L"\\onboarded.txt"; }

    bool LoadTheme() const {
        if (dataDir_.empty()) return false;
        HANDLE f = CreateFileW(ThemePath().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (f == INVALID_HANDLE_VALUE) return false;
        char buf[32]{};
        DWORD rd = 0;
        bool ok = ReadFile(f, buf, sizeof(buf) - 1, &rd, nullptr) && rd > 0;
        CloseHandle(f);
        if (!ok) return false;
        std::string s(buf, rd);
        while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
        size_t i = 0;
        if (s.size() >= 3 && static_cast<unsigned char>(s[0]) == 0xEF &&
            static_cast<unsigned char>(s[1]) == 0xBB && static_cast<unsigned char>(s[2]) == 0xBF) i = 3;
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
        std::string trimmed = s.substr(i);
        return _stricmp(trimmed.c_str(), "dark") == 0;
    }

    void SaveTheme(bool dark) const {
        if (dataDir_.empty()) return;
        CreateDirectoryW(dataDir_.c_str(), nullptr);
        HANDLE f = CreateFileW(ThemePath().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE) return;
        const char* val = dark ? "dark" : "light";
        DWORD wr = 0;
        WriteFile(f, val, static_cast<DWORD>(std::strlen(val)), &wr, nullptr);
        CloseHandle(f);
    }

    bool NeedsTutorial() const {
        if (dataDir_.empty()) return false;
        return GetFileAttributesW(OnboardedPath().c_str()) == INVALID_FILE_ATTRIBUTES;
    }

    void SaveOnboarded() const {
        if (dataDir_.empty()) return;
        CreateDirectoryW(dataDir_.c_str(), nullptr);
        HANDLE f = CreateFileW(OnboardedPath().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE) return;
        const char val = '1';
        DWORD wr = 0;
        WriteFile(f, &val, 1, &wr, nullptr);
        CloseHandle(f);
    }

    static void OpenAuthorUrl() {
        ShellExecuteW(nullptr, L"open", kAuthorUrl, nullptr, nullptr, SW_SHOWNORMAL);
    }

    void RegisterPanelClass() const {
        WNDCLASSEXW wc{};
        if (GetClassInfoExW(hInst_, kWindowClass, &wc)) return;
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = &FeatherPanel::StaticWndProc;
        wc.hInstance = hInst_;
        wc.hIcon = LoadIconW(hInst_, MAKEINTRESOURCEW(1));
        wc.hIconSm = wc.hIcon;
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.hbrBackground = nullptr;
        wc.lpszClassName = kWindowClass;
        RegisterClassExW(&wc);
    }

    void ComputeInitialPosition(int physW, int physH, int& outX, int& outY) const {
        HMONITOR mon = nullptr;
        if (hasSavedPos_) {
            POINT pt{ savedX_ + physW / 2, savedY_ + physH / 2 };
            mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        } else {
            POINT pt{};
            GetCursorPos(&pt);
            mon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
        }
        MONITORINFO mi{ sizeof(mi) };
        RECT work{ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
        if (mon && GetMonitorInfoW(mon, &mi)) work = mi.rcWork;

        if (hasSavedPos_) {
            outX = std::clamp(savedX_, static_cast<int>(work.left), std::max(static_cast<int>(work.left), static_cast<int>(work.right) - physW));
            outY = std::clamp(savedY_, static_cast<int>(work.top), std::max(static_cast<int>(work.top), static_cast<int>(work.bottom) - physH));
        } else {
            outX = work.left + ((work.right - work.left) - physW) / 2;
            outY = work.top + ((work.bottom - work.top) - physH) / 2;
        }
    }

    bool TrySetSwcaAccent(int state, int flags, uint32_t gradientColor) const {
        if (!hwnd_) return false;
        using Fn = BOOL(WINAPI*)(HWND, WindowCompositionAttributeData*);
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        if (!u32) return false;
        auto fn = reinterpret_cast<Fn>(GetProcAddress(u32, "SetWindowCompositionAttribute"));
        if (!fn) return false;
        AccentPolicy policy{ state, flags, gradientColor, 0 };
        WindowCompositionAttributeData data{ kWcaAccentPolicy, &policy, sizeof(policy) };
        return fn(hwnd_, &data) != FALSE;
    }

    void ApplyBackdrop() {
        if (!hwnd_ || !IsWindow(hwnd_)) return;

        BOOL compEnabled = FALSE;
        if (FAILED(DwmIsCompositionEnabled(&compEnabled))) compEnabled = FALSE;

        bool active = false;
        if (compEnabled) {
            BOOL disableTrans = TRUE;
            DwmSetWindowAttribute(hwnd_, kDwmTransitionsForceDisabled, &disableTrans, sizeof(disableTrans));

            int darkVal = darkTheme_ ? 1 : 0;
            if (FAILED(DwmSetWindowAttribute(hwnd_, kDwmDarkMode, &darkVal, sizeof(darkVal)))) {
                DwmSetWindowAttribute(hwnd_, kDwmDarkModeLegacy, &darkVal, sizeof(darkVal));
            }
            int corner = kDwmCornerRound;
            DwmSetWindowAttribute(hwnd_, kDwmCornerPreference, &corner, sizeof(corner));

            MARGINS margins{ -1, -1, -1, -1 };
            bool extended = SUCCEEDED(DwmExtendFrameIntoClientArea(hwnd_, &margins));

            int backdrop = kDwmBackdropAcrylic;
            if (extended && SUCCEEDED(DwmSetWindowAttribute(hwnd_, kDwmSystemBackdrop, &backdrop, sizeof(backdrop)))) {
                active = true;
            } else {
                uint32_t tint = darkTheme_ ? 0xC8161616u : 0xB8F6F6F6u;
                if (TrySetSwcaAccent(kAccentAcrylicBlurBehind, 2, tint) ||
                    TrySetSwcaAccent(kAccentBlurBehind, 0, 0)) {
                    active = true;
                }
            }
        }
        glassActive_ = active;
    }

    void SetupDragDrop() {
        if (!hwnd_) return;
        if (!oleInit_) {
            HRESULT hr = OleInitialize(nullptr);
            if (SUCCEEDED(hr)) oleInit_ = true;
        }
        if (oleInit_) {
            DropTarget* dt = new DropTarget(this);
            if (SUCCEEDED(RegisterDragDrop(hwnd_, dt))) {
                dropRegistered_ = true;
            }
            dt->Release();
        }
        if (!dropRegistered_) {
            DragAcceptFiles(hwnd_, TRUE);
        }
    }

    void TeardownDragDrop() {
        if (hwnd_ && dropRegistered_) {
            RevokeDragDrop(hwnd_);
            dropRegistered_ = false;
        }
        if (oleInit_) {
            OleUninitialize();
            oleInit_ = false;
        }
    }

    void SetDropOverlay(bool show) {
        if (dropOverlay_ == show) return;
        dropOverlay_ = show;
        RedrawNow();
    }

    void HandleDroppedFiles(HDROP hdrop, bool finishDrop) {
        UINT count = DragQueryFileW(hdrop, 0xFFFFFFFFu, nullptr, 0);
        std::wstring dropped;
        if (count == 1) {
            UINT len = DragQueryFileW(hdrop, 0, nullptr, 0);
            if (len > 0 && len < 32760) {
                dropped.resize(len);
                DragQueryFileW(hdrop, 0, dropped.data(), len + 1);
            }
        }
        if (finishDrop) DragFinish(hdrop);

        if (tutorialOpen_) CloseTutorial(false);

        if (count == 1 && dropped.size() >= 4 && _wcsicmp(dropped.c_str() + dropped.size() - 4, L".mp4") == 0) {
            if (cb_.onDropFile) cb_.onDropFile(dropped);
        } else {
            state_.status = L"Drop one local MP4 file.";
            layoutDirty_ = true;
            RedrawNow();
        }
    }

    static void ResolveFonts(IDWriteFactory* dw, std::wstring& outDisp, std::wstring& outText) {
        outDisp = L"Segoe UI";
        outText = L"Segoe UI";
        if (!dw) return;
        ComPtr<IDWriteFontCollection> coll;
        if (FAILED(dw->GetSystemFontCollection(&coll, FALSE)) || !coll) return;
        auto hasFont = [&](const wchar_t* name) -> bool {
            UINT32 idx = 0;
            BOOL exists = FALSE;
            return SUCCEEDED(coll->FindFamilyName(name, &idx, &exists)) && exists;
        };
        if (hasFont(L"Segoe UI Variable Display")) outDisp = L"Segoe UI Variable Display";
        else if (hasFont(L"Segoe UI Variable")) outDisp = L"Segoe UI Variable";
        if (hasFont(L"Segoe UI Variable Text")) outText = L"Segoe UI Variable Text";
        else if (hasFont(L"Segoe UI Variable")) outText = L"Segoe UI Variable";
    }

    static void BuildIconGeometries(ID2D1Factory* d2d, IconGeometries& g) {
        if (!d2d) return;

        if (SUCCEEDED(d2d->CreatePathGeometry(&g.feather))) {
            ComPtr<ID2D1GeometrySink> s;
            if (SUCCEEDED(g.feather->Open(&s))) {
                s->SetFillMode(D2D1_FILL_MODE_ALTERNATE);
                s->BeginFigure(D2D1_POINT_2F{ 20.2f, 3.8f }, D2D1_FIGURE_BEGIN_FILLED);
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 16.2f, 3.1f }, { 11.7f, 5.0f }, { 9.0f, 8.6f } });
                s->AddLine(D2D1_POINT_2F{ 11.3f, 9.7f });
                s->AddLine(D2D1_POINT_2F{ 8.0f, 10.6f });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 6.9f, 12.6f }, { 6.7f, 14.7f }, { 7.1f, 16.5f } });
                s->AddLine(D2D1_POINT_2F{ 4.0f, 19.6f });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 3.6f, 20.0f }, { 3.6f, 20.6f }, { 4.0f, 21.0f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 4.4f, 21.4f }, { 5.0f, 21.4f }, { 5.4f, 21.0f } });
                s->AddLine(D2D1_POINT_2F{ 8.5f, 17.9f });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 11.6f, 18.3f }, { 15.3f, 16.6f }, { 18.0f, 13.4f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 20.4f, 10.6f }, { 21.2f, 6.8f }, { 20.2f, 3.8f } });
                s->EndFigure(D2D1_FIGURE_END_CLOSED);

                s->BeginFigure(D2D1_POINT_2F{ 15.9f, 8.1f }, D2D1_FIGURE_BEGIN_FILLED);
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 16.2f, 8.4f }, { 16.2f, 8.8f }, { 15.9f, 9.1f } });
                s->AddLine(D2D1_POINT_2F{ 9.6f, 15.4f });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 9.3f, 15.7f }, { 8.9f, 15.7f }, { 8.6f, 15.4f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 8.3f, 15.1f }, { 8.3f, 14.7f }, { 8.6f, 14.4f } });
                s->AddLine(D2D1_POINT_2F{ 14.9f, 8.1f });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 15.2f, 7.8f }, { 15.6f, 7.8f }, { 15.9f, 8.1f } });
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
                s->Close();
            }
        }

        if (SUCCEEDED(d2d->CreatePathGeometry(&g.octocat))) {
            ComPtr<ID2D1GeometrySink> s;
            if (SUCCEEDED(g.octocat->Open(&s))) {
                s->SetFillMode(D2D1_FILL_MODE_WINDING);
                s->BeginFigure(D2D1_POINT_2F{ 8.00f, 0.00f }, D2D1_FIGURE_BEGIN_FILLED);
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 12.42f, 0.00f }, { 16.00f, 3.58f }, { 16.00f, 8.00f } });
                s->AddArc(D2D1_ARC_SEGMENT{ { 10.55f, 15.59f }, { 8.013f, 8.013f }, 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 10.15f, 15.67f }, { 10.00f, 15.42f }, { 10.00f, 15.21f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 10.00f, 14.94f }, { 10.01f, 14.08f }, { 10.01f, 13.01f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 10.01f, 12.26f }, { 9.76f, 11.78f }, { 9.47f, 11.53f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 11.25f, 11.33f }, { 13.12f, 10.65f }, { 13.12f, 7.58f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 13.12f, 6.70f }, { 12.81f, 5.99f }, { 12.30f, 5.43f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 12.38f, 5.23f }, { 12.66f, 4.41f }, { 12.22f, 3.31f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 12.22f, 3.31f }, { 11.55f, 3.09f }, { 10.02f, 4.13f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 9.38f, 3.95f }, { 8.70f, 3.86f }, { 8.02f, 3.86f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 7.34f, 3.86f }, { 6.66f, 3.95f }, { 6.02f, 4.13f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 4.49f, 3.10f }, { 3.82f, 3.31f }, { 3.82f, 3.31f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 3.38f, 4.41f }, { 3.66f, 5.23f }, { 3.74f, 5.43f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 3.23f, 5.99f }, { 2.92f, 6.71f }, { 2.92f, 7.58f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 2.92f, 10.64f }, { 4.78f, 11.33f }, { 6.56f, 11.53f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 6.33f, 11.73f }, { 6.12f, 12.08f }, { 6.05f, 12.60f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 5.59f, 12.81f }, { 4.44f, 13.15f }, { 3.72f, 11.94f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 3.57f, 11.70f }, { 3.12f, 11.11f }, { 2.49f, 11.12f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 1.82f, 11.13f }, { 2.22f, 11.50f }, { 2.50f, 11.65f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 2.84f, 11.84f }, { 3.23f, 12.55f }, { 3.32f, 12.78f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 3.48f, 13.23f }, { 4.00f, 14.09f }, { 6.01f, 13.72f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 6.01f, 14.39f }, { 6.02f, 15.02f }, { 6.02f, 15.21f } });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 6.02f, 15.42f }, { 5.87f, 15.66f }, { 5.47f, 15.59f } });
                s->AddArc(D2D1_ARC_SEGMENT{ { 0.00f, 8.00f }, { 7.995f, 7.995f }, 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 0.00f, 3.58f }, { 3.58f, 0.00f }, { 8.00f, 0.00f } });
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
                s->Close();
            }
        }

        if (SUCCEEDED(d2d->CreatePathGeometry(&g.moon))) {
            ComPtr<ID2D1GeometrySink> s;
            if (SUCCEEDED(g.moon->Open(&s))) {
                s->BeginFigure(D2D1_POINT_2F{ 12.9f, 9.8f }, D2D1_FIGURE_BEGIN_HOLLOW);
                s->AddArc(D2D1_ARC_SEGMENT{ { 6.2f, 3.1f }, { 5.3f, 5.3f }, 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL });
                s->AddArc(D2D1_ARC_SEGMENT{ { 12.9f, 9.8f }, { 5.3f, 5.3f }, 0.0f, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_LARGE });
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
                s->Close();
            }
        }

        if (SUCCEEDED(d2d->CreatePathGeometry(&g.questionHook))) {
            ComPtr<ID2D1GeometrySink> s;
            if (SUCCEEDED(g.questionHook->Open(&s))) {
                s->BeginFigure(D2D1_POINT_2F{ 6.35f, 6.15f }, D2D1_FIGURE_BEGIN_HOLLOW);
                s->AddArc(D2D1_ARC_SEGMENT{ { 8.90f, 7.61f }, { 1.70f, 1.70f }, 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_LARGE });
                s->AddBezier(D2D1_BEZIER_SEGMENT{ { 8.38f, 7.91f }, { 8.00f, 8.29f }, { 8.00f, 8.95f } });
                s->EndFigure(D2D1_FIGURE_END_OPEN);
                s->Close();
            }
        }

        if (SUCCEEDED(d2d->CreatePathGeometry(&g.playTri))) {
            ComPtr<ID2D1GeometrySink> s;
            if (SUCCEEDED(g.playTri->Open(&s))) {
                s->BeginFigure(D2D1_POINT_2F{ 6.8f, 6.2f }, D2D1_FIGURE_BEGIN_FILLED);
                s->AddLine(D2D1_POINT_2F{ 10.0f, 8.0f });
                s->AddLine(D2D1_POINT_2F{ 6.8f, 9.8f });
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
                s->Close();
            }
        }

        if (SUCCEEDED(d2d->CreatePathGeometry(&g.bolt))) {
            ComPtr<ID2D1GeometrySink> s;
            if (SUCCEEDED(g.bolt->Open(&s))) {
                s->BeginFigure(D2D1_POINT_2F{ 9.1f, 2.2f }, D2D1_FIGURE_BEGIN_HOLLOW);
                s->AddLine(D2D1_POINT_2F{ 4.3f, 8.6f });
                s->AddLine(D2D1_POINT_2F{ 7.8f, 8.6f });
                s->AddLine(D2D1_POINT_2F{ 6.9f, 13.8f });
                s->AddLine(D2D1_POINT_2F{ 11.7f, 7.4f });
                s->AddLine(D2D1_POINT_2F{ 8.2f, 7.4f });
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
                s->Close();
            }
        }

        D2D1_STROKE_STYLE_PROPERTIES roundProps{};
        roundProps.startCap = D2D1_CAP_STYLE_ROUND;
        roundProps.endCap = D2D1_CAP_STYLE_ROUND;
        roundProps.dashCap = D2D1_CAP_STYLE_ROUND;
        roundProps.lineJoin = D2D1_LINE_JOIN_ROUND;
        roundProps.miterLimit = 4.0f;
        d2d->CreateStrokeStyle(roundProps, nullptr, 0, &g.roundStroke);

        D2D1_STROKE_STYLE_PROPERTIES dashProps{};
        dashProps.startCap = D2D1_CAP_STYLE_ROUND;
        dashProps.endCap = D2D1_CAP_STYLE_ROUND;
        dashProps.dashCap = D2D1_CAP_STYLE_ROUND;
        dashProps.lineJoin = D2D1_LINE_JOIN_ROUND;
        dashProps.miterLimit = 4.0f;
        dashProps.dashStyle = D2D1_DASH_STYLE_CUSTOM;
        const float dashes[2] = { 4.5f, 4.0f };
        d2d->CreateStrokeStyle(dashProps, dashes, 2, &g.dashedStroke);
    }

    bool EnsureFactories() {
        if (!wic_) {
            if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                        IID_PPV_ARGS(&wic_)))) return false;
        }
        if (!d2d_) {
            D2D1_FACTORY_OPTIONS opts{};
            if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory),
                                         &opts, reinterpret_cast<void**>(d2d_.GetAddressOf())))) return false;
            BuildIconGeometries(d2d_.Get(), icons_);
        }
        if (!dwrite_) {
            if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                           reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())))) return false;
            ResolveFonts(dwrite_.Get(), fontDisplay_, fontText_);
        }
        return true;
    }

    void ReleaseSurface(bool releaseRenderTarget = true) {
        tiles_.Reset();
        if (releaseRenderTarget) {
            dcRt_.Reset();
        }
        if (dibDc_ && dibOld_) SelectObject(dibDc_, dibOld_);
        if (dibBmp_) DeleteObject(dibBmp_);
        if (dibDc_) DeleteDC(dibDc_);
        dibDc_ = nullptr;
        dibBmp_ = nullptr;
        dibOld_ = nullptr;
        dibBits_ = nullptr;
        surfW_ = surfH_ = 0;
    }

    void ReleaseVisualResources(bool releaseFactories) {
        ReleaseSurface(releaseFactories);
        tileScratch_.clear();
        tileScratch_.shrink_to_fit();
        if (releaseFactories) {
            icons_ = {};
            dwrite_.Reset();
            d2d_.Reset();
        }
    }

    bool EnsureSurface(int w, int h) {
        if (w < 1 || h < 1) return false;
        if (surfW_ == w && surfH_ == h && dcRt_ && dibBmp_) return true;
        if (!EnsureFactories()) return false;

        ReleaseSurface(false);

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        dibDc_ = CreateCompatibleDC(nullptr);
        if (!dibDc_) { ReleaseSurface(false); return false; }
        dibBmp_ = CreateDIBSection(dibDc_, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&dibBits_), nullptr, 0);
        if (!dibBmp_ || !dibBits_) { ReleaseSurface(false); return false; }
        dibOld_ = SelectObject(dibDc_, dibBmp_);

        if (!dcRt_) {
            D2D1_RENDER_TARGET_PROPERTIES props{};
            props.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
            props.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
            props.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
            props.dpiX = 96.0f * dpr_;
            props.dpiY = 96.0f * dpr_;
            props.usage = D2D1_RENDER_TARGET_USAGE_NONE;
            props.minLevel = D2D1_FEATURE_LEVEL_DEFAULT;

            if (FAILED(d2d_->CreateDCRenderTarget(&props, &dcRt_))) {
                ReleaseSurface(true);
                return false;
            }
        }
        dcRt_->SetDpi(96.0f * dpr_, 96.0f * dpr_);
        RECT rc{ 0, 0, w, h };
        if (FAILED(dcRt_->BindDC(dibDc_, &rc))) {
            ReleaseSurface(false);
            return false;
        }
        dcRt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        dcRt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

        surfW_ = w;
        surfH_ = h;
        layoutDirty_ = true;
        return true;
    }

    void InvalidateTileCache() {
        tiles_.Reset();
    }

    static ComPtr<IDWriteTextFormat> MakeFormat(IDWriteFactory* dw, const std::wstring& family,
                                                float sizeDip, DWRITE_FONT_WEIGHT weight,
                                                DWRITE_TEXT_ALIGNMENT hAlign = DWRITE_TEXT_ALIGNMENT_LEADING,
                                                DWRITE_PARAGRAPH_ALIGNMENT vAlign = DWRITE_PARAGRAPH_ALIGNMENT_NEAR,
                                                DWRITE_WORD_WRAPPING wrap = DWRITE_WORD_WRAPPING_NO_WRAP) {
        ComPtr<IDWriteTextFormat> fmt;
        if (SUCCEEDED(dw->CreateTextFormat(family.c_str(), nullptr, weight,
                                           DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                           sizeDip, L"en-US", &fmt))) {
            fmt->SetTextAlignment(hAlign);
            fmt->SetParagraphAlignment(vAlign);
            fmt->SetWordWrapping(wrap);
        }
        return fmt;
    }

    static float MeasureTextWidth(IDWriteFactory* dw, IDWriteTextFormat* fmt, const std::wstring& text) {
        if (!dw || !fmt || text.empty()) return 0.0f;
        ComPtr<IDWriteTextLayout> lay;
        if (FAILED(dw->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), fmt, 2000.0f, 100.0f, &lay))) {
            return 0.0f;
        }
        DWRITE_TEXT_METRICS m{};
        if (FAILED(lay->GetMetrics(&m))) return 0.0f;
        return std::ceil(m.widthIncludingTrailingWhitespace);
    }

    static float MeasureWrappedHeight(IDWriteFactory* dw, IDWriteTextFormat* fmt, const std::wstring& text,
                                      float maxW, float maxH) {
        if (!dw || !fmt || text.empty() || maxW < 4.0f) return 17.5f;
        ComPtr<IDWriteTextLayout> lay;
        if (FAILED(dw->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), fmt, maxW, maxH, &lay))) {
            return 17.5f;
        }
        DWRITE_TEXT_METRICS m{};
        if (FAILED(lay->GetMetrics(&m))) return 17.5f;
        return std::min(maxH, std::max(17.5f, std::ceil(m.height)));
    }

    static void DrawTrimmedText(ID2D1RenderTarget* rt, IDWriteFactory* dw, IDWriteTextFormat* fmt,
                                const std::wstring& text, const D2D1_RECT_F& rect,
                                ID2D1SolidColorBrush* brush, bool ellipsis = true) {
        if (!rt || !dw || !fmt || !brush || text.empty()) return;
        float w = std::max(1.0f, rect.right - rect.left);
        float h = std::max(1.0f, rect.bottom - rect.top);
        ComPtr<IDWriteTextLayout> lay;
        if (FAILED(dw->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), fmt, w, h, &lay))) return;
        if (ellipsis) {
            DWRITE_TRIMMING trim{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
            ComPtr<IDWriteInlineObject> sign;
            if (SUCCEEDED(dw->CreateEllipsisTrimmingSign(fmt, &sign))) {
                lay->SetTrimming(&trim, sign.Get());
            }
        }
        rt->DrawTextLayout(D2D1_POINT_2F{ rect.left, rect.top }, lay.Get(), brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    static void ComputeLayoutFor(IDWriteFactory* dw, const std::wstring& fontDisp, const std::wstring& fontText,
                                 const PanelState& st, float W, float H, LayoutData& L) {
        (void)fontDisp;
        L = LayoutData{};
        L.compactW = (W <= 468.0f);
        L.compactH = (W <= 468.0f || H <= 364.0f);

        if (L.compactW) {
            L.padL = 18.0f; L.padR = 18.0f; L.padT = 14.0f; L.padB = 16.0f;
        } else if (L.compactH) {
            L.padL = 20.0f; L.padR = 20.0f; L.padT = 14.0f; L.padB = 16.0f;
        } else {
            L.padL = 26.0f; L.padR = 26.0f; L.padT = 18.0f; L.padB = 18.0f;
        }

        float headerPadB = L.compactH ? 10.0f : 14.0f;
        float headerRowH = 28.0f;
        L.headerCenterY = L.padT + headerRowH * 0.5f;
        L.headerBottom = L.padT + headerRowH + headerPadB;

        L.markRect = { L.padL, L.headerCenterY - 11.0f, 22.0f, 22.0f };
        L.brandTextX = L.markRect.x + L.markRect.w + 9.0f;

        L.hideRect = { W - L.padR - 28.0f, L.headerCenterY - 14.0f, 28.0f, 28.0f };
        L.themeTrack = { L.hideRect.x - 8.0f - 58.0f, L.headerCenterY - 14.0f, 58.0f, 28.0f };
        L.themeLight = { L.themeTrack.x + 3.0f, L.themeTrack.y + 3.0f, 26.0f, 22.0f };
        L.themeDark = { L.themeLight.x + 26.0f, L.themeTrack.y + 3.0f, 26.0f, 22.0f };

        auto fmtPrimary = MakeFormat(dw, fontText, L.compactW ? 12.25f : 12.75f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        float browseTextW = MeasureTextWidth(dw, fmtPrimary.Get(), L"Choose video");
        float browsePadL = L.compactW ? 11.0f : 13.0f;
        float browsePadR = L.compactW ? 13.0f : 16.0f;
        float browseW = std::ceil(browsePadL + 12.5f + 6.5f + browseTextW + browsePadR);
        float browseH = 36.0f;

        float heroPadT = L.compactH ? 13.0f : 22.0f;
        float heroPadB = L.compactH ? 12.0f : 20.0f;
        L.heroTop = L.headerBottom + 1.0f;
        L.nameMaxW = std::max(80.0f, (W - L.padL - L.padR) - browseW - 16.0f);

        L.h1H = L.compactW ? 23.0f : 26.0f;
        auto fmtSubWrap = MakeFormat(dw, fontText, 12.25f, DWRITE_FONT_WEIGHT_NORMAL,
                                     DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR,
                                     DWRITE_WORD_WRAPPING_WRAP);
        const std::wstring statusStr = st.status.empty() ? L"Drop an MP4 here or choose a video." : st.status;
        L.statusH = MeasureWrappedHeight(dw, fmtSubWrap.Get(), statusStr, L.nameMaxW, 36.0f);

        float textBlockH = L.h1H + 4.0f + L.statusH;
        float heroContentH = std::max(textBlockH, browseH);
        L.heroBottom = L.heroTop + heroPadT + heroContentH + heroPadB;

        float heroMidY = L.heroTop + heroPadT + heroContentH * 0.5f;
        L.h1Y = heroMidY - textBlockH * 0.5f;
        L.statusY = L.h1Y + L.h1H + 4.0f;
        L.browseRect = { W - L.padR - browseW, heroMidY - browseH * 0.5f, browseW, browseH };

        float setPad = L.compactH ? 11.0f : 15.0f;
        float rowTextH = 18.0f + 2.0f + 17.0f;
        float rowH = setPad * 2.0f + rowTextH;
        L.settingsTop = L.heroBottom;
        L.row1MidY = L.settingsTop + rowH * 0.5f;
        L.rowSepY = L.settingsTop + rowH;
        L.row2MidY = L.rowSepY + rowH * 0.5f;
        L.settingsBottom = L.rowSepY + rowH;

        auto fmtSeg = MakeFormat(dw, fontText, 12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        float segPadX = L.compactW ? 10.0f : 13.0f;
        float fillW = std::ceil(MeasureTextWidth(dw, fmtSeg.Get(), L"Fill screen") + segPadX * 2.0f);
        float fitW = std::ceil(MeasureTextWidth(dw, fmtSeg.Get(), L"Fit video") + segPadX * 2.0f);
        float trackW = fillW + fitW + 6.0f;
        float trackH = 33.0f;
        L.layoutTrack = { W - L.padR - trackW, L.row1MidY - trackH * 0.5f, trackW, trackH };
        L.fillRect = { L.layoutTrack.x + 3.0f, L.layoutTrack.y + 3.0f, fillW, 27.0f };
        L.fitRect = { L.fillRect.x + fillW, L.layoutTrack.y + 3.0f, fitW, 27.0f };

        L.batteryRect = { W - L.padR - 44.0f, L.row2MidY - 12.5f, 44.0f, 25.0f };

        float footBtnH = 31.0f;
        float footBtnY = H - L.padB - footBtnH;
        L.footCenterY = footBtnY + footBtnH * 0.5f;

        auto fmtSec = MakeFormat(dw, fontText, 12.0f, DWRITE_FONT_WEIGHT_MEDIUM);
        float secPad = L.compactW ? 11.0f : 14.0f;
        float removeW = std::ceil(MeasureTextWidth(dw, fmtSec.Get(), L"Remove video") + secPad * 2.0f);
        const std::wstring pauseLabel = st.paused ? L"Resume" : L"Pause";
        float pauseW = std::ceil(MeasureTextWidth(dw, fmtSec.Get(), pauseLabel) + secPad * 2.0f);

        L.removeRect = { W - L.padR - removeW, footBtnY, removeW, footBtnH };
        L.pauseRect = { L.removeRect.x - 8.0f - pauseW, footBtnY, pauseW, footBtnH };

        auto fmtFoot = MakeFormat(dw, fontText, 11.75f, DWRITE_FONT_WEIGHT_NORMAL);
        auto fmtCred = MakeFormat(dw, fontText, 11.75f, DWRITE_FONT_WEIGHT_MEDIUM);
        L.footNoteX = L.padL;
        L.footNoteW = MeasureTextWidth(dw, fmtFoot.Get(), L"Primary display");
        L.sep1X = L.footNoteX + L.footNoteW + 6.5f;

        float ghTextW = MeasureTextWidth(dw, fmtCred.Get(), L"@emivico");
        float ghX = L.sep1X + 4.0f + 6.5f;
        float ghW = 13.0f + 4.5f + ghTextW;
        L.githubRect = { ghX - 4.0f, L.footCenterY - 11.0f, ghW + 8.0f, 22.0f };

        L.sep2X = ghX + ghW + 6.5f;
        float guideCenterX = L.sep2X + 4.0f + 6.5f + 6.5f;
        L.guideRect = { guideCenterX - 11.0f, L.footCenterY - 11.0f, 22.0f, 22.0f };

        float tutMarkSz = L.compactH ? 32.0f : 36.0f;
        float tutMarkGap = L.compactH ? 8.0f : 10.0f;
        float tutTitleH = L.compactH ? 21.0f : 23.0f;
        float tutSubH = 17.0f;
        float tutListMarginT = L.compactH ? 14.0f : 18.0f;
        float tutListMarginB = L.compactH ? 16.0f : 20.0f;
        float tutRowGap = L.compactH ? 9.0f : 11.0f;
        L.tutRowH = 34.0f;
        float tutCtaH = 36.0f;
        float tutCtaW = 148.0f;

        float totalTutH = tutMarkSz + tutMarkGap + tutTitleH + 3.0f + tutSubH
                        + tutListMarginT + L.tutRowH * 3.0f + tutRowGap * 2.0f
                        + tutListMarginB + tutCtaH;
        float tutTop = std::max(14.0f, (H - totalTutH) * 0.5f);

        L.tutMark = { (W - tutMarkSz) * 0.5f, tutTop, tutMarkSz, tutMarkSz };
        L.tutTitleY = L.tutMark.y + L.tutMark.h + tutMarkGap;
        L.tutSubY = L.tutTitleY + tutTitleH + 4.0f;

        float tutPadX = L.compactH ? 24.0f : 34.0f;
        L.tutListW = std::min(388.0f, W - tutPadX * 2.0f);
        L.tutListX = (W - L.tutListW) * 0.5f;

        float rowY = L.tutSubY + tutSubH + tutListMarginT;
        for (int i = 0; i < 3; ++i) {
            L.tutRowY[i] = rowY + static_cast<float>(i) * (L.tutRowH + tutRowGap);
        }
        float ctaY = L.tutRowY[2] + L.tutRowH + tutListMarginB;
        L.tutStartRect = { (W - tutCtaW) * 0.5f, ctaY, tutCtaW, tutCtaH };

        L.ctrlRect[CTRL_THEME_LIGHT] = L.themeLight;
        L.ctrlRect[CTRL_THEME_DARK] = L.themeDark;
        L.ctrlRect[CTRL_HIDE] = L.hideRect;
        L.ctrlRect[CTRL_BROWSE] = L.browseRect;
        L.ctrlRect[CTRL_FILL] = L.fillRect;
        L.ctrlRect[CTRL_FIT] = L.fitRect;
        L.ctrlRect[CTRL_BATTERY] = L.batteryRect;
        L.ctrlRect[CTRL_GITHUB] = L.githubRect;
        L.ctrlRect[CTRL_GUIDE] = L.guideRect;
        L.ctrlRect[CTRL_PAUSE] = L.pauseRect;
        L.ctrlRect[CTRL_REMOVE] = L.removeRect;
        L.ctrlRect[CTRL_TUT_START] = L.tutStartRect;
    }

    void ComputeLayout() {
        if (!dwrite_ || surfW_ < 1 || surfH_ < 1) return;
        float vpW = static_cast<float>(surfW_) / dpr_;
        float vpH = static_cast<float>(surfH_) / dpr_;
        ComputeLayoutFor(dwrite_.Get(), fontDisplay_, fontText_, state_, vpW, vpH, layout_);
        layoutDirty_ = false;
    }

    static void UploadTile(ID2D1RenderTarget* rt, GlassTile& tile, const LiquidGlass::TileMetrics& m,
                           const uint8_t* bgra, float dpr, uint64_t hash) {
        if (m.widthPx < 1 || m.heightPx < 1) { tile.valid = false; return; }
        D2D1_BITMAP_PROPERTIES props{};
        props.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
        props.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
        props.dpiX = 96.0f * dpr;
        props.dpiY = 96.0f * dpr;

        if (!tile.bmp || tile.capW != m.widthPx || tile.capH != m.heightPx) {
            tile.bmp.Reset();
            D2D1_SIZE_U sz{ static_cast<UINT32>(m.widthPx), static_cast<UINT32>(m.heightPx) };
            if (FAILED(rt->CreateBitmap(sz, bgra, static_cast<UINT32>(m.widthPx * 4), props, &tile.bmp))) {
                tile.valid = false;
                return;
            }
            tile.capW = m.widthPx;
            tile.capH = m.heightPx;
        } else {
            D2D1_RECT_U dst{ 0, 0, static_cast<UINT32>(m.widthPx), static_cast<UINT32>(m.heightPx) };
            tile.bmp->CopyFromMemory(&dst, bgra, static_cast<UINT32>(m.widthPx * 4));
        }
        tile.metrics = m;
        tile.hash = hash;
        tile.valid = true;
    }

    static void DrawCachedSingle(ID2D1RenderTarget* rt, GlassTile& tile, const LiquidGlass::Params& inP,
                                 std::vector<uint8_t>& scratch) {
        if (inP.opacity <= 0.004f || inP.w <= 0.0f || inP.h <= 0.0f) return;
        LiquidGlass::Params p = inP;
        p.chroma = 0.0f;
        uint64_t h = HashParams(p);
        if (!tile.valid || tile.hash != h) {
            LiquidGlass::TileMetrics m = LiquidGlass::ComputeTileMetrics(p);
            size_t bytes = static_cast<size_t>(m.widthPx) * static_cast<size_t>(m.heightPx) * 4u;
            if (scratch.size() < bytes) scratch.resize(bytes);
            LiquidGlass::RenderTile(scratch.data(), m.widthPx * 4, m, p, false);
            UploadTile(rt, tile, m, scratch.data(), p.dpr, h);
        }
        if (tile.valid && tile.bmp) {
            D2D1_RECT_F dst{ tile.metrics.drawX, tile.metrics.drawY,
                             tile.metrics.drawX + tile.metrics.drawW, tile.metrics.drawY + tile.metrics.drawH };
            rt->DrawBitmap(tile.bmp.Get(), dst, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        }
    }

    static void DrawCachedComposite(ID2D1RenderTarget* rt, GlassTile& tile,
                                    const LiquidGlass::Params& baseP, const LiquidGlass::Params& inTopP,
                                    std::vector<uint8_t>& scratch) {
        if (baseP.opacity <= 0.004f && inTopP.opacity <= 0.004f) return;
        LiquidGlass::Params topP = inTopP;
        topP.chroma = 0.0f;
        uint64_t h = HashParams(baseP);
        HashMix(h, HashParams(topP));
        if (!tile.valid || tile.hash != h) {
            LiquidGlass::TileMetrics m1 = LiquidGlass::ComputeTileMetrics(baseP);
            LiquidGlass::TileMetrics m2 = LiquidGlass::ComputeTileMetrics(topP);
            LiquidGlass::TileMetrics m = LiquidGlass::ComputeUnionMetrics(m1, m2, baseP.dpr);
            size_t bytes = static_cast<size_t>(m.widthPx) * static_cast<size_t>(m.heightPx) * 4u;
            if (scratch.size() < bytes) scratch.resize(bytes);
            LiquidGlass::RenderTile(scratch.data(), m.widthPx * 4, m, baseP, false);
            LiquidGlass::RenderTile(scratch.data(), m.widthPx * 4, m, topP, true);
            UploadTile(rt, tile, m, scratch.data(), baseP.dpr, h);
        }
        if (tile.valid && tile.bmp) {
            D2D1_RECT_F dst{ tile.metrics.drawX, tile.metrics.drawY,
                             tile.metrics.drawX + tile.metrics.drawW, tile.metrics.drawY + tile.metrics.drawH };
            rt->DrawBitmap(tile.bmp.Get(), dst, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        }
    }

    static D2D1_MATRIX_3X2_F IconTransform(float x, float y, float size, float viewBox) {
        float sc = size / viewBox;
        D2D1_MATRIX_3X2_F m{};
        m._11 = sc; m._22 = sc; m._31 = x; m._32 = y;
        return m;
    }

    static void DrawShellBackdrop(ID2D1RenderTarget* rt, GlassTile& tile, float W, float H,
                                  float t, bool glassActive, std::vector<uint8_t>& scratch) {
        uint64_t h = HashInit();
        HashFloat(h, t, 500.0f);
        HashMix(h, glassActive ? 1ull : 0ull);
        constexpr int bw = 256, bh = 192;
        if (!tile.valid || tile.hash != h) {
            size_t need = static_cast<size_t>(bw) * static_cast<size_t>(bh) * 4u;
            if (scratch.size() < need) scratch.resize(need);

            const float c0 = Lerp(252.0f / 255.0f, 24.0f / 255.0f, t);
            const float a0 = Lerp(0.78f, 0.74f, t);
            const float c1 = Lerp(246.0f / 255.0f, 16.0f / 255.0f, t);
            const float a1 = Lerp(0.72f, 0.69f, t);
            const float c2 = Lerp(241.0f / 255.0f, 12.0f / 255.0f, t);
            const float a2 = Lerp(0.75f, 0.76f, t);
            const float glowMax = Lerp(0.76f, 0.085f, t);
            const float solidBg = Lerp(246.0f / 255.0f, 20.0f / 255.0f, t);

            constexpr float dx = 0.42f, dy = 1.0f;
            constexpr float invLen2 = 1.0f / (dx * dx + dy * dy);
            constexpr float rx = 0.85f * 0.70f, ry = 0.55f * 0.70f;
            static constexpr float kBayer[2][2] = { { -0.375f, 0.125f }, { 0.375f, -0.125f } };

            for (int y = 0; y < bh; ++y) {
                float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(bh);
                for (int x = 0; x < bw; ++x) {
                    float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(bw);
                    float proj = std::clamp(((u - 0.29f) * dx + v * dy) * invLen2, 0.0f, 1.0f);
                    float col, alpha;
                    if (proj <= 0.56f) {
                        float k = proj / 0.56f;
                        col = Lerp(c0, c1, k);
                        alpha = Lerp(a0, a1, k);
                    } else {
                        float k = (proj - 0.56f) / 0.44f;
                        col = Lerp(c1, c2, k);
                        alpha = Lerp(a1, a2, k);
                    }

                    float pr = col * alpha;
                    float pa = alpha;
                    if (!glassActive) {
                        pr = pr + solidBg * (1.0f - pa);
                        pa = 1.0f;
                    }

                    float gx = (u - 0.14f) / rx;
                    float gy = (v + 0.06f) / ry;
                    float gd = std::sqrt(gx * gx + gy * gy);
                    if (gd < 1.0f) {
                        float ga = glowMax * (1.0f - gd);
                        pr = ga + pr * (1.0f - ga);
                        pa = ga + pa * (1.0f - ga);
                    }

                    const float dith = kBayer[y & 1][x & 1];
                    uint8_t a8 = static_cast<uint8_t>(std::clamp(std::lround(pa * 255.0f + dith), 0l, 255l));
                    uint8_t c8 = static_cast<uint8_t>(std::clamp(std::lround(pr * 255.0f + dith), 0l, 255l));
                    if (c8 > a8) c8 = a8;
                    size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(bw) + static_cast<size_t>(x)) * 4u;
                    scratch[idx + 0] = c8;
                    scratch[idx + 1] = c8;
                    scratch[idx + 2] = c8;
                    scratch[idx + 3] = a8;
                }
            }
            LiquidGlass::TileMetrics m{};
            m.widthPx = bw; m.heightPx = bh;
            UploadTile(rt, tile, m, scratch.data(), 1.0f, h);
        }
        if (tile.valid && tile.bmp) {
            rt->DrawBitmap(tile.bmp.Get(), D2D1_RECT_F{ 0.0f, 0.0f, W, H }, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        }
    }

    static void DrawSquircleBadge(ID2D1RenderTarget* rt, const LiquidGlass::RectF& r, float radius,
                                  float t, float opacity, const IconGeometries& icons, float featherSz) {
        if (opacity <= 0.004f) return;

        ComPtr<ID2D1SolidColorBrush> shBrush;
        rt->CreateSolidColorBrush(GrayColor(0.0f, Lerp(0.14f, 0.30f, t) * opacity), &shBrush);
        if (shBrush) {
            D2D1_ROUNDED_RECT shR{ { r.x, r.y + 1.2f, r.x + r.w, r.y + r.h + 1.4f }, radius, radius };
            rt->FillRoundedRectangle(shR, shBrush.Get());
        }

        ComPtr<ID2D1SolidColorBrush> bodyBrush;
        rt->CreateSolidColorBrush(MixGray(0.102f, 0.918f, t, opacity), &bodyBrush);
        D2D1_ROUNDED_RECT rr{ ToD2DRect(r), radius, radius };
        if (bodyBrush) rt->FillRoundedRectangle(rr, bodyBrush.Get());

        ComPtr<ID2D1SolidColorBrush> rimBrush;
        rt->CreateSolidColorBrush(GrayColor(1.0f, Lerp(0.22f, 0.72f, t) * opacity), &rimBrush);
        if (rimBrush) {
            D2D1_ROUNDED_RECT insetR{ { r.x + 0.5f, r.y + 0.5f, r.x + r.w - 0.5f, r.y + r.h - 0.5f },
                                      std::max(1.0f, radius - 0.5f), std::max(1.0f, radius - 0.5f) };
            rt->DrawRoundedRectangle(insetR, rimBrush.Get(), 0.9f);
        }

        if (icons.feather) {
            ComPtr<ID2D1SolidColorBrush> fg;
            rt->CreateSolidColorBrush(MixGray(0.969f, 0.071f, t, opacity), &fg);
            if (fg) {
                D2D1_MATRIX_3X2_F prev;
                rt->GetTransform(&prev);
                float fx = r.x + (r.w - featherSz) * 0.5f;
                float fy = r.y + (r.h - featherSz) * 0.5f;
                rt->SetTransform(IconTransform(fx, fy, featherSz, 24.0f));
                rt->FillGeometry(icons.feather.Get(), fg.Get());
                rt->SetTransform(prev);
            }
        }
    }

    static void DrawSunIcon(ID2D1RenderTarget* rt, float cx, float cy, float size,
                            ID2D1SolidColorBrush* brush, ID2D1StrokeStyle* roundStyle) {
        D2D1_MATRIX_3X2_F prev;
        rt->GetTransform(&prev);
        rt->SetTransform(IconTransform(cx - size * 0.5f, cy - size * 0.5f, size, 16.0f));
        rt->DrawEllipse(D2D1_ELLIPSE{ { 8.0f, 8.0f }, 3.0f, 3.0f }, brush, 1.45f);
        const float rays[8][4] = {
            { 8.0f, 1.8f, 8.0f, 3.2f }, { 8.0f, 12.8f, 8.0f, 14.2f },
            { 1.8f, 8.0f, 3.2f, 8.0f }, { 12.8f, 8.0f, 14.2f, 8.0f },
            { 3.6f, 3.6f, 4.6f, 4.6f }, { 11.4f, 11.4f, 12.4f, 12.4f },
            { 12.4f, 3.6f, 11.4f, 4.6f }, { 4.6f, 11.4f, 3.6f, 12.4f }
        };
        for (const auto& r : rays) {
            rt->DrawLine(D2D1_POINT_2F{ r[0], r[1] }, D2D1_POINT_2F{ r[2], r[3] }, brush, 1.35f, roundStyle);
        }
        rt->SetTransform(prev);
    }

    static void DrawMoonIcon(ID2D1RenderTarget* rt, float cx, float cy, float size,
                             const IconGeometries& icons, ID2D1SolidColorBrush* brush) {
        if (!icons.moon) return;
        D2D1_MATRIX_3X2_F prev;
        rt->GetTransform(&prev);
        rt->SetTransform(IconTransform(cx - size * 0.5f, cy - size * 0.5f, size, 16.0f));
        rt->DrawGeometry(icons.moon.Get(), brush, 1.45f, icons.roundStroke.Get());
        rt->SetTransform(prev);
    }

    static void DrawCloseIcon(ID2D1RenderTarget* rt, float cx, float cy, float size,
                              ID2D1SolidColorBrush* brush, ID2D1StrokeStyle* roundStyle) {
        D2D1_MATRIX_3X2_F prev;
        rt->GetTransform(&prev);
        rt->SetTransform(IconTransform(cx - size * 0.5f, cy - size * 0.5f, size, 12.0f));
        rt->DrawLine(D2D1_POINT_2F{ 2.2f, 2.2f }, D2D1_POINT_2F{ 9.8f, 9.8f }, brush, 1.5f, roundStyle);
        rt->DrawLine(D2D1_POINT_2F{ 9.8f, 2.2f }, D2D1_POINT_2F{ 2.2f, 9.8f }, brush, 1.5f, roundStyle);
        rt->SetTransform(prev);
    }

    static void DrawPlusIcon(ID2D1RenderTarget* rt, float x, float cy, float size,
                             ID2D1SolidColorBrush* brush, ID2D1StrokeStyle* roundStyle) {
        D2D1_MATRIX_3X2_F prev;
        rt->GetTransform(&prev);
        rt->SetTransform(IconTransform(x, cy - size * 0.5f, size, 14.0f));
        rt->DrawLine(D2D1_POINT_2F{ 7.0f, 2.2f }, D2D1_POINT_2F{ 7.0f, 11.8f }, brush, 1.8f, roundStyle);
        rt->DrawLine(D2D1_POINT_2F{ 2.2f, 7.0f }, D2D1_POINT_2F{ 11.8f, 7.0f }, brush, 1.8f, roundStyle);
        rt->SetTransform(prev);
    }

    static void DrawOctocatIcon(ID2D1RenderTarget* rt, float x, float cy, float size,
                                const IconGeometries& icons, ID2D1SolidColorBrush* brush) {
        if (!icons.octocat) return;
        D2D1_MATRIX_3X2_F prev;
        rt->GetTransform(&prev);
        rt->SetTransform(IconTransform(x, cy - size * 0.5f, size, 16.0f));
        rt->FillGeometry(icons.octocat.Get(), brush);
        rt->SetTransform(prev);
    }

    static void DrawGuideIcon(ID2D1RenderTarget* rt, float cx, float cy, float size,
                              const IconGeometries& icons, ID2D1SolidColorBrush* brush) {
        D2D1_MATRIX_3X2_F prev;
        rt->GetTransform(&prev);
        rt->SetTransform(IconTransform(cx - size * 0.5f, cy - size * 0.5f, size, 16.0f));
        rt->DrawEllipse(D2D1_ELLIPSE{ { 8.0f, 8.0f }, 6.4f, 6.4f }, brush, 1.3f);
        if (icons.questionHook) {
            rt->DrawGeometry(icons.questionHook.Get(), brush, 1.35f, icons.roundStroke.Get());
        }
        rt->FillEllipse(D2D1_ELLIPSE{ { 8.0f, 11.45f }, 0.85f, 0.85f }, brush);
        rt->SetTransform(prev);
    }

    static void DrawTutorialIcon(ID2D1RenderTarget* rt, int idx, float cx, float cy, float size,
                                 const IconGeometries& icons, ID2D1SolidColorBrush* brush) {
        D2D1_MATRIX_3X2_F prev;
        rt->GetTransform(&prev);
        rt->SetTransform(IconTransform(cx - size * 0.5f, cy - size * 0.5f, size, 16.0f));
        if (idx == 0) {
            rt->DrawRoundedRectangle(D2D1_ROUNDED_RECT{ { 2.0f, 3.0f, 14.0f, 13.0f }, 2.4f, 2.4f }, brush, 1.35f);
            if (icons.playTri) rt->FillGeometry(icons.playTri.Get(), brush);
        } else if (idx == 1) {
            if (icons.bolt) rt->DrawGeometry(icons.bolt.Get(), brush, 1.3f, icons.roundStroke.Get());
        } else {
            rt->DrawRoundedRectangle(D2D1_ROUNDED_RECT{ { 2.0f, 2.6f, 14.0f, 11.0f }, 2.2f, 2.2f }, brush, 1.35f);
            rt->DrawLine(D2D1_POINT_2F{ 5.2f, 13.4f }, D2D1_POINT_2F{ 10.8f, 13.4f }, brush, 1.35f, icons.roundStroke.Get());
        }
        rt->SetTransform(prev);
    }

    static void DrawScene(ID2D1RenderTarget* rt, IDWriteFactory* dw, const IconGeometries& icons,
                          const std::wstring& fontDisp, const std::wstring& fontText,
                          const RenderSnapshot& S, const LayoutData& L,
                          GlassTileSet& tiles, std::vector<uint8_t>& scratch) {
        rt->BeginDraw();
        rt->Clear(D2D1_COLOR_F{ 0.0f, 0.0f, 0.0f, 0.0f });

        const float W = S.vpW;
        const float H = S.vpH;
        const float t = S.themeMix;
        const float tut = S.tutMix;
        const float mainOp = 1.0f - tut;
        const float mainTextOp = std::max(0.0f, 1.0f - tut * 1.15f);

        DrawShellBackdrop(rt, tiles.shellBg, W, H, t, S.glassActive, scratch);
        {
            ComPtr<ID2D1SolidColorBrush> borderAll, borderTop;
            rt->CreateSolidColorBrush(GrayColor(1.0f, Lerp(0.52f, 0.07f, t)), &borderAll);
            rt->CreateSolidColorBrush(GrayColor(1.0f, Lerp(0.92f, 0.14f, t)), &borderTop);
            if (borderAll) rt->DrawRectangle(D2D1_RECT_F{ 0.5f, 0.5f, W - 0.5f, H - 0.5f }, borderAll.Get(), 1.0f);
            if (borderTop) rt->DrawLine(D2D1_POINT_2F{ 0.0f, 0.5f }, D2D1_POINT_2F{ W, 0.5f }, borderTop.Get(), 1.0f);
        }

        auto makeBrush = [&](D2D1_COLOR_F c) {
            ComPtr<ID2D1SolidColorBrush> b;
            rt->CreateSolidColorBrush(c, &b);
            return b;
        };

        if (mainTextOp > 0.01f) {
            auto brInk = makeBrush(MixGray(17.0f / 255.0f, 245.0f / 255.0f, t, mainTextOp));
            auto brMuted = makeBrush(MixGray(107.0f / 255.0f, 150.0f / 255.0f, t, mainTextOp));
            auto brMutedDim = makeBrush(MixGray(154.0f / 255.0f, 102.0f / 255.0f, t, mainTextOp));
            auto brLine = makeBrush(MixGray(0.0f, 1.0f, t, 0.068f * mainTextOp, 0.072f * mainTextOp));
            auto brLineBar = makeBrush(MixGray(0.0f, 1.0f, t, 0.055f * mainTextOp, 0.058f * mainTextOp));
            auto brPrimaryInk = makeBrush(MixGray(1.0f, 17.0f / 255.0f, t, mainTextOp));
            auto brSegInactive = makeBrush(MixGray(96.0f / 255.0f, 156.0f / 255.0f, t, mainTextOp));
            auto brSegActive = makeBrush(MixGray(17.0f / 255.0f, 1.0f, t, mainTextOp));

            if (mainOp > 0.004f) {
                auto pThemeTrack = LiquidGlass::MakeSegTrack(L.themeTrack, W, H, S.dpr, t, mainOp);
                LiquidGlass::RectF themePillR = LiquidGlass::LerpRect(L.themeLight, L.themeDark, S.slideTheme);
                auto pThemePill = LiquidGlass::MakeSegPill(themePillR, W, H, S.dpr, t,
                                                           S.segThemeHover, S.segThemePress,
                                                           S.segThemePtrX, S.segThemePtrY, mainOp);
                DrawCachedComposite(rt, tiles.themeSeg, pThemeTrack, pThemePill, scratch);

                float hideOp = std::max(S.hover[CTRL_HIDE], S.press[CTRL_HIDE]) * mainOp;
                if (hideOp > 0.004f) {
                    auto pHide = LiquidGlass::MakeHeaderGhost(L.hideRect, W, H, S.dpr, t,
                                                              S.hover[CTRL_HIDE], S.press[CTRL_HIDE],
                                                              S.ptrX[CTRL_HIDE], S.ptrY[CTRL_HIDE], hideOp);
                    DrawCachedSingle(rt, tiles.hideBtn, pHide, scratch);
                }

                auto pBrowse = LiquidGlass::MakePrimary(L.browseRect, W, H, S.dpr, t,
                                                        S.hover[CTRL_BROWSE], S.press[CTRL_BROWSE], false,
                                                        S.ptrX[CTRL_BROWSE], S.ptrY[CTRL_BROWSE], mainOp);
                DrawCachedSingle(rt, tiles.browseBtn, pBrowse, scratch);

                auto pLayTrack = LiquidGlass::MakeSegTrack(L.layoutTrack, W, H, S.dpr, t, mainOp);
                LiquidGlass::RectF layPillR = LiquidGlass::LerpRect(L.fillRect, L.fitRect, S.slideLayout);
                auto pLayPill = LiquidGlass::MakeSegPill(layPillR, W, H, S.dpr, t,
                                                         S.segLayoutHover, S.segLayoutPress,
                                                         S.segLayoutPtrX, S.segLayoutPtrY, mainOp);
                DrawCachedComposite(rt, tiles.layoutSeg, pLayTrack, pLayPill, scratch);

                auto pSwTrack = LiquidGlass::MakeSwitchTrack(L.batteryRect, W, H, S.dpr, t, S.checkedBattery, mainOp);
                auto pSwThumb = LiquidGlass::MakeSwitchThumb(L.batteryRect, W, H, S.dpr, t, S.checkedBattery,
                                                             S.swHover, S.swPress, S.swPtrX, S.swPtrY, mainOp);
                DrawCachedComposite(rt, tiles.batterySwitch, pSwTrack, pSwThumb, scratch);

                auto pPause = LiquidGlass::MakeSecondary(L.pauseRect, W, H, S.dpr, t,
                                                         S.hover[CTRL_PAUSE], S.press[CTRL_PAUSE], !S.state.hasVideo,
                                                         S.ptrX[CTRL_PAUSE], S.ptrY[CTRL_PAUSE], mainOp);
                DrawCachedSingle(rt, tiles.pauseBtn, pPause, scratch);

                auto pRemove = LiquidGlass::MakeSecondary(L.removeRect, W, H, S.dpr, t,
                                                          S.hover[CTRL_REMOVE], S.press[CTRL_REMOVE], !S.state.canRemove,
                                                          S.ptrX[CTRL_REMOVE], S.ptrY[CTRL_REMOVE], mainOp);
                DrawCachedSingle(rt, tiles.removeBtn, pRemove, scratch);
            }

            DrawSquircleBadge(rt, L.markRect, 6.5f, t, mainTextOp, icons, 14.0f);
            auto fmtBrand = MakeFormat(dw, fontDisp, 13.75f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                       DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            DrawTrimmedText(rt, dw, fmtBrand.Get(), L"Featherwallpaper",
                            D2D1_RECT_F{ L.brandTextX, L.headerCenterY - 12.0f, L.themeTrack.x - 10.0f, L.headerCenterY + 12.0f },
                            brInk.Get(), true);

            bool isDark = S.themeMix > 0.5f;
            auto brSun = (!isDark || S.hoverId == CTRL_THEME_LIGHT) ? brSegActive : brSegInactive;
            auto brMoon = (isDark || S.hoverId == CTRL_THEME_DARK) ? brSegActive : brSegInactive;
            DrawSunIcon(rt, L.themeLight.x + L.themeLight.w * 0.5f, L.themeLight.y + L.themeLight.h * 0.5f,
                        12.5f, brSun.Get(), icons.roundStroke.Get());
            DrawMoonIcon(rt, L.themeDark.x + L.themeDark.w * 0.5f, L.themeDark.y + L.themeDark.h * 0.5f,
                         12.0f, icons, brMoon.Get());

            auto brClose = (S.hoverId == CTRL_HIDE) ? brInk : brMuted;
            DrawCloseIcon(rt, L.hideRect.x + L.hideRect.w * 0.5f, L.hideRect.y + L.hideRect.h * 0.5f,
                          10.5f, brClose.Get(), icons.roundStroke.Get());

            if (brLineBar) {
                rt->DrawLine(D2D1_POINT_2F{ L.padL, L.headerBottom + 0.5f },
                             D2D1_POINT_2F{ W - L.padR, L.headerBottom + 0.5f }, brLineBar.Get(), 1.0f);
            }

            const std::wstring title = (S.state.hasVideo && !S.state.filename.empty())
                ? S.state.filename : L"Choose a wallpaper";
            auto fmtH1 = MakeFormat(dw, fontDisp, L.compactW ? 18.5f : 21.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            DrawTrimmedText(rt, dw, fmtH1.Get(), title,
                            D2D1_RECT_F{ L.padL, L.h1Y, L.padL + L.nameMaxW, L.h1Y + L.h1H + 4.0f },
                            brInk.Get(), true);

            const std::wstring status = S.state.status.empty()
                ? L"Drop an MP4 here or choose a video." : S.state.status;
            auto fmtStatus = MakeFormat(dw, fontText, 12.25f, DWRITE_FONT_WEIGHT_NORMAL,
                                        DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR,
                                        DWRITE_WORD_WRAPPING_WRAP);
            DrawTrimmedText(rt, dw, fmtStatus.Get(), status,
                            D2D1_RECT_F{ L.padL, L.statusY, L.padL + L.nameMaxW, L.statusY + L.statusH + 2.0f },
                            brMuted.Get(), true);

            float bPadL = L.compactW ? 11.0f : 13.0f;
            float bCenterY = L.browseRect.y + L.browseRect.h * 0.5f;
            DrawPlusIcon(rt, L.browseRect.x + bPadL, bCenterY, 12.5f, brPrimaryInk.Get(), icons.roundStroke.Get());
            auto fmtPrimary = MakeFormat(dw, fontText, L.compactW ? 12.25f : 12.75f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                         DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            DrawTrimmedText(rt, dw, fmtPrimary.Get(), L"Choose video",
                            D2D1_RECT_F{ L.browseRect.x + bPadL + 12.5f + 6.5f, L.browseRect.y,
                                         L.browseRect.x + L.browseRect.w - 4.0f, L.browseRect.y + L.browseRect.h },
                            brPrimaryInk.Get(), false);

            if (brLine) {
                rt->DrawLine(D2D1_POINT_2F{ L.padL, L.settingsTop + 0.5f }, D2D1_POINT_2F{ W - L.padR, L.settingsTop + 0.5f }, brLine.Get(), 1.0f);
                rt->DrawLine(D2D1_POINT_2F{ L.padL, L.rowSepY + 0.5f }, D2D1_POINT_2F{ W - L.padR, L.rowSepY + 0.5f }, brLine.Get(), 1.0f);
                rt->DrawLine(D2D1_POINT_2F{ L.padL, L.settingsBottom + 0.5f }, D2D1_POINT_2F{ W - L.padR, L.settingsBottom + 0.5f }, brLine.Get(), 1.0f);
            }

            auto fmtLabel = MakeFormat(dw, fontText, 13.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            auto fmtHint = MakeFormat(dw, fontText, 12.25f, DWRITE_FONT_WEIGHT_NORMAL);

            float r1TextTop = L.row1MidY - 18.5f;
            DrawTrimmedText(rt, dw, fmtLabel.Get(), L"Screen layout",
                            D2D1_RECT_F{ L.padL, r1TextTop, L.layoutTrack.x - 14.0f, r1TextTop + 20.0f },
                            brInk.Get(), true);
            DrawTrimmedText(rt, dw, fmtHint.Get(),
                            S.state.fill ? L"Crop the edges to fill your screen." : L"Keep the entire frame visible.",
                            D2D1_RECT_F{ L.padL, r1TextTop + 20.0f, L.layoutTrack.x - 14.0f, r1TextTop + 38.0f },
                            brMuted.Get(), true);

            bool fillOn = S.slideLayout < 0.5f;
            auto fmtSegActive = MakeFormat(dw, fontText, 12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                           DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            auto fmtSegInact = MakeFormat(dw, fontText, 12.0f, DWRITE_FONT_WEIGHT_MEDIUM,
                                          DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            DrawTrimmedText(rt, dw, fillOn ? fmtSegActive.Get() : fmtSegInact.Get(), L"Fill screen",
                            ToD2DRect(L.fillRect),
                            (fillOn || S.hoverId == CTRL_FILL) ? brSegActive.Get() : brSegInactive.Get(), false);
            DrawTrimmedText(rt, dw, !fillOn ? fmtSegActive.Get() : fmtSegInact.Get(), L"Fit video",
                            ToD2DRect(L.fitRect),
                            (!fillOn || S.hoverId == CTRL_FIT) ? brSegActive.Get() : brSegInactive.Get(), false);

            float r2TextTop = L.row2MidY - 18.5f;
            DrawTrimmedText(rt, dw, fmtLabel.Get(), L"Pause on battery",
                            D2D1_RECT_F{ L.padL, r2TextTop, L.batteryRect.x - 14.0f, r2TextTop + 20.0f },
                            brInk.Get(), true);
            DrawTrimmedText(rt, dw, fmtHint.Get(), L"Resume when power is connected.",
                            D2D1_RECT_F{ L.padL, r2TextTop + 20.0f, L.batteryRect.x - 14.0f, r2TextTop + 38.0f },
                            brMuted.Get(), true);

            auto fmtFoot = MakeFormat(dw, fontText, 11.75f, DWRITE_FONT_WEIGHT_NORMAL,
                                      DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            auto fmtCred = MakeFormat(dw, fontText, 11.75f, DWRITE_FONT_WEIGHT_MEDIUM,
                                      DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            DrawTrimmedText(rt, dw, fmtFoot.Get(), L"Primary display",
                            D2D1_RECT_F{ L.footNoteX, L.footCenterY - 10.0f, L.footNoteX + L.footNoteW + 4.0f, L.footCenterY + 10.0f },
                            brMuted.Get(), false);
            DrawTrimmedText(rt, dw, fmtFoot.Get(), L"\u00B7",
                            D2D1_RECT_F{ L.sep1X, L.footCenterY - 10.5f, L.sep1X + 8.0f, L.footCenterY + 9.5f },
                            brMutedDim.Get(), false);

            auto brGh = (S.hoverId == CTRL_GITHUB) ? brInk : brMuted;
            float ghIconX = L.githubRect.x + 4.0f;
            DrawOctocatIcon(rt, ghIconX, L.footCenterY, 13.0f, icons, brGh.Get());
            DrawTrimmedText(rt, dw, fmtCred.Get(), L"@emivico",
                            D2D1_RECT_F{ ghIconX + 13.0f + 4.5f, L.footCenterY - 10.0f, L.githubRect.x + L.githubRect.w + 4.0f, L.footCenterY + 10.0f },
                            brGh.Get(), false);

            DrawTrimmedText(rt, dw, fmtFoot.Get(), L"\u00B7",
                            D2D1_RECT_F{ L.sep2X, L.footCenterY - 10.5f, L.sep2X + 8.0f, L.footCenterY + 9.5f },
                            brMutedDim.Get(), false);

            auto brGuide = (S.hoverId == CTRL_GUIDE) ? brInk : brMuted;
            DrawGuideIcon(rt, L.guideRect.x + L.guideRect.w * 0.5f, L.guideRect.y + L.guideRect.h * 0.5f,
                          13.0f, icons, brGuide.Get());

            auto fmtSec = MakeFormat(dw, fontText, 12.0f, DWRITE_FONT_WEIGHT_MEDIUM,
                                     DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            auto brPauseDisabled = makeBrush(MixGray(107.0f / 255.0f, 150.0f / 255.0f, t, 0.52f * mainTextOp));
            DrawTrimmedText(rt, dw, fmtSec.Get(), S.state.paused ? L"Resume" : L"Pause",
                            ToD2DRect(L.pauseRect),
                            S.state.hasVideo ? brInk.Get() : brPauseDisabled.Get(), false);

            ComPtr<ID2D1SolidColorBrush> brRemove;
            if (!S.state.canRemove) {
                brRemove = brPauseDisabled;
            } else if (S.hoverId == CTRL_REMOVE) {
                brRemove = makeBrush(MixRGBA(166.0f / 255.0f, 52.0f / 255.0f, 72.0f / 255.0f, mainTextOp,
                                             244.0f / 255.0f, 153.0f / 255.0f, 168.0f / 255.0f, mainTextOp, t));
            } else {
                brRemove = brInk;
            }
            DrawTrimmedText(rt, dw, fmtSec.Get(), L"Remove video",
                            ToD2DRect(L.removeRect), brRemove.Get(), false);
        }

        if (tut > 0.004f) {
            auto scrimBrush = makeBrush(MixGray(248.0f / 255.0f, 18.0f / 255.0f, t, 0.36f * tut, 0.40f * tut));
            if (scrimBrush) {
                rt->FillRectangle(D2D1_RECT_F{ 0.0f, 0.0f, W, H }, scrimBrush.Get());
            }

            float slideY = (1.0f - tut) * 6.0f;

            LiquidGlass::RectF ctaR = L.tutStartRect;
            ctaR.y += slideY;
            auto pCta = LiquidGlass::MakePrimary(ctaR, W, H, S.dpr, t,
                                                 S.hover[CTRL_TUT_START], S.press[CTRL_TUT_START], false,
                                                 S.ptrX[CTRL_TUT_START], S.ptrY[CTRL_TUT_START], tut);
            DrawCachedSingle(rt, tiles.tutStartBtn, pCta, scratch);

            auto brInk = makeBrush(MixGray(17.0f / 255.0f, 245.0f / 255.0f, t, tut));
            auto brMuted = makeBrush(MixGray(107.0f / 255.0f, 150.0f / 255.0f, t, tut));
            auto brCtaInk = makeBrush(MixGray(1.0f, 17.0f / 255.0f, t, tut));
            auto brIconBg = makeBrush(MixGray(0.0f, 1.0f, t, 0.045f * tut, 0.065f * tut));
            auto brIconRing = makeBrush(MixGray(0.0f, 1.0f, t, 0.060f * tut, 0.085f * tut));

            LiquidGlass::RectF markR = L.tutMark;
            markR.y += slideY;
            DrawSquircleBadge(rt, markR, L.compactH ? 9.0f : 10.5f, t, tut, icons, L.compactH ? 18.0f : 20.0f);

            auto fmtTutTitle = MakeFormat(dw, fontDisp, L.compactH ? 17.0f : 18.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                          DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
            DrawTrimmedText(rt, dw, fmtTutTitle.Get(), L"Welcome to Featherwallpaper",
                            D2D1_RECT_F{ 16.0f, L.tutTitleY + slideY, W - 16.0f, L.tutTitleY + slideY + 28.0f },
                            brInk.Get(), false);

            auto fmtTutSub = MakeFormat(dw, fontText, 12.25f, DWRITE_FONT_WEIGHT_NORMAL,
                                        DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
            DrawTrimmedText(rt, dw, fmtTutSub.Get(), L"Feather-light live wallpapers for your desktop.",
                            D2D1_RECT_F{ 16.0f, L.tutSubY + slideY, W - 16.0f, L.tutSubY + slideY + 20.0f },
                            brMuted.Get(), false);

            static const wchar_t* kTitles[3] = {
                L"Drop any MP4",
                L"Zero-effort efficiency",
                L"Quiet in the background"
            };
            static const wchar_t* kDescs[3] = {
                L"Click Choose video or drop an MP4 anywhere here.",
                L"Auto-pauses behind windows and on battery to stay light.",
                L"Closing hides this window while your wallpaper keeps playing."
            };
            auto fmtItemT = MakeFormat(dw, fontText, 12.75f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            auto fmtItemD = MakeFormat(dw, fontText, 11.75f, DWRITE_FONT_WEIGHT_NORMAL);

            for (int i = 0; i < 3; ++i) {
                float ry = L.tutRowY[i] + slideY;
                float iconY = ry + (L.tutRowH - 28.0f) * 0.5f;
                D2D1_ROUNDED_RECT iconBox{ { L.tutListX, iconY, L.tutListX + 28.0f, iconY + 28.0f }, 8.0f, 8.0f };
                if (brIconBg) rt->FillRoundedRectangle(iconBox, brIconBg.Get());
                if (brIconRing) {
                    D2D1_ROUNDED_RECT ringBox{ { L.tutListX + 0.5f, iconY + 0.5f, L.tutListX + 27.5f, iconY + 27.5f }, 7.5f, 7.5f };
                    rt->DrawRoundedRectangle(ringBox, brIconRing.Get(), 1.0f);
                }
                DrawTutorialIcon(rt, i, L.tutListX + 14.0f, iconY + 14.0f, 14.0f, icons, brInk.Get());

                float tx = L.tutListX + 28.0f + 12.0f;
                float txR = L.tutListX + L.tutListW;
                DrawTrimmedText(rt, dw, fmtItemT.Get(), kTitles[i],
                                D2D1_RECT_F{ tx, ry, txR, ry + 18.0f }, brInk.Get(), true);
                DrawTrimmedText(rt, dw, fmtItemD.Get(), kDescs[i],
                                D2D1_RECT_F{ tx, ry + 17.5f, txR, ry + 36.0f }, brMuted.Get(), true);
            }

            auto fmtCta = MakeFormat(dw, fontText, 13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                     DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            DrawTrimmedText(rt, dw, fmtCta.Get(), L"Get started", ToD2DRect(ctaR), brCtaInk.Get(), false);
        }

        if (S.focusVisible && S.focusId >= 0 && S.focusId < CTRL_COUNT) {
            bool validFocus = (tut > 0.5f) ? (S.focusId == CTRL_TUT_START) : (S.focusId != CTRL_TUT_START);
            if (validFocus) {
                LiquidGlass::RectF fr = L.ctrlRect[S.focusId];
                float rad = (S.focusId == CTRL_GITHUB) ? 6.0f : std::min(fr.w, fr.h) * 0.5f + 2.0f;
                D2D1_ROUNDED_RECT rr{ { fr.x - 2.0f, fr.y - 2.0f, fr.x + fr.w + 2.0f, fr.y + fr.h + 2.0f }, rad, rad };
                auto brFocus = makeBrush(MixGray(38.0f / 255.0f, 230.0f / 255.0f, t, 0.90f));
                if (brFocus) rt->DrawRoundedRectangle(rr, brFocus.Get(), 2.0f);
            }
        }

        if (S.dropOverlay) {
            D2D1_ROUNDED_RECT dropR{ { 10.0f, 10.0f, W - 10.0f, H - 10.0f }, 14.0f, 14.0f };
            auto brBg = makeBrush(MixGray(248.0f / 255.0f, 20.0f / 255.0f, t, 0.93f));
            auto brBdr = makeBrush(MixGray(24.0f / 255.0f, 235.0f / 255.0f, t, 0.34f));
            auto brInk = makeBrush(MixGray(22.0f / 255.0f, 245.0f / 255.0f, t, 1.0f));
            auto brSub = makeBrush(MixGray(107.0f / 255.0f, 150.0f / 255.0f, t, 1.0f));
            if (brBg) rt->FillRoundedRectangle(dropR, brBg.Get());
            if (brBdr) rt->DrawRoundedRectangle(dropR, brBdr.Get(), 1.5f, icons.dashedStroke.Get());
            auto fmtT = MakeFormat(dw, fontDisp, 17.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                   DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
            auto fmtS = MakeFormat(dw, fontText, 12.0f, DWRITE_FONT_WEIGHT_NORMAL,
                                   DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
            float cy = H * 0.5f;
            DrawTrimmedText(rt, dw, fmtT.Get(), L"Drop MP4 to set wallpaper",
                            D2D1_RECT_F{ 20.0f, cy - 22.0f, W - 20.0f, cy + 4.0f }, brInk.Get(), false);
            DrawTrimmedText(rt, dw, fmtS.Get(), L"Release to import one local .mp4 file",
                            D2D1_RECT_F{ 20.0f, cy + 4.0f, W - 20.0f, cy + 24.0f }, brSub.Get(), false);
        }

        rt->EndDraw();
    }

    RenderSnapshot CaptureSnapshot() const {
        RenderSnapshot s{};
        s.state = state_;
        s.vpW = static_cast<float>(surfW_) / dpr_;
        s.vpH = static_cast<float>(surfH_) / dpr_;
        s.dpr = dpr_;
        s.themeMix = themeMix_;
        s.tutMix = tutMix_;
        s.slideTheme = slideTheme_;
        s.slideLayout = slideLayout_;
        s.checkedBattery = checkedBattery_;
        s.hoverId = hoverId_;
        s.pressId = pressId_;
        s.focusId = focusId_;
        s.focusVisible = focusVisible_;
        s.dropOverlay = dropOverlay_;
        s.glassActive = glassActive_;
        for (int i = 0; i < CTRL_COUNT; ++i) {
            s.hover[i] = hover_[i];
            s.press[i] = press_[i];
            s.ptrX[i] = ptrX_[i];
            s.ptrY[i] = ptrY_[i];
        }
        s.segThemeHover = segThemeHover_; s.segThemePress = segThemePress_;
        s.segThemePtrX = segThemePtrX_; s.segThemePtrY = segThemePtrY_;
        s.segLayoutHover = segLayoutHover_; s.segLayoutPress = segLayoutPress_;
        s.segLayoutPtrX = segLayoutPtrX_; s.segLayoutPtrY = segLayoutPtrY_;
        s.swHover = swHover_; s.swPress = swPress_;
        s.swPtrX = swPtrX_; s.swPtrY = swPtrY_;
        return s;
    }

    void RenderToSurface() {
        if (!dcRt_ || !dibDc_ || surfW_ < 1 || surfH_ < 1) return;
        if (layoutDirty_) ComputeLayout();

        RenderSnapshot snap = CaptureSnapshot();
        DrawScene(dcRt_.Get(), dwrite_.Get(), icons_, fontDisplay_, fontText_, snap, layout_, tiles_, tileScratch_);
        GdiFlush();
    }

    void BlitSurface() const {
        if (!hwnd_ || !IsWindow(hwnd_) || !dibDc_ || surfW_ < 1 || surfH_ < 1) return;
        HDC dc = GetDC(hwnd_);
        if (dc) {
            BitBlt(dc, 0, 0, surfW_, surfH_, dibDc_, 0, 0, SRCCOPY);
            ReleaseDC(hwnd_, dc);
        }
    }

    void EnableLayeredAlpha(uint8_t alpha, bool syncPaint) {
        if (!hwnd_ || !IsWindow(hwnd_)) return;
        if (!layeredStyle_) {
            LONG_PTR ex = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
            SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, ex | WS_EX_LAYERED);
            layeredStyle_ = true;
        }
        SetLayeredWindowAttributes(hwnd_, 0, alpha, LWA_ALPHA);
        if (syncPaint) {
            RedrawWindow(hwnd_, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
        }
    }

    void ClearLayeredStyle(bool restoreSurface) {
        if (!hwnd_ || !IsWindow(hwnd_)) {
            layeredStyle_ = false;
            return;
        }
        if (layeredStyle_) {
            LONG_PTR ex = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
            SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, ex & ~WS_EX_LAYERED);
            layeredStyle_ = false;
            if (restoreSurface) {
                ApplyBackdrop();
                SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
                RedrawWindow(hwnd_, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            }
        }
    }

    void PresentWithFadeIn() {
        if (!hwnd_ || !IsWindow(hwnd_)) return;
        if (PrefersReducedMotion()) {
            fadeMode_ = FADE_NONE;
            winAlpha_ = 1.0f;
            ClearLayeredStyle(false);
            if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
            ShowWindow(hwnd_, SW_SHOW);
            BlitSurface();
            UpdateWindow(hwnd_);
            SetForegroundWindow(hwnd_);
            return;
        }

        EnableLayeredAlpha(0, false);
        if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
        ShowWindow(hwnd_, SW_SHOW);

        BlitSurface();
        UpdateWindow(hwnd_);
        SetForegroundWindow(hwnd_);

        fadeMode_ = FADE_IN;
        winAlpha_ = 0.0f;
        fadeStartAlpha_ = 0.0f;
        fadeDurationMs_ = kFadeInMs;
        fadeStartTick_ = GetTickCount64();
        StartAnimTimer();
    }

    void FinishHide() {
        fadeMode_ = FADE_NONE;
        winAlpha_ = 0.0f;
        StopAnimTimer();
        trackingMouse_ = false;
        if (hwnd_ && IsWindow(hwnd_)) {
            if (GetCapture() == hwnd_) ReleaseCapture();
            ShowWindow(hwnd_, SW_HIDE);
            ClearLayeredStyle(false);
        }

        tileScratch_.clear();
        tileScratch_.shrink_to_fit();
        SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
    }

    void RedrawNow() {
        if (!hwnd_ || !IsWindow(hwnd_)) return;
        RenderToSurface();
        HDC dc = GetDC(hwnd_);
        if (dc && dibDc_) {
            BitBlt(dc, 0, 0, surfW_, surfH_, dibDc_, 0, 0, SRCCOPY);
            ReleaseDC(hwnd_, dc);
        } else {
            if (dc) ReleaseDC(hwnd_, dc);
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }

    void ResetInteractiveAnim() {
        for (int i = 0; i < CTRL_COUNT; ++i) {
            hover_[i] = hoverT_[i] = 0.0f;
            press_[i] = pressT_[i] = 0.0f;
            ptrX_[i] = ptrY_[i] = 0.0f;
        }
        segThemeHover_ = segThemeHoverT_ = segThemePress_ = segThemePressT_ = 0.0f;
        segLayoutHover_ = segLayoutHoverT_ = segLayoutPress_ = segLayoutPressT_ = 0.0f;
        swHover_ = swHoverT_ = swPress_ = swPressT_ = 0.0f;
    }

    void StartAnimTimer() {
        if (!hwnd_ || !IsWindow(hwnd_)) return;
        if (!animRunning_) {
            lastAnimTick_ = GetTickCount64();
            SetTimer(hwnd_, kAnimTimerId, kAnimIntervalMs, nullptr);
            animRunning_ = true;
        }
    }

    void StopAnimTimer() {
        if (animRunning_ && hwnd_ && IsWindow(hwnd_)) {
            KillTimer(hwnd_, kAnimTimerId);
        }
        animRunning_ = false;
    }

    void TickAnim() {
        ULONGLONG now = GetTickCount64();
        float dt = lastAnimTick_ ? std::clamp(static_cast<float>(now - lastAnimTick_) / 1000.0f, 0.001f, 0.05f) : (1.0f / 60.0f);
        lastAnimTick_ = now;
        const bool reduced = PrefersReducedMotion();

        bool winFading = false;
        if (fadeMode_ == FADE_IN) {
            float u = (reduced || fadeDurationMs_ <= 0.0f)
                ? 1.0f
                : std::clamp(static_cast<float>(now - fadeStartTick_) / fadeDurationMs_, 0.0f, 1.0f);
            if (u >= 1.0f) {
                winAlpha_ = 1.0f;
                fadeMode_ = FADE_NONE;
                if (layeredStyle_ && hwnd_ && IsWindow(hwnd_)) {
                    SetLayeredWindowAttributes(hwnd_, 0, 255, LWA_ALPHA);
                }
                ClearLayeredStyle(true);
            } else {
                float eased = EaseOutCubic(u);
                winAlpha_ = fadeStartAlpha_ + (1.0f - fadeStartAlpha_) * eased;
                uint8_t a = static_cast<uint8_t>(std::lround(std::clamp(winAlpha_, 0.0f, 1.0f) * 255.0f));
                EnableLayeredAlpha(a, false);
                winFading = true;
            }
        } else if (fadeMode_ == FADE_OUT) {
            float u = (reduced || fadeDurationMs_ <= 0.0f)
                ? 1.0f
                : std::clamp(static_cast<float>(now - fadeStartTick_) / fadeDurationMs_, 0.0f, 1.0f);
            if (u >= 1.0f) {
                FinishHide();
                return;
            } else {
                float eased = EaseInOutSine(u);
                winAlpha_ = fadeStartAlpha_ * (1.0f - eased);
                uint8_t a = static_cast<uint8_t>(std::lround(std::clamp(winAlpha_, 0.0f, 1.0f) * 255.0f));
                EnableLayeredAlpha(a, false);
                winFading = true;
            }
        }

        bool uiChanged = false;
        bool uiMoving = false;
        auto adv = [&](float& cur, float target, float rate) {
            float prev = cur;
            float nxt = LiquidGlass::StepScalar(cur, target, rate, dt, reduced);
            cur = nxt;
            if (nxt != prev) uiChanged = true;
            if (nxt != target) uiMoving = true;
        };

        adv(themeMix_, themeMixT_, 22.0f);
        adv(tutMix_, tutMixT_, 20.0f);
        adv(slideTheme_, slideThemeT_, 24.0f);
        adv(slideLayout_, slideLayoutT_, 24.0f);
        adv(checkedBattery_, checkedBatteryT_, 24.0f);

        for (int i = 0; i < CTRL_COUNT; ++i) {
            bool dis = IsControlDisabled(i);
            adv(hover_[i], dis ? 0.0f : hoverT_[i], 20.0f);
            adv(press_[i], dis ? 0.0f : pressT_[i], 26.0f);
        }
        adv(segThemeHover_, segThemeHoverT_, 20.0f);
        adv(segThemePress_, segThemePressT_, 26.0f);
        adv(segLayoutHover_, segLayoutHoverT_, 20.0f);
        adv(segLayoutPress_, segLayoutPressT_, 26.0f);
        adv(swHover_, swHoverT_, 20.0f);
        adv(swPress_, swPressT_, 26.0f);

        if (uiChanged) {
            RedrawNow();
        }
        if (!uiMoving && !winFading) {
            StopAnimTimer();
        }
    }

    bool IsControlDisabled(int id) const {
        if (id == CTRL_PAUSE) return !state_.hasVideo;
        if (id == CTRL_REMOVE) return !state_.canRemove;
        return false;
    }

    int HitTest(float x, float y) const {
        if (tutorialOpen_) {
            return HitRect(layout_.tutStartRect, x, y) ? CTRL_TUT_START : CTRL_NONE;
        }
        static const int kMainOrder[] = {
            CTRL_THEME_LIGHT, CTRL_THEME_DARK, CTRL_HIDE,
            CTRL_BROWSE, CTRL_FILL, CTRL_FIT, CTRL_BATTERY,
            CTRL_GITHUB, CTRL_GUIDE, CTRL_PAUSE, CTRL_REMOVE
        };
        for (int id : kMainOrder) {
            if (HitRect(layout_.ctrlRect[id], x, y)) return id;
        }
        return CTRL_NONE;
    }

    bool IsDragArea(float x, float y) const {
        if (tutorialOpen_) {
            return !HitRect(layout_.tutStartRect, x, y);
        }
        return y <= layout_.headerBottom && HitTest(x, y) == CTRL_NONE;
    }

    void UpdatePointerState(float x, float y) {
        int hit = HitTest(x, y);
        if (hit != CTRL_NONE && IsControlDisabled(hit)) hit = CTRL_NONE;

        bool changed = (hit != hoverId_);
        hoverId_ = hit;

        for (int i = 0; i < CTRL_COUNT; ++i) {
            float target = (i == hit) ? 1.0f : 0.0f;
            if (hoverT_[i] != target) { hoverT_[i] = target; changed = true; }
            if (i == hit) {
                const auto& r = layout_.ctrlRect[i];
                float nx = x - (r.x + r.w * 0.5f);
                float ny = y - (r.y + r.h * 0.5f);
                if (std::fabs(nx - ptrX_[i]) > 0.25f || std::fabs(ny - ptrY_[i]) > 0.25f) {
                    ptrX_[i] = nx; ptrY_[i] = ny; changed = true;
                }
            }
        }

        bool overTheme = !tutorialOpen_ && HitRect(layout_.themeTrack, x, y);
        if (segThemeHoverT_ != (overTheme ? 1.0f : 0.0f)) { segThemeHoverT_ = overTheme ? 1.0f : 0.0f; changed = true; }
        if (overTheme) {
            auto r = LiquidGlass::LerpRect(layout_.themeLight, layout_.themeDark, slideTheme_);
            float nx = x - (r.x + r.w * 0.5f), ny = y - (r.y + r.h * 0.5f);
            if (std::fabs(nx - segThemePtrX_) > 0.25f || std::fabs(ny - segThemePtrY_) > 0.25f) {
                segThemePtrX_ = nx; segThemePtrY_ = ny; changed = true;
            }
        }

        bool overLay = !tutorialOpen_ && HitRect(layout_.layoutTrack, x, y);
        if (segLayoutHoverT_ != (overLay ? 1.0f : 0.0f)) { segLayoutHoverT_ = overLay ? 1.0f : 0.0f; changed = true; }
        if (overLay) {
            auto r = LiquidGlass::LerpRect(layout_.fillRect, layout_.fitRect, slideLayout_);
            float nx = x - (r.x + r.w * 0.5f), ny = y - (r.y + r.h * 0.5f);
            if (std::fabs(nx - segLayoutPtrX_) > 0.25f || std::fabs(ny - segLayoutPtrY_) > 0.25f) {
                segLayoutPtrX_ = nx; segLayoutPtrY_ = ny; changed = true;
            }
        }

        bool overSw = !tutorialOpen_ && HitRect(layout_.batteryRect, x, y);
        if (swHoverT_ != (overSw ? 1.0f : 0.0f)) { swHoverT_ = overSw ? 1.0f : 0.0f; changed = true; }
        if (overSw) {
            const auto& r = layout_.batteryRect;
            float nx = x - (r.x + r.w * 0.5f), ny = y - (r.y + r.h * 0.5f);
            if (std::fabs(nx - swPtrX_) > 0.25f || std::fabs(ny - swPtrY_) > 0.25f) {
                swPtrX_ = nx; swPtrY_ = ny; changed = true;
            }
        }

        if (changed) {
            StartAnimTimer();
            RedrawNow();
        }
    }

    void ClearHoverAndPress() {
        hoverId_ = CTRL_NONE;
        pressId_ = CTRL_NONE;
        for (int i = 0; i < CTRL_COUNT; ++i) { hoverT_[i] = 0.0f; pressT_[i] = 0.0f; }
        segThemeHoverT_ = segThemePressT_ = 0.0f;
        segLayoutHoverT_ = segLayoutPressT_ = 0.0f;
        swHoverT_ = swPressT_ = 0.0f;
        StartAnimTimer();
    }

    void SetTheme(bool dark) {
        if (darkTheme_ == dark) return;
        darkTheme_ = dark;
        themeMixT_ = dark ? 1.0f : 0.0f;
        slideThemeT_ = dark ? 1.0f : 0.0f;
        SaveTheme(dark);
        ApplyBackdrop();
        if (hwnd_) {
            SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        }
        StartAnimTimer();
        RedrawNow();
    }

    void OpenTutorial(bool isFirstRun) {
        tutorialOpen_ = true;
        tutorialFirstRun_ = isFirstRun;
        tutMixT_ = 1.0f;
        hoverId_ = CTRL_NONE;
        pressId_ = CTRL_NONE;
        focusVisible_ = false;
        focusId_ = CTRL_TUT_START;
        ResetInteractiveAnim();
        StartAnimTimer();
        RedrawNow();
    }

    void CloseTutorial(bool restoreGuideFocus) {
        if (!tutorialOpen_) return;
        bool wasFirstRun = tutorialFirstRun_;
        tutorialOpen_ = false;
        tutorialFirstRun_ = false;
        needsFirstRun_ = false;
        tutMixT_ = 0.0f;
        hoverId_ = CTRL_NONE;
        pressId_ = CTRL_NONE;
        if (wasFirstRun) SaveOnboarded();
        if (restoreGuideFocus && !wasFirstRun && focusVisible_) {
            focusId_ = CTRL_GUIDE;
        } else {
            focusVisible_ = false;
        }
        StartAnimTimer();
        RedrawNow();
    }

    void ActivateControl(int id) {
        switch (id) {
        case CTRL_THEME_LIGHT: SetTheme(false); break;
        case CTRL_THEME_DARK: SetTheme(true); break;
        case CTRL_HIDE: Hide(); break;
        case CTRL_BROWSE: if (cb_.onBrowse) cb_.onBrowse(); break;
        case CTRL_FILL:
            if (!state_.fill) {
                state_.fill = true;
                slideLayoutT_ = 0.0f;
                StartAnimTimer();
                RedrawNow();
            }
            if (cb_.onLayout) cb_.onLayout(true);
            break;
        case CTRL_FIT:
            if (state_.fill) {
                state_.fill = false;
                slideLayoutT_ = 1.0f;
                StartAnimTimer();
                RedrawNow();
            }
            if (cb_.onLayout) cb_.onLayout(false);
            break;
        case CTRL_BATTERY:
            state_.battery = !state_.battery;
            checkedBatteryT_ = state_.battery ? 1.0f : 0.0f;
            StartAnimTimer();
            RedrawNow();
            if (cb_.onBattery) cb_.onBattery(state_.battery);
            break;
        case CTRL_GITHUB: OpenAuthorUrl(); break;
        case CTRL_GUIDE: OpenTutorial(false); break;
        case CTRL_PAUSE: if (state_.hasVideo && cb_.onTogglePause) cb_.onTogglePause(); break;
        case CTRL_REMOVE: if (state_.canRemove && cb_.onRemove) cb_.onRemove(); break;
        case CTRL_TUT_START: CloseTutorial(true); break;
        default: break;
        }
    }

    void CycleFocus(bool reverse) {
        if (tutorialOpen_) {
            focusId_ = CTRL_TUT_START;
            focusVisible_ = true;
            RedrawNow();
            return;
        }
        static const int kTabOrder[] = {
            CTRL_THEME_LIGHT, CTRL_THEME_DARK, CTRL_HIDE,
            CTRL_BROWSE, CTRL_FILL, CTRL_FIT, CTRL_BATTERY,
            CTRL_GITHUB, CTRL_GUIDE, CTRL_PAUSE, CTRL_REMOVE
        };
        constexpr int kCount = static_cast<int>(sizeof(kTabOrder) / sizeof(kTabOrder[0]));
        int idx = -1;
        for (int i = 0; i < kCount; ++i) {
            if (kTabOrder[i] == focusId_) { idx = i; break; }
        }
        for (int step = 0; step < kCount; ++step) {
            if (idx < 0) idx = reverse ? (kCount - 1) : 0;
            else idx = (idx + (reverse ? kCount - 1 : 1)) % kCount;
            int cand = kTabOrder[idx];
            if (!IsControlDisabled(cand)) {
                focusId_ = cand;
                focusVisible_ = true;
                RedrawNow();
                return;
            }
        }
    }

    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        FeatherPanel* self = reinterpret_cast<FeatherPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            auto cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            self = static_cast<FeatherPanel*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            if (self) self->hwnd_ = hwnd;
        }
        if (self) return self->WndProc(hwnd, msg, wp, lp);
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    LRESULT WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            if (dc && dibDc_) {
                BitBlt(dc, 0, 0, surfW_, surfH_, dibDc_, 0, 0, SRCCOPY);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_SIZE: {
            if (wp == SIZE_MINIMIZED) {
                FinishHide();
                return 0;
            }
            if (!IsWindowVisible(hwnd)) return 0;
            int w = LOWORD(lp), h = HIWORD(lp);
            if (w > 0 && h > 0 && EnsureSurface(w, h)) {
                ComputeLayout();
                RedrawNow();
            }
            return 0;
        }

        case WM_GETMINMAXINFO: {
            auto mmi = reinterpret_cast<MINMAXINFO*>(lp);
            mmi->ptMinTrackSize.x = ScalePx(kMinLogicalW, dpi_);
            mmi->ptMinTrackSize.y = ScalePx(kMinLogicalH, dpi_);
            return 0;
        }

        case WM_DPICHANGED: {
            UINT newDpi = HIWORD(wp);
            if (newDpi < 48) newDpi = LOWORD(wp);
            if (newDpi < 48) newDpi = 96;
            dpi_ = newDpi;
            dpr_ = static_cast<float>(dpi_) / 96.0f;
            auto rc = reinterpret_cast<const RECT*>(lp);
            int w = ScalePx(kLogicalW, dpi_);
            int h = ScalePx(kLogicalH, dpi_);
            if (rc) {
                SetWindowPos(hwnd, nullptr, rc->left, rc->top, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
            }
            if (EnsureSurface(w, h)) {
                ComputeLayout();
                RedrawNow();
            }
            return 0;
        }

        case WM_DWMCOMPOSITIONCHANGED:
            ApplyBackdrop();
            RedrawNow();
            return 0;

        case WM_NCLBUTTONDBLCLK:
            return 0;

        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW((hoverId_ != CTRL_NONE) ? 32649 : 32512)));
                return TRUE;
            }
            break;

        case WM_MOUSEMOVE: {
            if (fadeMode_ == FADE_OUT) return 0;
            if (!trackingMouse_) {
                TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
                TrackMouseEvent(&tme);
                trackingMouse_ = true;
            }
            float x = static_cast<float>(static_cast<short>(LOWORD(lp))) / dpr_;
            float y = static_cast<float>(static_cast<short>(HIWORD(lp))) / dpr_;
            UpdatePointerState(x, y);
            return 0;
        }

        case WM_MOUSELEAVE:
            trackingMouse_ = false;
            if (fadeMode_ != FADE_OUT) ClearHoverAndPress();
            return 0;

        case WM_LBUTTONDOWN: {
            if (fadeMode_ == FADE_OUT) return 0;
            focusVisible_ = false;
            float x = static_cast<float>(static_cast<short>(LOWORD(lp))) / dpr_;
            float y = static_cast<float>(static_cast<short>(HIWORD(lp))) / dpr_;
            UpdatePointerState(x, y);
            int hit = HitTest(x, y);
            if (hit != CTRL_NONE && !IsControlDisabled(hit)) {
                pressId_ = hit;
                pressT_[hit] = 1.0f;
                if (hit == CTRL_THEME_LIGHT || hit == CTRL_THEME_DARK) segThemePressT_ = 1.0f;
                if (hit == CTRL_FILL || hit == CTRL_FIT) segLayoutPressT_ = 1.0f;
                if (hit == CTRL_BATTERY) swPressT_ = 1.0f;
                SetCapture(hwnd);
                StartAnimTimer();
                RedrawNow();
            } else if (IsDragArea(x, y)) {
                ReleaseCapture();
                SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            if (fadeMode_ == FADE_OUT) return 0;
            float x = static_cast<float>(static_cast<short>(LOWORD(lp))) / dpr_;
            float y = static_cast<float>(static_cast<short>(HIWORD(lp))) / dpr_;
            int pressed = pressId_;
            pressId_ = CTRL_NONE;
            for (int i = 0; i < CTRL_COUNT; ++i) pressT_[i] = 0.0f;
            segThemePressT_ = segLayoutPressT_ = swPressT_ = 0.0f;
            if (GetCapture() == hwnd) ReleaseCapture();

            int hit = HitTest(x, y);
            if (pressed != CTRL_NONE && pressed == hit && !IsControlDisabled(pressed)) {
                if (pressed != CTRL_HIDE) StartAnimTimer();
                ActivateControl(pressed);
            } else {
                StartAnimTimer();
                RedrawNow();
            }
            return 0;
        }

        case WM_CAPTURECHANGED:
            if (pressId_ != CTRL_NONE) {
                pressId_ = CTRL_NONE;
                for (int i = 0; i < CTRL_COUNT; ++i) pressT_[i] = 0.0f;
                segThemePressT_ = segLayoutPressT_ = swPressT_ = 0.0f;
                if (fadeMode_ != FADE_OUT) StartAnimTimer();
            }
            return 0;

        case WM_KEYDOWN:
            if (fadeMode_ == FADE_OUT) return 0;
            if (wp == VK_ESCAPE) {
                if (tutorialOpen_) CloseTutorial(true);
                else if (dropOverlay_) SetDropOverlay(false);
                return 0;
            }
            if (wp == VK_TAB) {
                CycleFocus((GetKeyState(VK_SHIFT) & 0x8000) != 0);
                return 0;
            }
            if ((wp == VK_SPACE || wp == VK_RETURN) && focusVisible_ && focusId_ != CTRL_NONE && !IsControlDisabled(focusId_)) {
                pressT_[focusId_] = 1.0f;
                if (focusId_ == CTRL_THEME_LIGHT || focusId_ == CTRL_THEME_DARK) segThemePressT_ = 1.0f;
                if (focusId_ == CTRL_FILL || focusId_ == CTRL_FIT) segLayoutPressT_ = 1.0f;
                if (focusId_ == CTRL_BATTERY) swPressT_ = 1.0f;
                StartAnimTimer();
                RedrawNow();
                return 0;
            }
            break;

        case WM_KEYUP:
            if (fadeMode_ == FADE_OUT) return 0;
            if ((wp == VK_SPACE || wp == VK_RETURN) && focusVisible_ && focusId_ != CTRL_NONE && !IsControlDisabled(focusId_)) {
                int act = focusId_;
                for (int i = 0; i < CTRL_COUNT; ++i) pressT_[i] = 0.0f;
                segThemePressT_ = segLayoutPressT_ = swPressT_ = 0.0f;
                if (act != CTRL_HIDE) StartAnimTimer();
                ActivateControl(act);
                return 0;
            }
            break;

        case WM_DROPFILES:
            HandleDroppedFiles(reinterpret_cast<HDROP>(wp), true);
            return 0;

        case WM_TIMER:
            if (wp == kAnimTimerId) {
                TickAnim();
                return 0;
            }
            break;

        case WM_CLOSE:
            Hide();
            return 0;

        case WM_NCDESTROY:
            fadeMode_ = FADE_NONE;
            winAlpha_ = 0.0f;
            layeredStyle_ = false;
            StopAnimTimer();
            hwnd_ = nullptr;
            break;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
};
