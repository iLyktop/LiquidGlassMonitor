#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_2.h>
#include <dcomp.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <cmath>
#include <string>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include <cstdio>

#include "config.h"
#include "physics.h"
#include "metrics.h"
#include "capture.h"
#include "shaders.h"

struct GlassCB {
    float canvasSize[2];
    float glassSize[2];
    float glassCenter[2];
    float radius;
    float dpi;

    float strength;
    float transparency;
    float time;
    float isDark;

    float mouse[2];
    float hover;
    float press;

    float ripplePos[2];
    float rippleRadius;
    float rippleAlpha;

    float scale[2];
    float skew[2];

    float offset[2];
    float texSize[2];

    float enableShadow;
    float pad0;
    float pad1;
    float pad2;
};

struct MetricEntry {
    std::wstring label;
    std::wstring value;
    float percent; // -1 if not a percentage
    D2D1_COLOR_F accent;
    const std::vector<float>* history = nullptr;
};

struct TextCacheKey {
    IDWriteTextFormat* fmt;
    int align;
    int wPx;
    int hPx;
    std::wstring text;

    bool operator==(const TextCacheKey& o) const {
        return fmt == o.fmt && align == o.align && wPx == o.wPx && hPx == o.hPx && text == o.text;
    }
};

struct TextCacheKeyHash {
    size_t operator()(const TextCacheKey& k) const {
        size_t h = std::hash<void*>()(k.fmt);
        h ^= (size_t)k.align * 2654435761ULL;
        h ^= ((size_t)k.wPx << 16) ^ (size_t)k.hPx;
        h ^= std::hash<std::wstring>()(k.text) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
        return h;
    }
};

class GlassRenderer {
public:
    static constexpr int PAD_LOGICAL = 38;

    GlassRenderer() = default;
    ~GlassRenderer() { Shutdown(); }

    bool Init(HWND hwnd, int width, int height) {
        hwnd_ = hwnd;
        width_ = std::max(width, 64);
        height_ = std::max(height, 64);

        UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };

