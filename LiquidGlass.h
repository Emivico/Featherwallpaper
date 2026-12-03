#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace LiquidGlass {
struct RectF {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

struct TileMetrics {
    int originPxX = 0;
    int originPxY = 0;
    int widthPx = 0;
    int heightPx = 0;
    float drawX = 0.0f;
    float drawY = 0.0f;
    float drawW = 0.0f;
    float drawH = 0.0f;
};

struct Params {
    float vpW = 504.0f;
    float vpH = 372.0f;
    float dpr = 1.0f;
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    float radius = -1.0f;
    float pad = 0.0f;

    float theme = 0.0f;
    float hover = 0.0f;
    float press = 0.0f;
    float disabled = 0.0f;
    float opacity = 1.0f;
    float pointerX = 0.0f;
    float pointerY = 0.0f;
    bool  isTrack = false;

    float bevel = 7.0f;
    float slope = 0.88f;
    float refract = 1.0f;
    float lensPull = 1.9f;
    float chroma = 0.35f;
    float tint[3] = {1.0f, 1.0f, 1.0f};
    float alpha[2] = {0.84f, 0.96f};
    float refrMix[2] = {0.06f, 0.26f};
    float specBoost = 1.0f;
    float rimBoost = 0.50f;
    float shadowAlpha = 0.12f;
    float shadowSpread = 7.0f;
    float shadowOffY = 2.0f;
};

namespace detail {
inline float Clamp(float v, float lo, float hi) noexcept {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline float Clamp01(float v) noexcept {
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

inline float Lerp(float a, float b, float t) noexcept {
    return a + (b - a) * t;
}

inline float MaxF(float a, float b) noexcept {
    return a > b ? a : b;
}

inline float MinF(float a, float b) noexcept {
    return a < b ? a : b;
}

inline float SmoothStep(float e0, float e1, float x) noexcept {
    const float t = Clamp01((x - e0) / (e1 - e0));
    return t * t * (3.0f - 2.0f * t);
}

inline float SmoothStepInv(float e0, float invSpan, float x) noexcept {
    const float t = Clamp01((x - e0) * invSpan);
    return t * t * (3.0f - 2.0f * t);
}

inline float Pow4(float x) noexcept {
    const float x2 = x * x;
    return x2 * x2;
}

inline float Pow38(float x) noexcept {
    const float x2 = x * x;
    const float x4 = x2 * x2;
    const float x8 = x4 * x4;
    const float x16 = x8 * x8;
    const float x32 = x16 * x16;
    return x32 * x4 * x2;
}

inline float Pow52(float x) noexcept {
    const float x2 = x * x;
    const float x4 = x2 * x2;
    const float x8 = x4 * x4;
    const float x16 = x8 * x8;
    const float x32 = x16 * x16;
    return x32 * x16 * x4;
}

inline float Pow84(float x) noexcept {
    const float x2 = x * x;
    const float x4 = x2 * x2;
    const float x8 = x4 * x4;
    const float x16 = x8 * x8;
    const float x32 = x16 * x16;
    const float x64 = x32 * x32;
    return x64 * x16 * x4;
}

inline float SdRoundBox(float px, float py, float hx, float hy, float r) noexcept {
    const float qx = std::fabs(px) - hx + r;
    const float qy = std::fabs(py) - hy + r;
    if (qx > 0.0f && qy > 0.0f) {
        return std::sqrt(qx * qx + qy * qy) - r;
    }
    return (qx > qy ? qx : qy) - r;
}

inline void FastSinCos(float x, float& outSin, float& outCos) noexcept {
    constexpr float kTwoPi = 6.2831853071795865f;
    constexpr float kInvTwoPi = 0.15915494309189535f;
    constexpr float kPi = 3.1415926535897932f;
    constexpr float kHalfPi = 1.5707963267948966f;
    const float turns = x * kInvTwoPi;
    const int n = static_cast<int>(turns + (turns >= 0.0f ? 0.5f : -0.5f));
    float y = x - static_cast<float>(n) * kTwoPi;
    float cosSign = 1.0f;
    if (y > kHalfPi) { y = kPi - y; cosSign = -1.0f; }
    else if (y < -kHalfPi) { y = -kPi - y; cosSign = -1.0f; }
    const float y2 = y * y;
    outSin = y * (1.0f + y2 * (-0.16666667f + y2 * (0.008333331f - y2 * 0.000198409f)));
    outCos = cosSign * (1.0f + y2 * (-0.5f + y2 * (0.041666667f - y2 * 0.001388889f)));
}

inline float StudioField(float u, float v, float dark) noexcept {
    const float diag = u * 0.62f + v * 0.88f;
    const float dSoft = diag - 0.25f;
    const float dHor = diag - 0.78f;
    const float softbox = std::exp(-11.0f * dSoft * dSoft);
    const float horizon = std::exp(-9.0f * dHor * dHor);
    float s, c;
    FastSinCos(u * 9.5f + v * 6.2f, s, c);
    const float caustic = s * 0.5f + 0.5f;
    const float cDiag = Clamp01(diag);

    const float lLum = Lerp(0.995f, 0.875f, cDiag)
                     + 0.10f * softbox
                     - 0.045f * horizon
                     + Lerp(-0.014f, 0.018f, caustic);

    const float dLum = Lerp(0.185f, 0.065f, cDiag)
                     + 0.42f * softbox
                     + 0.15f * horizon
                     + Lerp(-0.015f, 0.020f, caustic);

    return Clamp(Lerp(lLum, dLum, dark), 0.0f, 1.25f);
}

inline void StudioFieldCA(float u, float v, float caU, float caV, float dark,
                          float& outR, float& outG, float& outB) noexcept {
    const float diag = u * 0.62f + v * 0.88f;
    const float dSoft = diag - 0.25f;
    const float dHor = diag - 0.78f;
    const float softbox = std::exp(-11.0f * dSoft * dSoft);
    const float horizon = std::exp(-9.0f * dHor * dHor);
    float s, c;
    FastSinCos(u * 9.5f + v * 6.2f, s, c);
    const float caustic = s * 0.5f + 0.5f;
    const float cDiag = Clamp01(diag);

    const float lLum = Lerp(0.995f, 0.875f, cDiag)
                     + 0.10f * softbox
                     - 0.045f * horizon
                     + Lerp(-0.014f, 0.018f, caustic);

    const float dLum = Lerp(0.185f, 0.065f, cDiag)
                     + 0.42f * softbox
                     + 0.15f * horizon
                     + Lerp(-0.015f, 0.020f, caustic);

    const float rawG = Lerp(lLum, dLum, dark);
    outG = Clamp(rawG, 0.0f, 1.25f);

    const float dDiag = caU * 0.62f + caV * 0.88f;
    const float dBase = (diag > 0.0f && diag < 1.0f) ? -0.12f : 0.0f;
    const float dSoftD = -22.0f * dSoft * softbox;
    const float dHorD = -18.0f * dHor * horizon;
    const float dLumDDiag = dBase
                          + Lerp(0.10f, 0.42f, dark) * dSoftD
                          + Lerp(-0.045f, 0.15f, dark) * dHorD;
    const float dCaustic = Lerp(0.016f, 0.0175f, dark) * c * (caU * 9.5f + caV * 6.2f);
    const float delta = dLumDDiag * dDiag + dCaustic;

    outR = Clamp(rawG + delta, 0.0f, 1.25f);
    outB = Clamp(rawG - delta, 0.0f, 1.25f);
}

inline uint8_t QuantizeU8(float v) noexcept {
    const int q = static_cast<int>(Clamp01(v) * 255.0f + 0.5f);
    return static_cast<uint8_t>(q < 0 ? 0 : (q > 255 ? 255 : q));
}

inline void StorePixel(uint8_t* dst, float r, float g, float b, float a, bool blendOver) noexcept {
    if (!blendOver) {
        const uint8_t a8 = QuantizeU8(a);
        uint8_t r8 = QuantizeU8(r);
        uint8_t g8 = QuantizeU8(g);
        uint8_t b8 = QuantizeU8(b);
        if (r8 > a8) r8 = a8;
        if (g8 > a8) g8 = a8;
        if (b8 > a8) b8 = a8;
        dst[0] = b8;
        dst[1] = g8;
        dst[2] = r8;
        dst[3] = a8;
        return;
    }

    const float srcA = Clamp01(a);
    if (srcA <= 0.0f) return;
    if (srcA >= 0.9995f) {
        const uint8_t a8 = 255;
        dst[0] = QuantizeU8(b);
        dst[1] = QuantizeU8(g);
        dst[2] = QuantizeU8(r);
        dst[3] = a8;
        return;
    }

    const float invA = 1.0f - srcA;
    constexpr float kInv255 = 1.0f / 255.0f;
    const float outB = Clamp01(b) + static_cast<float>(dst[0]) * kInv255 * invA;
    const float outG = Clamp01(g) + static_cast<float>(dst[1]) * kInv255 * invA;
    const float outR = Clamp01(r) + static_cast<float>(dst[2]) * kInv255 * invA;
    const float outA = srcA + static_cast<float>(dst[3]) * kInv255 * invA;

    const uint8_t a8 = QuantizeU8(outA);
    uint8_t r8 = QuantizeU8(outR);
    uint8_t g8 = QuantizeU8(outG);
    uint8_t b8 = QuantizeU8(outB);
    if (r8 > a8) r8 = a8;
    if (g8 > a8) g8 = a8;
    if (b8 > a8) b8 = a8;
    dst[0] = b8;
    dst[1] = g8;
    dst[2] = r8;
    dst[3] = a8;
}

inline void SetTintGray(Params& p, float lum) noexcept {
    p.tint[0] = lum;
    p.tint[1] = lum;
    p.tint[2] = lum;
}

}

inline RectF LerpRect(RectF a, RectF b, float t) noexcept {
    return RectF{
        detail::Lerp(a.x, b.x, t),
        detail::Lerp(a.y, b.y, t),
        detail::Lerp(a.w, b.w, t),
        detail::Lerp(a.h, b.h, t)
    };
}

inline float StepScalar(float cur, float target, float rate, float dt, bool reducedMotion = false) noexcept {
    if (reducedMotion) return target;
    const float next = cur + (target - cur) * (1.0f - std::exp(-dt * rate));
    return std::fabs(target - next) < 0.002f ? target : next;
}

inline float ComputePadDip(const Params& p) noexcept {
    const float autoPad = p.shadowAlpha > 0.001f
        ? std::ceil(p.shadowSpread * 2.6f + p.shadowOffY + 6.0f)
        : 2.0f;
    return detail::MaxF(p.pad, autoPad);
}

inline TileMetrics ComputeTileMetrics(const Params& p) noexcept {
    TileMetrics m{};
    if (p.w <= 0.0f || p.h <= 0.0f) return m;
    const float dpr = detail::MaxF(p.dpr, 0.5f);
    const float pad = ComputePadDip(p);
    const int x0 = static_cast<int>(std::floor((p.x - pad) * dpr));
    const int y0 = static_cast<int>(std::floor((p.y - pad) * dpr));
    const int x1 = static_cast<int>(std::ceil((p.x + p.w + pad) * dpr));
    const int y1 = static_cast<int>(std::ceil((p.y + p.h + pad) * dpr));
    m.originPxX = x0;
    m.originPxY = y0;
    m.widthPx = x1 > x0 ? (x1 - x0) : 1;
    m.heightPx = y1 > y0 ? (y1 - y0) : 1;
    const float invDpr = 1.0f / dpr;
    m.drawX = static_cast<float>(x0) * invDpr;
    m.drawY = static_cast<float>(y0) * invDpr;
    m.drawW = static_cast<float>(m.widthPx) * invDpr;
    m.drawH = static_cast<float>(m.heightPx) * invDpr;
    return m;
}

inline TileMetrics ComputeUnionMetrics(const TileMetrics& a, const TileMetrics& b, float dpr) noexcept {
    if (a.widthPx <= 0 || a.heightPx <= 0) return b;
    if (b.widthPx <= 0 || b.heightPx <= 0) return a;
    const float safeDpr = detail::MaxF(dpr, 0.5f);
    const int x0 = a.originPxX < b.originPxX ? a.originPxX : b.originPxX;
    const int y0 = a.originPxY < b.originPxY ? a.originPxY : b.originPxY;
    const int ax1 = a.originPxX + a.widthPx;
    const int ay1 = a.originPxY + a.heightPx;
    const int bx1 = b.originPxX + b.widthPx;
    const int by1 = b.originPxY + b.heightPx;
    const int x1 = ax1 > bx1 ? ax1 : bx1;
    const int y1 = ay1 > by1 ? ay1 : by1;
    TileMetrics u{};
    u.originPxX = x0;
    u.originPxY = y0;
    u.widthPx = x1 - x0;
    u.heightPx = y1 - y0;
    const float invDpr = 1.0f / safeDpr;
    u.drawX = static_cast<float>(x0) * invDpr;
    u.drawY = static_cast<float>(y0) * invDpr;
    u.drawW = static_cast<float>(u.widthPx) * invDpr;
    u.drawH = static_cast<float>(u.heightPx) * invDpr;
    return u;
}

inline void RenderControl(uint8_t* bgra, int strideBytes,
                          int tileW, int tileH, int originPxX, int originPxY,
                          const Params& p, bool blendOver = false) noexcept {
    using namespace detail;
    if (!bgra || tileW <= 0 || tileH <= 0 || strideBytes < tileW * 4) return;

    if (p.w <= 0.0f || p.h <= 0.0f || p.opacity <= 0.001f) {
        if (!blendOver) {
            const size_t rowBytes = static_cast<size_t>(tileW) * 4u;
            for (int iy = 0; iy < tileH; ++iy) {
                std::memset(bgra + static_cast<size_t>(iy) * static_cast<size_t>(strideBytes), 0, rowBytes);
            }
        }
        return;
    }

    const float dpr = MaxF(p.dpr, 0.5f);
    const float vpPxW = MaxF(std::round(p.vpW * dpr), 1.0f);
    const float vpPxH = MaxF(std::round(p.vpH * dpr), 1.0f);
    const float invVpW = 1.0f / vpPxW;
    const float invVpH = 1.0f / vpPxH;

    const float sizeW = p.w * dpr;
    const float sizeH = p.h * dpr;
    const float cx = (p.x + p.w * 0.5f) * dpr;
    const float cy = (p.y + p.h * 0.5f) * dpr;

    const float theme = Clamp01(p.theme);
    const float hover = Clamp01(p.hover);
    const float press = Clamp01(p.press);
    const float disabled = Clamp01(p.disabled);
    const float opacity = Clamp01(p.opacity);

    const float pressSquash = 0.65f * dpr * press;
    const float hEffX = MaxF(sizeW * 0.5f - pressSquash, 1.0f);
    const float hEffY = MaxF(sizeH * 0.5f - pressSquash, 1.0f);
    const float invHEffX = 1.0f / MaxF(hEffX, 1.0f);
    const float invHEffY = 1.0f / MaxF(hEffY, 1.0f);

    const float rawRadius = (p.radius >= 0.0f ? p.radius : MinF(p.w, p.h) * 0.5f) * dpr;
    const float r = MinF(rawRadius, MinF(hEffX, hEffY));

    const bool hasShadow = p.shadowAlpha > 0.001f;
    const float shOffY = (p.shadowOffY * dpr + 0.45f * dpr * hover) * Lerp(1.0f, 0.40f, press);
    const float shSpread = MaxF(p.shadowSpread * dpr * Lerp(1.0f, 0.65f, press), 1.0f);
    const float invShSpreadSq = 1.0f / (shSpread * shSpread);
    const float invShContact = 1.0f / MaxF(shSpread * 0.24f, 1.0f);
    const float shMul = p.shadowAlpha * (1.0f - 0.55f * disabled);
    const float shRGB = Lerp(0.03f, 0.0f, theme);
    const float shMaxSig = shMul * opacity * 450.0f;
    const float shCutoff = (hasShadow && shMaxSig > 1.0f)
        ? shSpread * (std::sqrt(std::log(shMaxSig)) + 0.10f)
        : 0.0f;
    const float shContactCutoff = MaxF(shSpread * 0.24f, 1.0f) * 7.0f;

    const float activeMinY = MinF(-hEffY - 0.70f, hasShadow ? (-hEffY + shOffY - shCutoff - 0.5f) : (-hEffY - 0.70f));
    const float activeMaxY = MaxF( hEffY + 0.70f, hasShadow ? ( hEffY + shOffY + shCutoff + 0.5f) : ( hEffY + 0.70f));
    const float activeHalfX = MaxF(hEffX + 0.70f, hasShadow ? (hEffX + shCutoff + 0.5f) : (hEffX + 0.70f));

    const float eps = 0.70f * dpr;

    const float invTopShade = 1.0f / MaxF(3.2f * dpr, 1.0f);
    const float trackBotCenter = 0.85f * dpr;
    const float invTrackBotW = 1.0f / MaxF(0.75f * dpr, 0.45f);
    const float trackHairCenter = 0.70f * dpr;
    const float invTrackHairW = 1.0f / MaxF(0.65f * dpr, 0.45f);
    const float trackTopShadeMul = Lerp(0.11f, 0.22f, theme);
    const float trackBotLipMul = Lerp(0.38f, 0.13f, theme);
    const float trackHairLipMul = Lerp(0.07f, 0.06f, theme);

    const float bevel = Clamp(p.bevel * dpr, 2.0f, MinF(hEffX, hEffY));
    const float invBevel = 1.0f / bevel;
    const float invRimSpan = 1.0f / (bevel * 0.92f);
    const float causticMid = bevel * 0.34f;
    const float invCausticRise = 1.0f / causticMid;
    const float invCausticFall = 1.0f / (bevel * 1.08f - causticMid);
    const float depthMid = bevel * 0.24f;
    const float invDepthRise = 1.0f / depthMid;
    const float invDepthFall = 1.0f / (bevel * 0.88f - depthMid);

    const float slopeScale = p.slope * Lerp(1.0f, 0.72f, press);
    const float refrScale = bevel * p.refract * Lerp(1.0f, 0.78f, press);
    const float lensPullPx = p.lensPull * dpr;
    const float chromaScale = (p.chroma * dpr) * (1.0f + 0.25f * hover) * (1.0f - 0.6f * disabled);
    const float causticActive = 1.0f - 0.6f * disabled;
    const float causticThemeMul = Lerp(0.10f, 0.13f, theme);

    const float tintR = p.tint[0];
    const float tintG = p.tint[1];
    const float tintB = p.tint[2];
    const float tintLum = tintR * 0.299f + tintG * 0.587f + tintB * 0.114f;
    const float brightGlass = SmoothStep(0.62f, 0.95f, tintLum);
    const float liftScale = Lerp(1.0f, 0.36f, SmoothStep(0.55f, 0.95f, tintLum));
    const float lift = hover * Lerp(0.05f, 0.08f, theme) * liftScale - press * 0.038f;
    const float innerDepthMul = brightGlass * Lerp(0.022f + 0.036f * hover, 0.042f, theme);
    const float outerMeniscusMul = 0.072f * brightGlass * (1.0f - theme)
                                 * (0.34f + 0.98f * hover) * (1.0f - 0.65f * disabled);
    const float invOuterMeniscusW = 1.0f / MaxF(0.92f * dpr, 0.55f);

    const float rimCenter = 0.85f * dpr;
    const float invRimW = 1.0f / MaxF(0.70f * dpr, 0.45f);

    const float ptrPxX = p.pointerX * dpr;
    const float ptrPxY = p.pointerY * dpr;
    const bool hasHover = hover > 0.0005f;
    const float curZ = MaxF(sizeH, 24.0f * dpr) * 0.85f;
    const float curZSq = curZ * curZ;
    const float invCurDomeDenom = 1.0f / MaxF(sizeW * sizeH * 0.42f, 110.0f);

    const float activeScale = 1.0f - 0.62f * disabled;
    const float hoverBoost = 1.0f + 0.22f * hover;
    const float specScale = p.specBoost * activeScale;
    const float rimBoostHover = p.rimBoost * hoverBoost;
    const float fresHoverMul = 0.30f * hoverBoost;
    const float disabledAlphaMul = Lerp(1.0f, 0.48f, disabled);

    constexpr float kL1Len = 1.313011805f;
    constexpr float kL1x = -0.34f / kL1Len;
    constexpr float kL1y = -0.78f / kL1Len;
    constexpr float kL1z =  1.00f / kL1Len;
    const float h1Len = std::sqrt(kL1x * kL1x + kL1y * kL1y + (kL1z + 1.0f) * (kL1z + 1.0f));
    const float H1x = kL1x / h1Len;
    const float H1y = kL1y / h1Len;
    const float H1z = (kL1z + 1.0f) / h1Len;

    constexpr float kL2Len = 1.204823638f;
    constexpr float kL2x = 0.44f / kL2Len;
    constexpr float kL2y = 0.72f / kL2Len;
    constexpr float kL2z = 0.86f / kL2Len;
    const float h2Len = std::sqrt(kL2x * kL2x + kL2y * kL2y + (kL2z + 1.0f) * (kL2z + 1.0f));
    const float H2x = kL2x / h2Len;
    const float H2y = kL2y / h2Len;
    const float H2z = (kL2z + 1.0f) / h2Len;

    constexpr float kCausticLen = 0.997246208f;
    constexpr float kCausticDx = 0.36f / kCausticLen;
    constexpr float kCausticDy = 0.93f / kCausticLen;

    constexpr float kRimLen = 1.003194896f;
    constexpr float kRimDx = 0.40f / kRimLen;
    constexpr float kRimDy = 0.92f / kRimLen;

    const float interiorThreshold = MaxF(bevel * 1.10f, 4.5f * dpr);
    const float flatBaseSpec = (Pow84(MaxF(H1z, 1e-4f)) * 0.64f
                              + Pow38(MaxF(H2z, 1e-4f)) * 0.28f * 0.44f
                              + 0.04f * fresHoverMul) * specScale;
    const float flatAlpha = p.alpha[0] * disabledAlphaMul;

    constexpr float kEta = 0.6667f;
    constexpr float kEtaSq = kEta * kEta;
    constexpr float kInvMaskSpan = 1.0f / 1.30f;

    const size_t rowBytes = static_cast<size_t>(tileW) * 4u;
    for (int iy = 0; iy < tileH; ++iy) {
        uint8_t* row = bgra + static_cast<size_t>(iy) * static_cast<size_t>(strideBytes);
        const float winPy = static_cast<float>(originPxY + iy) + 0.5f;
        const float py = winPy - cy;
        if (py < activeMinY || py > activeMaxY) {
            if (!blendOver) std::memset(row, 0, rowBytes);
            continue;
        }
        const float winV = winPy * invVpH;
        const float vertSheenRow = Clamp(-py * invHEffY, -1.0f, 1.0f) * 0.026f;
        const float gradYRow = Clamp(py * invHEffY, -1.0f, 1.0f);
        const float dPyRow = ptrPxY - py;
        const float dPySqRow = dPyRow * dPyRow;

        for (int ix = 0; ix < tileW; ++ix) {
            uint8_t* dst = row + static_cast<size_t>(ix) * 4u;
            const float winPx = static_cast<float>(originPxX + ix) + 0.5f;
            const float px = winPx - cx;
            if (std::fabs(px) > activeHalfX) {
                if (!blendOver) { dst[0] = 0; dst[1] = 0; dst[2] = 0; dst[3] = 0; }
                continue;
            }
            const float d = SdRoundBox(px, py, hEffX, hEffY, r);

            if (d >= 0.65f) {
                if (hasShadow) {
                    const float dS = MaxF(SdRoundBox(px, py - shOffY, hEffX, hEffY, r), 0.0f);
                    if (dS <= shCutoff) {
                        const float amb = std::exp(-(dS * dS) * invShSpreadSq) * 0.64f;
                        const float cnt = dS <= shContactCutoff ? (std::exp(-dS * invShContact) * 0.36f) : 0.0f;
                        const float sh = (amb + cnt) * shMul * opacity;
                        const float shC = shRGB * sh;
                        StorePixel(dst, shC, shC, shC, sh, blendOver);
                        continue;
                    }
                }
                if (!blendOver) {
                    dst[0] = 0; dst[1] = 0; dst[2] = 0; dst[3] = 0;
                }
                continue;
            }

            if (!p.isTrack && -d > interiorThreshold) {
                const float winU = winPx * invVpW;
                const float refrPxX = (-px * invHEffX) * lensPullPx;
                const float refrPxY = (-py * invHEffY) * lensPullPx;
                const float env = StudioField(winU + refrPxX * invVpW, winV + refrPxY * invVpH, theme);
                const float rw = p.refrMix[0];
                const float bodyR = Clamp(Lerp(tintR, env, rw) + vertSheenRow + lift, 0.0f, 1.02f);
                const float bodyG = Clamp(Lerp(tintG, env, rw) + vertSheenRow + lift, 0.0f, 1.02f);
                const float bodyB = Clamp(Lerp(tintB, env, rw) + vertSheenRow + lift, 0.0f, 1.02f);

                float specVal = flatBaseSpec;
                if (hasHover) {
                    const float dPx = ptrPxX - px;
                    const float dSq = dPx * dPx + dPySqRow;
                    const float lCurZ = curZ / std::sqrt(dSq + curZSq);
                    const float hCurZ = std::sqrt(0.5f * (1.0f + lCurZ));
                    const float curBevel = Pow52(MaxF(hCurZ, 1e-4f)) * hover * 0.28f;
                    const float curDome = std::exp(-dSq * invCurDomeDenom) * hover * 0.14f;
                    specVal += (curBevel * 0.52f + curDome) * specScale;
                }

                const float outA = Clamp01(flatAlpha + specVal * 0.85f);
                const float preR = MinF(bodyR * flatAlpha + specVal, outA) * opacity;
                const float preG = MinF(bodyG * flatAlpha + specVal, outA) * opacity;
                const float preB = MinF(bodyB * flatAlpha + specVal, outA) * opacity;
                StorePixel(dst, preR, preG, preB, outA * opacity, blendOver);
                continue;
            }

            const float mask = 1.0f - SmoothStepInv(-0.65f, kInvMaskSpan, d);

            float shR = 0.0f, shA = 0.0f;
            if (hasShadow && mask < 0.999f) {
                const float dS = MaxF(SdRoundBox(px, py - shOffY, hEffX, hEffY, r), 0.0f);
                if (dS <= shCutoff) {
                    const float amb = std::exp(-(dS * dS) * invShSpreadSq) * 0.64f;
                    const float cnt = dS <= shContactCutoff ? (std::exp(-dS * invShContact) * 0.36f) : 0.0f;
                    shA = (amb + cnt) * shMul;
                    shR = shRGB * shA;
                }
            }

            float gR = 0.0f, gG = 0.0f, gB = 0.0f, gA = 0.0f;
            if (mask > 0.001f) {
                const float inside = MaxF(-d, 0.0f);
                const float qx = std::fabs(px) - hEffX + r;
                const float qy = std::fabs(py) - hEffY + r;
                float n2x, n2y;
                if (qx > eps && qy > eps) {
                    const float invQ = 1.0f / std::sqrt(qx * qx + qy * qy);
                    n2x = (px >= 0.0f ? qx : -qx) * invQ;
                    n2y = (py >= 0.0f ? qy : -qy) * invQ;
                } else if (qx < -eps && qy > qx + 2.0f * eps && std::fabs(py) > eps) {
                    n2x = 0.0f;
                    n2y = py >= 0.0f ? 1.0f : -1.0f;
                } else if (qy < -eps && qx > qy + 2.0f * eps && std::fabs(px) > eps) {
                    n2x = px >= 0.0f ? 1.0f : -1.0f;
                    n2y = 0.0f;
                } else {
                    const float gx = SdRoundBox(px + eps, py, hEffX, hEffY, r)
                                   - SdRoundBox(px - eps, py, hEffX, hEffY, r);
                    const float gy = SdRoundBox(px, py + eps, hEffX, hEffY, r)
                                   - SdRoundBox(px, py - eps, hEffX, hEffY, r);
                    const float invGLen = 1.0f / MaxF(std::sqrt(gx * gx + gy * gy), 1e-5f);
                    n2x = gx * invGLen;
                    n2y = gy * invGLen;
                }

                if (p.isTrack) {
                    const float topShade = std::exp(-inside * invTopShade) * Clamp01(-n2y);
                    const float dBot = (inside - trackBotCenter) * invTrackBotW;
                    const float botLight = std::exp(-(dBot * dBot)) * Clamp01(n2y * 0.85f + 0.15f);
                    const float dHair = (inside - trackHairCenter) * invTrackHairW;
                    const float edgeHair = std::exp(-(dHair * dHair));

                    const float bodyScale = (1.0f + 0.04f * gradYRow) * (1.0f - topShade * trackTopShadeMul);
                    const float a = p.alpha[0];
                    const float lip = botLight * trackBotLipMul + edgeHair * trackHairLipMul;
                    const float outA = Clamp01(a + lip * 0.75f);
                    gR = MinF(tintR * bodyScale * a + lip, outA) * mask;
                    gG = MinF(tintG * bodyScale * a + lip, outA) * mask;
                    gB = MinF(tintB * bodyScale * a + lip, outA) * mask;
                    gA = outA * mask;
                } else {
                    const float t = Clamp01(inside * invBevel);
                    const float omt = 1.0f - t;
                    const float H = std::sqrt(MaxF(0.0f, 1.0f - omt * omt));
                    const float dHdt = omt / MaxF(H, 0.14f);
                    const float rimMask = 1.0f - SmoothStepInv(0.0f, invRimSpan, inside);

                    const float nSlope = dHdt * slopeScale;
                    const float nxRaw = n2x * nSlope;
                    const float nyRaw = n2y * nSlope;
                    const float invNLen = 1.0f / std::sqrt(nxRaw * nxRaw + nyRaw * nyRaw + 1.0f);
                    const float Nx = nxRaw * invNLen;
                    const float Ny = nyRaw * invNLen;
                    const float Nz = invNLen;

                    const float k = 1.0f - kEtaSq * (1.0f - Nz * Nz);
                    const float rFactor = kEta * Nz - std::sqrt(MaxF(k, 0.0f));
                    const float Rx = rFactor * Nx;
                    const float Ry = rFactor * Ny;

                    const float refrPxX = Rx * (H * refrScale) + (-px * invHEffX) * (lensPullPx * H);
                    const float refrPxY = Ry * (H * refrScale) + (-py * invHEffY) * (lensPullPx * H);
                    const float caMag = chromaScale * rimMask;
                    const float caPxX = Rx * caMag;
                    const float caPxY = Ry * caMag;

                    const float winU = winPx * invVpW;
                    const float baseU = winU + refrPxX * invVpW;
                    const float baseV = winV + refrPxY * invVpH;
                    float envR, envG, envB;
                    if (std::fabs(caPxX) + std::fabs(caPxY) < 1e-6f) {
                        envG = StudioField(baseU, baseV, theme);
                        envR = envG;
                        envB = envG;
                    } else {
                        StudioFieldCA(baseU, baseV, caPxX * invVpW, caPxY * invVpH, theme, envR, envG, envB);
                    }

                    const float causticDir = MaxF(0.0f, n2x * kCausticDx + n2y * kCausticDy);
                    const float causticBand = SmoothStepInv(0.0f, invCausticRise, inside)
                                            * (1.0f - SmoothStepInv(causticMid, invCausticFall, inside));
                    const float caustic = causticDir * causticDir * causticBand * causticActive;

                    const float refrWeight = Lerp(p.refrMix[0], p.refrMix[1], rimMask);
                    const float innerDepth = SmoothStepInv(0.0f, invDepthRise, inside)
                                           * (1.0f - SmoothStepInv(depthMid, invDepthFall, inside));
                    const float oMenRatio = inside * invOuterMeniscusW;
                    const float outerMeniscus = std::exp(-(oMenRatio * oMenRatio));
                    const float bodyBias = vertSheenRow
                                         + caustic * causticThemeMul
                                         - innerDepth * innerDepthMul
                                         - outerMeniscus * outerMeniscusMul
                                         + lift;

                    const float bodyR = Clamp(Lerp(tintR, envR, refrWeight) + bodyBias, 0.0f, 1.02f);
                    const float bodyG = Clamp(Lerp(tintG, envG, refrWeight) + bodyBias, 0.0f, 1.02f);
                    const float bodyB = Clamp(Lerp(tintB, envB, refrWeight) + bodyBias, 0.0f, 1.02f);

                    const float fres = 0.04f + 0.96f * Pow4(MaxF(1.0f - Clamp01(Nz), 1e-4f));
                    const float sp1 = Pow84(MaxF(Nx * H1x + Ny * H1y + Nz * H1z, 1e-4f));
                    const float sp2 = Pow38(MaxF(Nx * H2x + Ny * H2y + Nz * H2z, 1e-4f)) * 0.28f;

                    const float rimDot = n2x * kRimDx + n2y * kRimDy;
                    const float rimDir = 0.40f
                                       + 0.60f * Clamp(-rimDot, -0.32f, 1.0f)
                                       + 0.26f * MaxF(0.0f, rimDot);
                    const float dRim = (inside - rimCenter) * invRimW;
                    const float rimLine = std::exp(-(dRim * dRim)) * MaxF(rimDir, 0.0f);

                    float curSpec = 0.0f;
                    if (hasHover) {
                        const float dPx = ptrPxX - px;
                        const float dSq = dPx * dPx + dPySqRow;
                        const float invCurLen = 1.0f / std::sqrt(dSq + curZSq);
                        const float lcx = dPx * invCurLen;
                        const float lcy = dPyRow * invCurLen;
                        const float lcz = curZ * invCurLen;
                        const float hczRaw = lcz + 1.0f;
                        const float invHCurLen = 1.0f / std::sqrt(lcx * lcx + lcy * lcy + hczRaw * hczRaw);
                        const float ndh = (Nx * lcx + Ny * lcy + Nz * hczRaw) * invHCurLen;
                        const float curBevel = Pow52(MaxF(ndh, 1e-4f)) * hover * (0.28f + 0.72f * rimMask);
                        const float curDome = std::exp(-dSq * invCurDomeDenom) * hover * 0.14f;
                        curSpec = curBevel * 0.52f + curDome;
                    }

                    const float specVal = (sp1 * 0.64f + sp2 * 0.44f + curSpec
                                         + fres * fresHoverMul + rimLine * rimBoostHover) * specScale;

                    const float a = Lerp(p.alpha[0], p.alpha[1], rimMask) * disabledAlphaMul;
                    const float outA = Clamp01(a + specVal * 0.85f);
                    gR = MinF(bodyR * a + specVal, outA) * mask;
                    gG = MinF(bodyG * a + specVal, outA) * mask;
                    gB = MinF(bodyB * a + specVal, outA) * mask;
                    gA = outA * mask;
                }
            }

            const float invGA = 1.0f - gA;
            const float outR = (gR + shR * invGA) * opacity;
            const float outG = (gG + shR * invGA) * opacity;
            const float outB = (gB + shR * invGA) * opacity;
            const float outA = (gA + shA * invGA) * opacity;
            StorePixel(dst, outR, outG, outB, outA, blendOver);
        }
    }
}

inline void RenderTile(uint8_t* bgra, int strideBytes,
                       const TileMetrics& m, const Params& p, bool blendOver = false) noexcept {
    RenderControl(bgra, strideBytes, m.widthPx, m.heightPx, m.originPxX, m.originPxY, p, blendOver);
}

inline Params MakePrimary(RectF r, float vpW, float vpH, float dpr, float theme,
                          float hover, float press, bool disabled,
                          float ptrX, float ptrY, float opacity = 1.0f) noexcept {
    using namespace detail;
    Params p{};
    p.vpW = vpW; p.vpH = vpH; p.dpr = dpr;
    p.x = r.x; p.y = r.y; p.w = r.w; p.h = r.h;
    p.theme = theme;
    p.hover = disabled ? 0.0f : hover;
    p.press = disabled ? 0.0f : press;
    p.disabled = disabled ? 1.0f : 0.0f;
    p.pointerX = ptrX; p.pointerY = ptrY;
    p.opacity = opacity;
    p.bevel = 7.5f;
    p.slope = 0.88f;
    p.refract = 1.05f;
    p.lensPull = 2.0f;
    p.chroma = 0.40f;
    SetTintGray(p, Lerp(0.085f, 0.93f, theme));
    p.alpha[0] = 0.92f; p.alpha[1] = 0.98f;
    p.refrMix[0] = 0.03f; p.refrMix[1] = Lerp(0.20f, 0.19f, theme);
    p.specBoost = Lerp(1.06f, 0.92f, theme);
    p.rimBoost = Lerp(0.54f, 0.50f, theme);
    p.shadowAlpha = Lerp(0.16f, 0.24f, theme);
    p.shadowSpread = 8.5f;
    p.shadowOffY = 2.6f;
    return p;
}

inline Params MakeSecondary(RectF r, float vpW, float vpH, float dpr, float theme,
                            float hover, float press, bool disabled,
                            float ptrX, float ptrY, float opacity = 1.0f) noexcept {
    using namespace detail;
    const float h = disabled ? 0.0f : Clamp01(hover);
    const float lt = Lerp(1.0f, 0.98f, h);
    Params p{};
    p.vpW = vpW; p.vpH = vpH; p.dpr = dpr;
    p.x = r.x; p.y = r.y; p.w = r.w; p.h = r.h;
    p.theme = theme;
    p.hover = h;
    p.press = disabled ? 0.0f : press;
    p.disabled = disabled ? 1.0f : 0.0f;
    p.pointerX = ptrX; p.pointerY = ptrY;
    p.opacity = opacity;
    p.bevel = 6.8f;
    p.slope = 0.86f;
    p.refract = 1.0f + 0.08f * h;
    p.lensPull = 1.8f;
    p.chroma = 0.35f;
    SetTintGray(p, Lerp(lt, 0.20f, theme));
    p.alpha[0] = Lerp(Lerp(0.46f, 0.78f, h), Lerp(0.42f, 0.58f, h), theme);
    p.alpha[1] = Lerp(Lerp(0.84f, 0.97f, h), Lerp(0.80f, 0.92f, h), theme);
    p.refrMix[0] = 0.10f;
    p.refrMix[1] = Lerp(0.34f + 0.10f * h, 0.34f + 0.08f * h, theme);
    p.specBoost = Lerp(0.96f + 0.14f * h, 0.90f + 0.12f * h, theme);
    p.rimBoost = Lerp(0.54f + 0.14f * h, 0.52f + 0.12f * h, theme);
    p.shadowAlpha = Lerp(0.08f + 0.09f * h, 0.20f + 0.08f * h, theme);
    p.shadowSpread = 6.5f + 1.5f * h;
    p.shadowOffY = 1.8f + 1.0f * h;
    return p;
}

inline Params MakeSegTrack(RectF trackRect, float vpW, float vpH, float dpr,
                           float theme, float opacity = 1.0f) noexcept {
    using namespace detail;
    Params p{};
    p.vpW = vpW; p.vpH = vpH; p.dpr = dpr;
    p.x = trackRect.x; p.y = trackRect.y; p.w = trackRect.w; p.h = trackRect.h;
    p.pad = 2.0f;
    p.theme = theme;
    p.opacity = opacity;
    p.isTrack = true;
    SetTintGray(p, Lerp(0.76f, 0.045f, theme));
    const float a = Lerp(0.25f, 0.48f, theme);
    p.alpha[0] = a; p.alpha[1] = a;
    p.refrMix[0] = 0.0f; p.refrMix[1] = 0.0f;
    p.shadowAlpha = 0.0f;
    return p;
}

inline Params MakeSegPill(RectF pillRect, float vpW, float vpH, float dpr, float theme,
                          float hover, float press, float ptrX, float ptrY,
                          float opacity = 1.0f) noexcept {
    using namespace detail;
    Params p{};
    p.vpW = vpW; p.vpH = vpH; p.dpr = dpr;
    p.x = pillRect.x; p.y = pillRect.y; p.w = pillRect.w; p.h = pillRect.h;
    p.theme = theme;
    p.hover = hover;
    p.press = press;
    p.pointerX = ptrX; p.pointerY = ptrY;
    p.opacity = opacity;
    p.bevel = 6.4f;
    p.slope = 0.86f;
    p.refract = 0.98f;
    p.lensPull = 1.7f;
    p.chroma = 0.35f;
    SetTintGray(p, Lerp(1.0f, 0.27f, theme));
    p.alpha[0] = Lerp(0.84f, 0.74f, theme);
    p.alpha[1] = Lerp(0.96f, 0.92f, theme);
    p.refrMix[0] = Lerp(0.06f, 0.08f, theme);
    p.refrMix[1] = Lerp(0.26f, 0.30f, theme);
    p.specBoost = Lerp(0.94f, 0.88f, theme);
    p.rimBoost = Lerp(0.54f, 0.50f, theme);
    p.shadowAlpha = Lerp(0.10f, 0.24f, theme);
    p.shadowSpread = 6.0f;
    p.shadowOffY = 1.6f;
    return p;
}

inline Params MakeSwitchTrack(RectF trackRect, float vpW, float vpH, float dpr,
                              float theme, float checked, float opacity = 1.0f) noexcept {
    using namespace detail;
    const float ck = Clamp01(checked);
    const float offTint = Lerp(0.74f, 0.11f, theme);
    const float onTint = Lerp(0.15f, 0.50f, theme);
    const float offAlpha = Lerp(0.42f, 0.64f, theme);
    const float onAlpha = Lerp(0.90f, 0.88f, theme);
    const float a = Lerp(offAlpha, onAlpha, ck);

    Params p{};
    p.vpW = vpW; p.vpH = vpH; p.dpr = dpr;
    p.x = trackRect.x; p.y = trackRect.y; p.w = trackRect.w; p.h = trackRect.h;
    p.pad = 2.0f;
    p.theme = theme;
    p.opacity = opacity;
    p.isTrack = true;
    SetTintGray(p, Lerp(offTint, onTint, ck));
    p.alpha[0] = a; p.alpha[1] = a;
    p.refrMix[0] = 0.0f; p.refrMix[1] = 0.0f;
    p.shadowAlpha = 0.0f;
    return p;
}

inline Params MakeSwitchThumb(RectF trackRect, float vpW, float vpH, float dpr,
                              float theme, float checked, float hover, float press,
                              float ptrX, float ptrY, float opacity = 1.0f) noexcept {
    using namespace detail;
    const float ck = Clamp01(checked);
    const float pr = Clamp01(press);
    constexpr float kInset = 3.0f;
    const float baseD = MaxF(0.0f, trackRect.h - kInset * 2.0f);
    const float stretch = pr * 2.0f;
    const float tw = baseD + stretch;
    const float travel = MaxF(0.0f, trackRect.w - kInset * 2.0f - tw);
    const float tx = trackRect.x + kInset + travel * ck;
    const float ty = trackRect.y + kInset;

    Params p{};
    p.vpW = vpW; p.vpH = vpH; p.dpr = dpr;
    p.x = tx; p.y = ty; p.w = tw; p.h = baseD;
    p.theme = theme;
    p.hover = hover;
    p.press = pr * 0.5f;
    p.pointerX = ptrX - ((tx + tw * 0.5f) - (trackRect.x + trackRect.w * 0.5f));
    p.pointerY = ptrY;
    p.opacity = opacity;
    p.bevel = baseD * 0.46f;
    p.slope = 1.02f;
    p.refract = 1.08f;
    p.lensPull = 2.5f;
    p.chroma = 0.35f;
    SetTintGray(p, Lerp(1.0f, 0.98f, theme));
    p.alpha[0] = 0.95f; p.alpha[1] = 0.99f;
    p.refrMix[0] = 0.05f; p.refrMix[1] = 0.24f;
    p.specBoost = 1.12f;
    p.rimBoost = 0.58f;
    p.shadowAlpha = Lerp(0.18f, 0.30f, theme);
    p.shadowSpread = 5.5f;
    p.shadowOffY = 1.6f;
    return p;
}

inline Params MakeHeaderGhost(RectF r, float vpW, float vpH, float dpr, float theme,
                              float hover, float press, float ptrX, float ptrY,
                              float opacity = 1.0f) noexcept {
    using namespace detail;
    const float op = MaxF(hover, press) * opacity;
    Params p{};
    p.vpW = vpW; p.vpH = vpH; p.dpr = dpr;
    p.x = r.x; p.y = r.y; p.w = r.w; p.h = r.h;
    p.theme = theme;
    p.hover = hover;
    p.press = press;
    p.pointerX = ptrX; p.pointerY = ptrY;
    p.opacity = op > 0.004f ? op : 0.0f;
    p.bevel = 6.8f;
    p.slope = 0.88f;
    p.refract = 0.96f;
    p.lensPull = 1.7f;
    p.chroma = 0.35f;
    SetTintGray(p, Lerp(1.0f, 0.24f, theme));
    p.alpha[0] = Lerp(0.50f, 0.48f, theme);
    p.alpha[1] = Lerp(0.86f, 0.84f, theme);
    p.refrMix[0] = 0.08f; p.refrMix[1] = 0.30f;
    p.specBoost = 0.90f;
    p.rimBoost = 0.50f;
    p.shadowAlpha = Lerp(0.08f, 0.18f, theme);
    p.shadowSpread = 5.5f;
    p.shadowOffY = 1.4f;
    return p;
}

}