        // Crucial for Optimus / hybrid-GPU laptops (e.g. Intel Iris Xe + NVIDIA RTX):
        // Pick the adapter that actually owns the attached desktop display (usually the low-power iGPU).
        // This guarantees DXGI Desktop Duplication works without GDI BitBlt fallback AND avoids waking the dGPU!
        IDXGIAdapter1* displayAdapter = FindDisplayOwningAdapter();
        HRESULT hr = E_FAIL;
        if (displayAdapter) {
            hr = D3D11CreateDevice(displayAdapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags,
                levels, 2, D3D11_SDK_VERSION, &dev_, nullptr, &ctx_);
            displayAdapter->Release();
        }
        if (FAILED(hr)) {
            hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
                levels, 2, D3D11_SDK_VERSION, &dev_, nullptr, &ctx_);
        }
        if (FAILED(hr)) {
            hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags,
                levels, 2, D3D11_SDK_VERSION, &dev_, nullptr, &ctx_);
            if (FAILED(hr)) return false;
        }

        IDXGIDevice* dxgiDev = nullptr;
        if (FAILED(dev_->QueryInterface(__uuidof(IDXGIDevice), (void**)&dxgiDev))) return false;

        IDXGIAdapter* adapter = nullptr;
        dxgiDev->GetAdapter(&adapter);
        IDXGIFactory2* factory = nullptr;
        adapter->GetParent(__uuidof(IDXGIFactory2), (void**)&factory);

        DXGI_SWAP_CHAIN_DESC1 scd{};
        scd.Width = (UINT)width_;
        scd.Height = (UINT)height_;
        scd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        scd.SampleDesc.Count = 1;
        scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        scd.BufferCount = 2;
        scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        scd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;

        hr = factory->CreateSwapChainForComposition(dxgiDev, &scd, nullptr, &swapChain_);
        factory->Release();
        adapter->Release();
        if (FAILED(hr)) { dxgiDev->Release(); return false; }

        hr = DCompositionCreateDevice(dxgiDev, __uuidof(IDCompositionDevice), (void**)&dcompDev_);
        if (FAILED(hr)) { dxgiDev->Release(); return false; }
        dcompDev_->CreateTargetForHwnd(hwnd_, TRUE, &dcompTarget_);
        dcompDev_->CreateVisual(&dcompVisual_);
        dcompVisual_->SetContent(swapChain_);
        dcompTarget_->SetRoot(dcompVisual_);
        dcompDev_->Commit();

        D2D1_FACTORY_OPTIONS opts{};
        D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &opts, (void**)&d2dFactory_);
        d2dFactory_->CreateDevice(dxgiDev, &d2dDevice_);
        d2dDevice_->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &d2dCtx_);
        dxgiDev->Release();

        if (d2dCtx_) {
            d2dCtx_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
            d2dCtx_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            // Pre-allocate reusable solid brushes (zero per-frame COM allocations!)
            D2D1_COLOR_F white = D2D1::ColorF(1, 1, 1, 1);
            d2dCtx_->CreateSolidColorBrush(white, &brInk1_);
            d2dCtx_->CreateSolidColorBrush(white, &brInk2_);
            d2dCtx_->CreateSolidColorBrush(white, &brOutline_);
            d2dCtx_->CreateSolidColorBrush(white, &brTrack_);
            d2dCtx_->CreateSolidColorBrush(white, &brDiv_);
            d2dCtx_->CreateSolidColorBrush(white, &brAccent_);
            d2dCtx_->CreateSolidColorBrush(white, &brTemp_);
        }
        if (d2dFactory_) {
            D2D1_STROKE_STYLE_PROPERTIES sp = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND);
            d2dFactory_->CreateStrokeStyle(&sp, nullptr, 0, &roundStroke_);
        }

        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)&dwrite_);
        CreateTextFormats();

        if (!CompileShaders()) return false;
        CreateTargets();

        capture_.Init(dev_, ctx_);
        return true;
    }

    void Shutdown() {
        ClearTextCache();
        capture_.Shutdown();
        ReleaseTargets();
        SafeRelease(brInk1_); SafeRelease(brInk2_); SafeRelease(brOutline_);
        SafeRelease(brTrack_); SafeRelease(brDiv_); SafeRelease(brAccent_); SafeRelease(brTemp_);
        SafeRelease(roundStroke_);
        SafeRelease(fmtTitle_); SafeRelease(fmtLabel_); SafeRelease(fmtValue_); SafeRelease(fmtBig_); SafeRelease(fmtTiny_);
        SafeRelease(dwrite_);
        SafeRelease(d2dCtx_); SafeRelease(d2dDevice_); SafeRelease(d2dFactory_);
        SafeRelease(sampler_); SafeRelease(cbuffer_); SafeRelease(ps_); SafeRelease(vs_);
        SafeRelease(dcompVisual_); SafeRelease(dcompTarget_); SafeRelease(dcompDev_);
        SafeRelease(swapChain_);
        SafeRelease(ctx_); SafeRelease(dev_);
    }

    void Resize(int width, int height) {
        width = std::max(width, 64);
        height = std::max(height, 64);
        if (width == width_ && height == height_) return;
        width_ = width;
        height_ = height;
        ClearTextCache();
        ReleaseTargets();
        swapChain_->ResizeBuffers(2, (UINT)width_, (UINT)height_, DXGI_FORMAT_B8G8R8A8_UNORM, 0);
        CreateTargets();
        if (dcompDev_) dcompDev_->Commit();
    }

    void ComputeGlassLogicalSize(const AppConfig& cfg, const MetricsSnapshot& snap, int& outW, int& outH) const {
        auto entries = BuildEntries(cfg, snap);
        int count = std::max(1, (int)entries.size());
        float s = cfg.scale;

        switch (cfg.shape) {
            case WidgetShape::Card:
                outW = (int)std::round(234.0f * s);
                outH = (int)std::round((36.0f + count * 30.0f + 12.0f) * s);
                break;
            case WidgetShape::Capsule: {
                int shown = std::min(count, 5);
                outW = (int)std::round((26.0f + shown * 88.0f) * s);
                outH = (int)std::round(50.0f * s);
                break;
            }
            case WidgetShape::Orb:
                outW = (int)std::round(122.0f * s);
                outH = (int)std::round(122.0f * s);
                break;
            case WidgetShape::Tile:
                outW = (int)std::round(184.0f * s);
                outH = (int)std::round(170.0f * s);
                break;
            case WidgetShape::Vertical:
                outW = (int)std::round(94.0f * s);
                outH = (int)std::round((22.0f + std::min(count, 7) * 44.0f + 10.0f) * s);
                break;
        }
    }

    bool IsColorAdapting() const { return colorAdapting_; }

    // Returns true if backdrop texture behind the glass updated this frame
    bool Render(
        const AppConfig& cfg,
        const MetricsSnapshot& snap,
        const JellyPhysics& phys,
        int winScreenX, int winScreenY,
        int glassW, int glassH,
        float dpi,
        float mouseLocalX, float mouseLocalY,
        float timeSec,
        bool isTucked,
        DockEdge dockEdge,
        bool isMoving
    ) {
        if (!dev_ || !ctx_ || !swapChain_ || !rtv_ || !d2dCtx_) return false;

        bool needLum = (cfg.themeMode == ThemeMode::Auto);
        bool backdropUpdated = capture_.CaptureRegion(winScreenX, winScreenY, width_, height_, isMoving, needLum);

        float targetDark = 0.0f;
        if (cfg.themeMode == ThemeMode::DarkBg) {
            targetDark = 1.0f;
        } else if (cfg.themeMode == ThemeMode::LightBg) {
            targetDark = 0.0f;
        } else {
            float lum = capture_.GetLuminance();
            targetDark = (lum < 0.48f) ? 1.0f : (lum > 0.56f ? 0.0f : (0.56f - lum) / 0.08f);
        }
        float darkDiff = targetDark - smoothDark_;
        if (std::fabs(darkDiff) > 0.004f) {
            smoothDark_ += darkDiff * 0.18f;
            colorAdapting_ = true;
        } else {
            smoothDark_ = targetDark;
            colorAdapting_ = false;
        }

        float radius = 22.0f * cfg.scale * dpi;
        if (cfg.shape == WidgetShape::Capsule) {
            radius = glassH * 0.5f;
        } else if (cfg.shape == WidgetShape::Orb) {
            radius = std::min(glassW, glassH) * 0.5f;
        } else if (cfg.shape == WidgetShape::Tile) {
            radius = 28.0f * cfg.scale * dpi;
        } else if (cfg.shape == WidgetShape::Vertical) {
            radius = 24.0f * cfg.scale * dpi;
        }

        // Pass 1: Liquid Glass D3D11 shader
        float clear[4] = { 0, 0, 0, 0 };
        ctx_->ClearRenderTargetView(rtv_, clear);
        ctx_->OMSetRenderTargets(1, &rtv_, nullptr);

        D3D11_VIEWPORT vp{ 0, 0, (float)width_, (float)height_, 0.0f, 1.0f };
        ctx_->RSSetViewports(1, &vp);

        GlassCB cb{};
        cb.canvasSize[0] = (float)width_;
        cb.canvasSize[1] = (float)height_;
        cb.glassSize[0] = (float)glassW;
        cb.glassSize[1] = (float)glassH;
        cb.glassCenter[0] = width_ * 0.5f;
        cb.glassCenter[1] = height_ * 0.5f;
        cb.radius = radius;
        cb.dpi = dpi;

        cb.strength = cfg.refraction;
        cb.transparency = cfg.transparency;
        cb.time = timeSec;
        cb.isDark = smoothDark_;

        cb.mouse[0] = mouseLocalX;
        cb.mouse[1] = mouseLocalY;
        cb.hover = phys.hover;
        cb.press = phys.press;

        cb.ripplePos[0] = phys.rippleX;
        cb.ripplePos[1] = phys.rippleY;
        cb.rippleRadius = phys.rippleRadius;
        cb.rippleAlpha = phys.rippleAlpha;

        cb.scale[0] = phys.scaleX;
        cb.scale[1] = phys.scaleY;
        cb.skew[0] = phys.skewX * 0.01745329f;
        cb.skew[1] = phys.skewY * 0.01745329f;

        cb.offset[0] = phys.offsetX * dpi;
        cb.offset[1] = phys.offsetY * dpi;
        cb.texSize[0] = (float)width_;
        cb.texSize[1] = (float)height_;
        cb.enableShadow = cfg.enableShadow ? 1.0f : 0.0f;

        ctx_->UpdateSubresource(cbuffer_, 0, nullptr, &cb, 0, 0);

        ID3D11ShaderResourceView* srv = capture_.GetSRV();
        ctx_->IASetInputLayout(nullptr);
        ctx_->RSSetState(nullptr);
        ctx_->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
        ctx_->OMSetDepthStencilState(nullptr, 0);
        ctx_->GSSetShader(nullptr, nullptr, 0);
        ctx_->VSSetShader(vs_, nullptr, 0);
        ctx_->PSSetShader(ps_, nullptr, 0);
        ctx_->PSSetConstantBuffers(0, 1, &cbuffer_);
        ctx_->PSSetShaderResources(0, 1, &srv);
        ctx_->PSSetSamplers(0, 1, &sampler_);
        ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx_->Draw(3, 0);

        ID3D11ShaderResourceView* nullSrv = nullptr;
        ctx_->PSSetShaderResources(0, 1, &nullSrv);

        // Pass 2: Direct2D crisp text (cached layouts + cached brushes) & charts
        d2dCtx_->BeginDraw();

        float cx = width_ * 0.5f;
        float cy = height_ * 0.5f;
        float skX = std::tan(phys.skewX * 0.01745329f);
        float skY = std::tan(phys.skewY * 0.01745329f);

        D2D1_MATRIX_3X2_F mToOrigin = D2D1::Matrix3x2F::Translation(-cx, -cy);
        D2D1_MATRIX_3X2_F mScale = D2D1::Matrix3x2F::Scale(phys.scaleX, phys.scaleY);
        D2D1_MATRIX_3X2_F mSkew = D2D1::Matrix3x2F(1.0f, skY, skX, 1.0f, 0.0f, 0.0f);
        D2D1_MATRIX_3X2_F mBack = D2D1::Matrix3x2F::Translation(cx + phys.offsetX * dpi, cy + phys.offsetY * dpi);
        d2dCtx_->SetTransform(mToOrigin * mScale * mSkew * mBack);

        float gx = (width_ - glassW) * 0.5f;
        float gy = (height_ - glassH) * 0.5f;

        D2D1_COLOR_F inkPrimary, inkSecondary, outlineColor;
        bool useOutline = true;

        if (cfg.textOutlineMode == TextOutlineMode::WhiteTextBlackOutline) {
            inkPrimary   = D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.99f);
            inkSecondary = D2D1::ColorF(0.90f, 0.94f, 1.0f, 0.95f);
            outlineColor = D2D1::ColorF(0.02f, 0.03f, 0.06f, 0.88f);
            useOutline = true;
        } else if (cfg.textOutlineMode == TextOutlineMode::BlackTextWhiteOutline) {
            inkPrimary   = D2D1::ColorF(0.05f, 0.07f, 0.12f, 0.98f);
            inkSecondary = D2D1::ColorF(0.15f, 0.20f, 0.30f, 0.94f);
            outlineColor = D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.92f);
            useOutline = true;
        } else {
            inkPrimary   = LerpColor(D2D1::ColorF(0.06f, 0.09f, 0.14f, 0.97f), D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.99f), smoothDark_);
            inkSecondary = LerpColor(D2D1::ColorF(0.18f, 0.23f, 0.32f, 0.88f), D2D1::ColorF(0.86f, 0.91f, 0.98f, 0.92f), smoothDark_);
            outlineColor = LerpColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.86f), D2D1::ColorF(0.02f, 0.03f, 0.06f, 0.84f), smoothDark_);
            useOutline = (cfg.textOutlineMode == TextOutlineMode::Auto);
        }

        activeUseOutline_ = useOutline;
        D2D1_COLOR_F trackColor = LerpColor(D2D1::ColorF(0.08f, 0.12f, 0.20f, 0.16f), D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.18f), smoothDark_);
        D2D1_COLOR_F divColor   = LerpColor(D2D1::ColorF(0.10f, 0.14f, 0.22f, 0.16f), D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.20f), smoothDark_);

        if (brInk1_)    brInk1_->SetColor(inkPrimary);
        if (brInk2_)    brInk2_->SetColor(inkSecondary);
        if (brOutline_) brOutline_->SetColor(outlineColor);
        if (brTrack_)   brTrack_->SetColor(trackColor);
        if (brDiv_)     brDiv_->SetColor(divColor);

        auto entries = BuildEntries(cfg, snap);

        if (isTucked && phys.hideProgress > 0.75f) {
            DrawTuckedIndicator(gx, gy, (float)glassW, (float)glassH, dpi, dockEdge, inkPrimary);
        } else {
            switch (cfg.shape) {
                case WidgetShape::Card:
                    DrawCardLayout(gx, gy, (float)glassW, (float)glassH, cfg.scale * dpi, entries, inkSecondary, phys.hover);
                    break;
                case WidgetShape::Capsule:
                    DrawCapsuleLayout(gx, gy, (float)glassW, (float)glassH, cfg.scale * dpi, entries);
                    break;
                case WidgetShape::Orb:
                    DrawOrbLayout(gx, gy, (float)glassW, (float)glassH, cfg.scale * dpi, cfg, snap, trackColor);
                    break;
                case WidgetShape::Tile:
                    DrawTileLayout(gx, gy, (float)glassW, (float)glassH, cfg.scale * dpi, entries, trackColor);
                    break;
                case WidgetShape::Vertical:
                    DrawVerticalLayout(gx, gy, (float)glassW, (float)glassH, cfg.scale * dpi, entries);
                    break;
            }
        }

        d2dCtx_->SetTransform(D2D1::Matrix3x2F::Identity());
        d2dCtx_->EndDraw();

        // DirectComposition swapchains present directly via Present(0, 0);
        // calling dcompDev_->Commit() every frame is unnecessary once SetContent() is committed!
        swapChain_->Present(0, 0);
        return backdropUpdated;
    }

private:
    HWND hwnd_ = nullptr;
    int width_ = 256;
    int height_ = 256;

    ID3D11Device* dev_ = nullptr;
    ID3D11DeviceContext* ctx_ = nullptr;
    IDXGISwapChain1* swapChain_ = nullptr;
    ID3D11RenderTargetView* rtv_ = nullptr;

    ID3D11VertexShader* vs_ = nullptr;
    ID3D11PixelShader* ps_ = nullptr;
    ID3D11Buffer* cbuffer_ = nullptr;
    ID3D11SamplerState* sampler_ = nullptr;

    IDCompositionDevice* dcompDev_ = nullptr;
    IDCompositionTarget* dcompTarget_ = nullptr;
    IDCompositionVisual* dcompVisual_ = nullptr;

    ID2D1Factory1* d2dFactory_ = nullptr;
    ID2D1Device* d2dDevice_ = nullptr;
    ID2D1DeviceContext* d2dCtx_ = nullptr;
    ID2D1Bitmap1* d2dTargetBmp_ = nullptr;

    // Reusable D2D resources (allocated once, zero per-frame COM churn!)
    ID2D1SolidColorBrush* brInk1_ = nullptr;
    ID2D1SolidColorBrush* brInk2_ = nullptr;
    ID2D1SolidColorBrush* brOutline_ = nullptr;
    ID2D1SolidColorBrush* brTrack_ = nullptr;
    ID2D1SolidColorBrush* brDiv_ = nullptr;
    ID2D1SolidColorBrush* brAccent_ = nullptr;
    ID2D1SolidColorBrush* brTemp_ = nullptr;
    ID2D1StrokeStyle* roundStroke_ = nullptr;

    IDWriteFactory* dwrite_ = nullptr;
    IDWriteTextFormat* fmtTitle_ = nullptr;
    IDWriteTextFormat* fmtLabel_ = nullptr;
    IDWriteTextFormat* fmtValue_ = nullptr;
    IDWriteTextFormat* fmtBig_ = nullptr;
    IDWriteTextFormat* fmtTiny_ = nullptr;

    std::unordered_map<TextCacheKey, IDWriteTextLayout*, TextCacheKeyHash> textCache_;

    DesktopCapture capture_;
    float smoothDark_ = 0.5f;
    bool colorAdapting_ = false;
    bool activeUseOutline_ = true;

    template<typename T>
    static void SafeRelease(T*& p) { if (p) { p->Release(); p = nullptr; } }

    static IDXGIAdapter1* FindDisplayOwningAdapter() {
        IDXGIFactory1* fac = nullptr;
        if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&fac)) || !fac) return nullptr;

        IDXGIAdapter1* chosen = nullptr;
        for (UINT i = 0; ; ++i) {
            IDXGIAdapter1* ad = nullptr;
            if (fac->EnumAdapters1(i, &ad) == DXGI_ERROR_NOT_FOUND) break;
            if (!ad) break;

            DXGI_ADAPTER_DESC1 desc{};
            ad->GetDesc1(&desc);
            if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) {
                ad->Release();
                continue;
            }

            // Prefer the hardware adapter that owns an attached desktop output (e.g. Intel iGPU on Optimus)
            bool hasDesktopOutput = false;
            bool hasPrimaryOutput = false;
            for (UINT o = 0; o < 8; ++o) {
                IDXGIOutput* out = nullptr;
                if (FAILED(ad->EnumOutputs(o, &out)) || !out) break;
                DXGI_OUTPUT_DESC od{};
                out->GetDesc(&od);
                if (od.AttachedToDesktop) {
                    hasDesktopOutput = true;
                    if (od.DesktopCoordinates.left <= 0 && od.DesktopCoordinates.right > 0 &&
                        od.DesktopCoordinates.top <= 0 && od.DesktopCoordinates.bottom > 0) {
                        hasPrimaryOutput = true;
                    }
                }
                out->Release();
            }

            if (hasPrimaryOutput) {
                if (chosen) chosen->Release();
                chosen = ad;
                break;
            }
            if (hasDesktopOutput && !chosen) {
                chosen = ad;
                continue;
            }
            ad->Release();
        }
        fac->Release();
        return chosen;
    }

    static D2D1_COLOR_F LerpColor(D2D1_COLOR_F a, D2D1_COLOR_F b, float t) {
        return D2D1::ColorF(
            a.r + (b.r - a.r) * t,
            a.g + (b.g - a.g) * t,
            a.b + (b.b - a.b) * t,
            a.a + (b.a - a.a) * t
        );
    }

    void ClearTextCache() {
        for (auto& kv : textCache_) {
            if (kv.second) kv.second->Release();
        }
        textCache_.clear();
    }

    IDWriteTextLayout* GetCachedLayout(const wchar_t* text, UINT32 len, IDWriteTextFormat* fmt,
                                       DWRITE_TEXT_ALIGNMENT align, float w, float h) {
        if (!dwrite_ || !fmt || !text || len == 0) return nullptr;
        int wPx = std::max(1, (int)std::round(w));
        int hPx = std::max(1, (int)std::round(h));
        TextCacheKey key{ fmt, (int)align, wPx, hPx, std::wstring(text, len) };

        auto it = textCache_.find(key);
        if (it != textCache_.end()) return it->second;

        if (textCache_.size() >= 96) ClearTextCache();

        IDWriteTextLayout* layout = nullptr;
        if (SUCCEEDED(dwrite_->CreateTextLayout(text, len, fmt, (float)wPx, (float)hPx, &layout)) && layout) {
            layout->SetTextAlignment(align);
            layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            layout->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            textCache_.emplace(std::move(key), layout);
        }
        return layout;
    }

    // Ultra-fast outlined text using cached IDWriteTextLayout + cached brush (zero shaping per frame!)
    void DrawTextOutlined(const wchar_t* text, UINT32 len, IDWriteTextFormat* fmt,
                          const D2D1_RECT_F& rect, ID2D1SolidColorBrush* fillBrush,
                          DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING) {
        if (!fillBrush || !text || len == 0) return;
        IDWriteTextLayout* layout = GetCachedLayout(text, len, fmt, align, rect.right - rect.left, rect.bottom - rect.top);
        if (!layout) return;

        if (activeUseOutline_ && brOutline_) {
            static constexpr float kOff[8][2] = {
                { -1.10f,  0.00f }, {  1.10f,  0.00f },
                {  0.00f, -1.10f }, {  0.00f,  1.10f },
                { -0.78f, -0.78f }, {  0.78f, -0.78f },
                { -0.78f,  0.78f }, {  0.78f,  0.78f }
            };
            for (int i = 0; i < 8; ++i) {
                d2dCtx_->DrawTextLayout(D2D1::Point2F(rect.left + kOff[i][0], rect.top + kOff[i][1]),
                    layout, brOutline_, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        }
        d2dCtx_->DrawTextLayout(D2D1::Point2F(rect.left, rect.top), layout, fillBrush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    void CreateTextFormats() {
        auto makeFmt = [&](float size, DWRITE_FONT_WEIGHT w, IDWriteTextFormat** out, DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING) {
            dwrite_->CreateTextFormat(L"Microsoft YaHei UI", nullptr, w, DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL, size, L"zh-CN", out);
            if (*out) {
                (*out)->SetTextAlignment(align);
                (*out)->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                (*out)->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            }
        };
        makeFmt(11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, &fmtTitle_);
        makeFmt(12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, &fmtLabel_);
        makeFmt(13.0f, DWRITE_FONT_WEIGHT_BOLD, &fmtValue_, DWRITE_TEXT_ALIGNMENT_TRAILING);
        makeFmt(24.0f, DWRITE_FONT_WEIGHT_BOLD, &fmtBig_, DWRITE_TEXT_ALIGNMENT_CENTER);
        makeFmt(10.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, &fmtTiny_, DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    bool CompileShaders() {
        ID3DBlob* vsBlob = nullptr;
        ID3DBlob* psBlob = nullptr;
        ID3DBlob* errBlob = nullptr;

        HRESULT hr = D3DCompile(LIQUID_GLASS_HLSL, strlen(LIQUID_GLASS_HLSL), "LiquidGlass", nullptr, nullptr,
            "VSMain", "vs_4_0", 0, 0, &vsBlob, &errBlob);
        if (FAILED(hr)) { SafeRelease(errBlob); return false; }

        hr = D3DCompile(LIQUID_GLASS_HLSL, strlen(LIQUID_GLASS_HLSL), "LiquidGlass", nullptr, nullptr,
            "PSMain", "ps_4_0", 0, 0, &psBlob, &errBlob);
        if (FAILED(hr)) { SafeRelease(vsBlob); SafeRelease(errBlob); return false; }

        dev_->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &vs_);
        dev_->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &ps_);
        vsBlob->Release();
        psBlob->Release();

        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = (sizeof(GlassCB) + 15) & ~15;
        bd.Usage = D3D11_USAGE_DEFAULT;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        dev_->CreateBuffer(&bd, nullptr, &cbuffer_);

        D3D11_SAMPLER_DESC sd{};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        dev_->CreateSamplerState(&sd, &sampler_);
        return true;
    }

    void CreateTargets() {
        ID3D11Texture2D* backBuf = nullptr;
        swapChain_->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&backBuf);
        if (backBuf) {
            dev_->CreateRenderTargetView(backBuf, nullptr, &rtv_);
            backBuf->Release();
        }

        IDXGISurface* surface = nullptr;
        swapChain_->GetBuffer(0, __uuidof(IDXGISurface), (void**)&surface);
        if (surface) {
            D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
                D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)
            );
            d2dCtx_->CreateBitmapFromDxgiSurface(surface, &bp, &d2dTargetBmp_);
            d2dCtx_->SetTarget(d2dTargetBmp_);
            surface->Release();
        }
    }

    void ReleaseTargets() {
        if (d2dCtx_) d2dCtx_->SetTarget(nullptr);
        SafeRelease(d2dTargetBmp_);
        SafeRelease(rtv_);
    }

    std::vector<MetricEntry> BuildEntries(const AppConfig& cfg, const MetricsSnapshot& snap) const {
        std::vector<MetricEntry> list;
        list.reserve(10);
        wchar_t buf[64];

        if (cfg.showCpu) {
            swprintf_s(buf, L"%.0f%%", snap.cpuPercent);
            list.push_back({ L"CPU", buf, snap.cpuPercent, D2D1::ColorF(0.22f, 0.72f, 1.0f, 0.96f), &snap.cpuHistory });
        }
        if (cfg.showGpu) {
            swprintf_s(buf, L"%.0f%%", snap.gpuPercent);
            list.push_back({ L"GPU", buf, snap.gpuPercent, D2D1::ColorF(0.68f, 0.46f, 1.0f, 0.96f), &snap.gpuHistory });
        }
        if (cfg.showRam) {
            swprintf_s(buf, L"%.0f%%", snap.ramPercent);
            list.push_back({ L"内存", buf, snap.ramPercent, D2D1::ColorF(0.20f, 0.84f, 0.64f, 0.96f), nullptr });
        }
        if (cfg.showNetDown) {
            list.push_back({ L"下载 ↓", SystemMetrics::FormatSpeed(snap.netDownBps), -1.0f, D2D1::ColorF(0.18f, 0.80f, 0.98f, 0.96f), &snap.netHistory });
        }
        if (cfg.showNetUp) {
            list.push_back({ L"上传 ↑", SystemMetrics::FormatSpeed(snap.netUpBps), -1.0f, D2D1::ColorF(1.0f, 0.64f, 0.28f, 0.96f), nullptr });
        }
        if (cfg.showDisk) {
            swprintf_s(buf, L"%.0f%%", snap.diskPercent);
            list.push_back({ L"磁盘", buf, snap.diskPercent, D2D1::ColorF(0.96f, 0.46f, 0.56f, 0.96f), nullptr });
        }
        if (cfg.showBattery && snap.batteryPercent >= 0) {
            swprintf_s(buf, L"%d%%%s", snap.batteryPercent, snap.batteryCharging ? L" ⚡" : L"");
            list.push_back({ L"电量", buf, (float)snap.batteryPercent, D2D1::ColorF(0.34f, 0.88f, 0.44f, 0.96f), nullptr });
        }
        if (cfg.showPing) {
            if (snap.pingMs >= 0) swprintf_s(buf, L"%d ms", snap.pingMs);
            else swprintf_s(buf, L"超时");
            list.push_back({ L"延迟", buf, -1.0f, D2D1::ColorF(0.98f, 0.78f, 0.24f, 0.96f), nullptr });
        }
        if (cfg.showClock) {
            list.push_back({ L"时间", snap.clockStr, -1.0f, D2D1::ColorF(0.55f, 0.74f, 1.0f, 0.96f), nullptr });
        }
        for (const auto& cv : snap.customValues) {
            std::wstring v = cv.value + (cv.unit.empty() ? L"" : L" " + cv.unit);
            list.push_back({ cv.name, v, -1.0f, D2D1::ColorF(0.92f, 0.52f, 0.86f, 0.96f), nullptr });
        }
        if (list.empty()) {
            swprintf_s(buf, L"%.0f%%", snap.cpuPercent);
            list.push_back({ L"CPU", buf, snap.cpuPercent, D2D1::ColorF(0.22f, 0.72f, 1.0f, 0.96f), &snap.cpuHistory });
        }
        return list;
    }

    void DrawSparkline(float x, float y, float w, float h, const std::vector<float>& hist, D2D1_COLOR_F col, float strokeW) {
        if (hist.size() < 2 || !brTemp_) return;

        // Lightweight translucent fill + crisp polyline using cached brush (zero per-frame gradient COM churn)
        ID2D1PathGeometry* fillGeo = nullptr;
        if (SUCCEEDED(d2dFactory_->CreatePathGeometry(&fillGeo)) && fillGeo) {
            ID2D1GeometrySink* sink = nullptr;
            if (SUCCEEDED(fillGeo->Open(&sink)) && sink) {
                float step = w / (float)(hist.size() - 1);
                sink->BeginFigure(D2D1::Point2F(x, y + h), D2D1_FIGURE_BEGIN_FILLED);
                for (size_t i = 0; i < hist.size(); ++i) {
                    float px = x + i * step;
                    float py = y + h * (1.0f - std::clamp(hist[i], 0.0f, 1.0f));
                    sink->AddLine(D2D1::Point2F(px, py));
                }
                sink->AddLine(D2D1::Point2F(x + w, y + h));
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();
                sink->Release();

                brTemp_->SetColor(D2D1::ColorF(col.r, col.g, col.b, 0.18f));
                d2dCtx_->FillGeometry(fillGeo, brTemp_);
            }
            fillGeo->Release();
        }

        brTemp_->SetColor(col);
        float step = w / (float)(hist.size() - 1);
        for (size_t i = 1; i < hist.size(); ++i) {
            float x0 = x + (i - 1) * step;
            float y0 = y + h * (1.0f - std::clamp(hist[i - 1], 0.0f, 1.0f));
            float x1 = x + i * step;
            float y1 = y + h * (1.0f - std::clamp(hist[i], 0.0f, 1.0f));
            d2dCtx_->DrawLine(D2D1::Point2F(x0, y0), D2D1::Point2F(x1, y1), brTemp_, strokeW);
        }
    }

    void DrawCardLayout(float gx, float gy, float gw, float gh, float s,
                        const std::vector<MetricEntry>& entries,
                        D2D1_COLOR_F ink2, float hover) {
        if (!brInk1_ || !brInk2_ || !brTrack_ || !brDiv_ || !brAccent_ || !brTemp_) return;

        D2D1_MATRIX_3X2_F prev;
        d2dCtx_->GetTransform(&prev);
        d2dCtx_->SetTransform(D2D1::Matrix3x2F::Scale(s, s, D2D1::Point2F(gx, gy)) * prev);

        float lw = gw / s;
        float lh = gh / s;

        brTemp_->SetColor(D2D1::ColorF(0.28f, 0.78f, 1.0f, 0.96f));
        d2dCtx_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(gx + 16.0f, gy + 17.0f), 3.6f, 3.6f), brTemp_);

        D2D1_RECT_F hdrRect = D2D1::RectF(gx + 25.0f, gy + 6.0f, gx + lw - 14.0f, gy + 28.0f);
        DrawTextOutlined(L"LiquidGlass", 11, fmtTitle_, hdrRect, brInk2_, DWRITE_TEXT_ALIGNMENT_LEADING);

        if (hover > 0.05f) {
            D2D1_COLOR_F gripCol = ink2;
            gripCol.a *= hover * 0.75f;
            brTemp_->SetColor(gripCol);
            d2dCtx_->DrawLine(D2D1::Point2F(gx + lw - 14.0f, gy + lh - 6.0f), D2D1::Point2F(gx + lw - 6.0f, gy + lh - 14.0f), brTemp_, 1.4f);
            d2dCtx_->DrawLine(D2D1::Point2F(gx + lw - 10.0f, gy + lh - 6.0f), D2D1::Point2F(gx + lw - 6.0f, gy + lh - 10.0f), brTemp_, 1.4f);
        }

        d2dCtx_->DrawLine(D2D1::Point2F(gx + 14.0f, gy + 30.0f), D2D1::Point2F(gx + lw - 14.0f, gy + 30.0f), brDiv_, 0.8f);

        float rowY = gy + 36.0f;
        for (const auto& e : entries) {
            brAccent_->SetColor(e.accent);

            d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(gx + 14.0f, rowY + 6.0f, gx + 17.5f, rowY + 18.0f), 1.8f, 1.8f), brAccent_);

            D2D1_RECT_F lRect = D2D1::RectF(gx + 23.0f, rowY, gx + 96.0f, rowY + 20.0f);
            DrawTextOutlined(e.label.c_str(), (UINT32)e.label.size(), fmtLabel_, lRect, brInk2_, DWRITE_TEXT_ALIGNMENT_LEADING);

            if (e.history && !e.history->empty()) {
                D2D1_COLOR_F spCol = e.accent;
                spCol.a = 0.82f;
                DrawSparkline(gx + 84.0f, rowY + 3.0f, 56.0f, 14.0f, *e.history, spCol, 1.4f);
            }

            D2D1_RECT_F vRect = D2D1::RectF(gx + 102.0f, rowY, gx + lw - 14.0f, rowY + 20.0f);
            DrawTextOutlined(e.value.c_str(), (UINT32)e.value.size(), fmtValue_, vRect, brInk1_, DWRITE_TEXT_ALIGNMENT_TRAILING);

            if (e.percent >= 0.0f) {
                float barX = gx + 23.0f;
                float barW = lw - 37.0f;
                float barY = rowY + 22.0f;
                d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(barX, barY, barX + barW, barY + 3.2f), 1.6f, 1.6f), brTrack_);
                float fillW = barW * std::clamp(e.percent / 100.0f, 0.02f, 1.0f);
                d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(barX, barY, barX + fillW, barY + 3.2f), 1.6f, 1.6f), brAccent_);
            }
            rowY += 30.0f;
        }

        d2dCtx_->SetTransform(prev);
    }

    void DrawCapsuleLayout(float gx, float gy, float gw, float gh, float s,
                           const std::vector<MetricEntry>& entries) {
        if (!brInk1_ || !brInk2_ || !brDiv_ || !brAccent_) return;

        D2D1_MATRIX_3X2_F prev;
        d2dCtx_->GetTransform(&prev);
        d2dCtx_->SetTransform(D2D1::Matrix3x2F::Scale(s, s, D2D1::Point2F(gx, gy)) * prev);

        float lw = gw / s;
        float lh = gh / s;
        int shown = std::min((int)entries.size(), 5);
        float cellW = (lw - 20.0f) / (float)shown;

        for (int i = 0; i < shown; ++i) {
            float cx = gx + 10.0f + i * cellW;
            if (i > 0) {
                d2dCtx_->DrawLine(D2D1::Point2F(cx, gy + 11.0f), D2D1::Point2F(cx, gy + lh - 11.0f), brDiv_, 0.8f);
            }
            brAccent_->SetColor(entries[i].accent);
            d2dCtx_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + 10.0f, gy + 15.0f), 3.0f, 3.0f), brAccent_);

            D2D1_RECT_F lRect = D2D1::RectF(cx + 16.0f, gy + 6.0f, cx + cellW - 4.0f, gy + 23.0f);
            DrawTextOutlined(entries[i].label.c_str(), (UINT32)entries[i].label.size(), fmtTitle_, lRect, brInk2_, DWRITE_TEXT_ALIGNMENT_LEADING);

            D2D1_RECT_F vRect = D2D1::RectF(cx + 6.0f, gy + 22.0f, cx + cellW - 6.0f, gy + 43.0f);
            DrawTextOutlined(entries[i].value.c_str(), (UINT32)entries[i].value.size(), fmtLabel_, vRect, brInk1_, DWRITE_TEXT_ALIGNMENT_CENTER);
        }

        d2dCtx_->SetTransform(prev);
    }

    void DrawArc(float cx, float cy, float r, float startDeg, float sweepDeg, D2D1_COLOR_F col, float strokeW) {
        if (sweepDeg <= 0.5f || !brTemp_) return;
        ID2D1PathGeometry* geo = nullptr;
        d2dFactory_->CreatePathGeometry(&geo);
        if (!geo) return;
        ID2D1GeometrySink* sink = nullptr;
        if (SUCCEEDED(geo->Open(&sink)) && sink) {
            float sRad = startDeg * 0.01745329f;
            float eRad = (startDeg + std::min(sweepDeg, 359.5f)) * 0.01745329f;
            D2D1_POINT_2F p0 = D2D1::Point2F(cx + std::cos(sRad) * r, cy + std::sin(sRad) * r);
            D2D1_POINT_2F p1 = D2D1::Point2F(cx + std::cos(eRad) * r, cy + std::sin(eRad) * r);

            sink->BeginFigure(p0, D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddArc(D2D1::ArcSegment(
                p1, D2D1::SizeF(r, r), 0.0f,
                D2D1_SWEEP_DIRECTION_CLOCKWISE,
                sweepDeg > 180.0f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL
            ));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();
            sink->Release();

            brTemp_->SetColor(col);
            d2dCtx_->DrawGeometry(geo, brTemp_, strokeW, roundStroke_);
        }
        geo->Release();
    }

    void DrawOrbLayout(float gx, float gy, float gw, float gh, float s,
                       const AppConfig& cfg, const MetricsSnapshot& snap,
                       D2D1_COLOR_F trackCol) {
        if (!brInk1_ || !brInk2_) return;

        D2D1_MATRIX_3X2_F prev;
        d2dCtx_->GetTransform(&prev);
        d2dCtx_->SetTransform(D2D1::Matrix3x2F::Scale(s, s, D2D1::Point2F(gx, gy)) * prev);

        float lw = gw / s;
        float lh = gh / s;
        float cx = gx + lw * 0.5f;
        float cy = gy + lh * 0.5f;
        float ringR = std::min(lw, lh) * 0.39f;

        std::wstring title = L"CPU";
        std::wstring mainVal;
        std::wstring subVal = L"↓ " + SystemMetrics::FormatSpeed(snap.netDownBps);
        float pct = snap.cpuPercent;
        D2D1_COLOR_F acc = D2D1::ColorF(0.22f, 0.72f, 1.0f, 0.96f);

        wchar_t buf[32];
        if (cfg.orbMetricIndex == 1) {
            title = L"GPU"; pct = snap.gpuPercent;
            acc = D2D1::ColorF(0.68f, 0.46f, 1.0f, 0.96f);
            swprintf_s(buf, L"%.0f%%", pct); mainVal = buf;
        } else if (cfg.orbMetricIndex == 2) {
            title = L"内存"; pct = snap.ramPercent;
            acc = D2D1::ColorF(0.20f, 0.84f, 0.64f, 0.96f);
            swprintf_s(buf, L"%.0f%%", pct); mainVal = buf;
        } else if (cfg.orbMetricIndex == 3) {
            title = L"下载"; pct = (float)std::clamp(snap.netDownBps / (10.0 * 1024.0 * 1024.0) * 100.0, 5.0, 100.0);
            acc = D2D1::ColorF(0.18f, 0.80f, 0.98f, 0.96f);
            mainVal = SystemMetrics::FormatSpeed(snap.netDownBps);
            subVal = L"↑ " + SystemMetrics::FormatSpeed(snap.netUpBps);
        } else {
            swprintf_s(buf, L"%.0f%%", pct); mainVal = buf;
        }

        DrawArc(cx, cy, ringR, -90.0f, 359.5f, trackCol, 6.0f);
        DrawArc(cx, cy, ringR, -90.0f, std::clamp(pct, 2.0f, 100.0f) * 3.6f, acc, 6.0f);

        DrawTextOutlined(title.c_str(), (UINT32)title.size(), fmtTiny_,
            D2D1::RectF(gx + 10.0f, cy - 31.0f, gx + lw - 10.0f, cy - 14.0f), brInk2_, DWRITE_TEXT_ALIGNMENT_CENTER);

        IDWriteTextFormat* valFmt = (cfg.orbMetricIndex == 3) ? fmtTitle_ : fmtBig_;
        DrawTextOutlined(mainVal.c_str(), (UINT32)mainVal.size(), valFmt,
            D2D1::RectF(gx + 8.0f, cy - 14.0f, gx + lw - 8.0f, cy + 16.0f), brInk1_, DWRITE_TEXT_ALIGNMENT_CENTER);

        DrawTextOutlined(subVal.c_str(), (UINT32)subVal.size(), fmtTiny_,
            D2D1::RectF(gx + 10.0f, cy + 16.0f, gx + lw - 10.0f, cy + 33.0f), brInk2_, DWRITE_TEXT_ALIGNMENT_CENTER);

        d2dCtx_->SetTransform(prev);
    }

    void DrawTileLayout(float gx, float gy, float gw, float gh, float s,
                        const std::vector<MetricEntry>& entries,
                        D2D1_COLOR_F trackCol) {
        if (!brInk1_ || !brInk2_ || !brTrack_ || !brAccent_ || !brTemp_) return;

        D2D1_MATRIX_3X2_F prev;
        d2dCtx_->GetTransform(&prev);
        d2dCtx_->SetTransform(D2D1::Matrix3x2F::Scale(s, s, D2D1::Point2F(gx, gy)) * prev);

        float lw = gw / s;
        float lh = gh / s;
        float pad = 12.0f;
        float cw = (lw - pad * 3.0f) * 0.5f;
        float ch = (lh - pad * 3.0f) * 0.5f;

        D2D1_COLOR_F cellBg = trackCol;
        cellBg.a *= 0.65f;
        brTemp_->SetColor(cellBg);

        int shown = std::min((int)entries.size(), 4);
        for (int i = 0; i < shown; ++i) {
            int col = i % 2;
            int row = i / 2;
            float x = gx + pad + col * (cw + pad);
            float y = gy + pad + row * (ch + pad);

            d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + cw, y + ch), 12.0f, 12.0f), brTemp_);

            brAccent_->SetColor(entries[i].accent);
            d2dCtx_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 11.0f, y + 14.0f), 3.2f, 3.2f), brAccent_);

            DrawTextOutlined(entries[i].label.c_str(), (UINT32)entries[i].label.size(), fmtTitle_,
                D2D1::RectF(x + 18.0f, y + 5.0f, x + cw - 4.0f, y + 23.0f), brInk2_, DWRITE_TEXT_ALIGNMENT_LEADING);

            DrawTextOutlined(entries[i].value.c_str(), (UINT32)entries[i].value.size(), fmtLabel_,
                D2D1::RectF(x + 4.0f, y + 25.0f, x + cw - 4.0f, y + 48.0f), brInk1_, DWRITE_TEXT_ALIGNMENT_CENTER);

            if (entries[i].percent >= 0.0f) {
                float bx = x + 8.0f, bw = cw - 16.0f, by = y + ch - 11.0f;
                d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by, bx + bw, by + 3.5f), 1.7f, 1.7f), brTrack_);
                float fw = bw * std::clamp(entries[i].percent / 100.0f, 0.04f, 1.0f);
                d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by, bx + fw, by + 3.5f), 1.7f, 1.7f), brAccent_);
            }
        }

        d2dCtx_->SetTransform(prev);
    }

    void DrawVerticalLayout(float gx, float gy, float gw, float gh, float s,
                            const std::vector<MetricEntry>& entries) {
        if (!brInk1_ || !brInk2_ || !brTrack_ || !brAccent_) return;

        D2D1_MATRIX_3X2_F prev;
        d2dCtx_->GetTransform(&prev);
        d2dCtx_->SetTransform(D2D1::Matrix3x2F::Scale(s, s, D2D1::Point2F(gx, gy)) * prev);

        float lw = gw / s;
        int shown = std::min((int)entries.size(), 7);
        float y = gy + 14.0f;

        for (int i = 0; i < shown; ++i) {
            const auto& e = entries[i];
            brAccent_->SetColor(e.accent);

            d2dCtx_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(gx + 13.0f, y + 8.0f), 3.0f, 3.0f), brAccent_);
            DrawTextOutlined(e.label.c_str(), (UINT32)e.label.size(), fmtTiny_,
                D2D1::RectF(gx + 18.0f, y, gx + lw - 8.0f, y + 16.0f), brInk2_, DWRITE_TEXT_ALIGNMENT_LEADING);

            DrawTextOutlined(e.value.c_str(), (UINT32)e.value.size(), fmtLabel_,
                D2D1::RectF(gx + 6.0f, y + 14.0f, gx + lw - 6.0f, y + 34.0f), brInk1_, DWRITE_TEXT_ALIGNMENT_CENTER);

            if (e.percent >= 0.0f) {
                float bx = gx + 12.0f, bw = lw - 24.0f, by = y + 35.0f;
                d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by, bx + bw, by + 3.0f), 1.5f, 1.5f), brTrack_);
                float fw = bw * std::clamp(e.percent / 100.0f, 0.04f, 1.0f);
                d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by, bx + fw, by + 3.0f), 1.5f, 1.5f), brAccent_);
            }
            y += 44.0f;
        }

        d2dCtx_->SetTransform(prev);
    }

    void DrawTuckedIndicator(float gx, float gy, float gw, float gh, float dpi, DockEdge edge, D2D1_COLOR_F ink) {
        if (!brTemp_) return;
        D2D1_COLOR_F pillCol = ink;
        pillCol.a = 0.72f;
        brTemp_->SetColor(pillCol);

        float t = 3.5f * dpi;
        if (edge == DockEdge::Left) {
            float x = gx + gw - 7.5f * dpi;
            float h = std::min(gh * 0.42f, 46.0f * dpi);
            d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, gy + (gh - h) * 0.5f, x + t, gy + (gh + h) * 0.5f), t * 0.5f, t * 0.5f), brTemp_);
        } else if (edge == DockEdge::Right) {
            float x = gx + 4.0f * dpi;
            float h = std::min(gh * 0.42f, 46.0f * dpi);
            d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, gy + (gh - h) * 0.5f, x + t, gy + (gh + h) * 0.5f), t * 0.5f, t * 0.5f), brTemp_);
        } else if (edge == DockEdge::Top) {
            float y = gy + gh - 7.5f * dpi;
            float w = std::min(gw * 0.42f, 46.0f * dpi);
            d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(gx + (gw - w) * 0.5f, y, gx + (gw + w) * 0.5f, y + t), t * 0.5f, t * 0.5f), brTemp_);
        }
    }
};
