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
};

struct MetricEntry {
    std::wstring label;
    std::wstring value;
    float percent;
    D2D1_COLOR_F accent;
    const std::vector<float>* history = nullptr;
};

class GlassRenderer {
public:
    static constexpr int PAD_LOGICAL = 34;

    GlassRenderer() = default;
    ~GlassRenderer() { Shutdown(); }

    bool Init(HWND hwnd, int width, int height) {
        hwnd_ = hwnd;
        width_ = std::max(width, 64);
        height_ = std::max(height, 64);

        UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
        HRESULT hr = E_FAIL;
        IDXGIAdapter1* displayAdapter = FindDisplayOwningAdapter();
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

        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)&dwrite_);
        CreateTextFormats();

        if (!CompileShaders()) return false;
        CreateTargets();

        capture_.Init(dev_, ctx_);
        return true;
    }

    void Shutdown() {
        capture_.Shutdown();
        ReleaseTargets();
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
                outH = (int)std::round((38.0f + count * 31.0f + 12.0f) * s);
                break;
            case WidgetShape::Capsule: {
                int shown = std::min(count, 5);
                outW = (int)std::round((24.0f + shown * 88.0f) * s);
                outH = (int)std::round(48.0f * s);
                break;
            }
            case WidgetShape::Orb:
                outW = (int)std::round(120.0f * s);
                outH = (int)std::round(120.0f * s);
                break;
            case WidgetShape::Tile:
                outW = (int)std::round(182.0f * s);
                outH = (int)std::round(168.0f * s);
                break;
            case WidgetShape::VerticalCapsule: {
                int shown = std::min(count, 7);
                outW = (int)std::round(76.0f * s);
                outH = (int)std::round((24.0f + shown * 54.0f) * s);
                break;
            }
        }
    }

    void Render(
        const AppConfig& cfg,
        const MetricsSnapshot& snap,
        const JellyPhysics& phys,
        int winScreenX, int winScreenY,
        int glassW, int glassH,
        float dpi,
        float mouseLocalX, float mouseLocalY,
        float timeSec,
        bool isTucked,
        DockEdge dockEdge
    ) {
        if (!dev_ || !ctx_ || !swapChain_ || !rtv_ || !d2dCtx_) return;

        capture_.CaptureRegion(winScreenX, winScreenY, width_, height_);

        // Fast, accurate adaptive background luminance response
        float targetDark = 1.0f;
        if (cfg.themeMode == ThemeMode::DarkBg) {
            targetDark = 1.0f;
        } else if (cfg.themeMode == ThemeMode::LightBg) {
            targetDark = 0.0f;
        } else {
            float lum = capture_.GetLuminance();
            targetDark = (lum < 0.46f) ? 1.0f : (lum > 0.56f ? 0.0f : (0.56f - lum) / 0.10f);
        }
        if (firstFrame_) {
            smoothDark_ = targetDark;
            firstFrame_ = false;
        } else {
            smoothDark_ += (targetDark - smoothDark_) * 0.16f;
        }

        float radius = 24.0f * cfg.scale * dpi;
        if (cfg.shape == WidgetShape::Capsule) {
            radius = glassH * 0.5f;
        } else if (cfg.shape == WidgetShape::VerticalCapsule) {
            radius = glassW * 0.5f;
        } else if (cfg.shape == WidgetShape::Orb) {
            radius = std::min(glassW, glassH) * 0.5f;
        } else if (cfg.shape == WidgetShape::Tile) {
            radius = 30.0f * cfg.scale * dpi;
        }

        // Pass 1: Liquid Glass HLSL Shader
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

        ctx_->UpdateSubresource(cbuffer_, 0, nullptr, &cb, 0, 0);

        ID3D11ShaderResourceView* srv = capture_.GetSRV();
        // Reset D3D11 pipeline state that Direct2D EndDraw() may have modified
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

        // Pass 2: Direct2D crisp adaptive typography & trendy gauges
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

        EnsureTextFormats(cfg.fontScale);

        // Crisp high-contrast ink with hysteresis (NEVER produces flat grey text on mid-tone backgrounds!)
        if (cfg.themeMode == ThemeMode::DarkBg) {
            inkIsLight_ = true;
        } else if (cfg.themeMode == ThemeMode::LightBg) {
            inkIsLight_ = false;
        } else {
            if (inkIsLight_ && smoothDark_ < 0.42f) inkIsLight_ = false;
            else if (!inkIsLight_ && smoothDark_ > 0.58f) inkIsLight_ = true;
        }
        D2D1_COLOR_F inkPrimary   = inkIsLight_ ? D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f)    : D2D1::ColorF(0.04f, 0.06f, 0.11f, 1.0f);
        D2D1_COLOR_F inkSecondary = inkIsLight_ ? D2D1::ColorF(0.90f, 0.94f, 1.0f, 0.96f) : D2D1::ColorF(0.12f, 0.16f, 0.24f, 0.96f);
        D2D1_COLOR_F outlineCol   = inkIsLight_ ? D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.88f)   : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.90f);
        D2D1_COLOR_F trackColor   = LerpColor(D2D1::ColorF(0.06f, 0.10f, 0.18f, 0.16f), D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.20f), smoothDark_);
        D2D1_COLOR_F divColor     = LerpColor(D2D1::ColorF(0.08f, 0.12f, 0.20f, 0.16f), D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.22f), smoothDark_);

        outlineEnabled_ = cfg.textOutline;
        outlineBrushCol_ = outlineCol;

        auto entries = BuildEntries(cfg, snap);

        if (isTucked && phys.hideProgress > 0.75f) {
            DrawTuckedIndicator(gx, gy, (float)glassW, (float)glassH, dpi, dockEdge, inkPrimary);
        } else {
            switch (cfg.shape) {
                case WidgetShape::Card:
                    DrawCardLayout(gx, gy, (float)glassW, (float)glassH, cfg.scale * dpi, entries, inkPrimary, inkSecondary, trackColor, divColor, phys.hover);
                    break;
                case WidgetShape::Capsule:
                    DrawCapsuleLayout(gx, gy, (float)glassW, (float)glassH, cfg.scale * dpi, entries, inkPrimary, inkSecondary, divColor);
                    break;
                case WidgetShape::Orb:
                    DrawOrbLayout(gx, gy, (float)glassW, (float)glassH, cfg.scale * dpi, cfg, snap, inkPrimary, inkSecondary, trackColor);
                    break;
                case WidgetShape::Tile:
                    DrawTileLayout(gx, gy, (float)glassW, (float)glassH, cfg.scale * dpi, entries, inkPrimary, inkSecondary, trackColor);
                    break;
                case WidgetShape::VerticalCapsule:
                    DrawVerticalCapsuleLayout(gx, gy, (float)glassW, (float)glassH, cfg.scale * dpi, entries, inkPrimary, inkSecondary, trackColor, divColor);
                    break;
            }
        }

        d2dCtx_->SetTransform(D2D1::Matrix3x2F::Identity());
        d2dCtx_->EndDraw();

        swapChain_->Present(cfg.renderFps <= 0 ? 1 : 0, 0);
        dcompDev_->Commit();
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

    IDWriteFactory* dwrite_ = nullptr;
    IDWriteTextFormat* fmtTitle_ = nullptr;
    IDWriteTextFormat* fmtLabel_ = nullptr;
    IDWriteTextFormat* fmtValue_ = nullptr;
    IDWriteTextFormat* fmtBig_ = nullptr;
    IDWriteTextFormat* fmtTiny_ = nullptr;

    DesktopCapture capture_;
    float smoothDark_ = 1.0f;
    bool firstFrame_ = true;
    bool inkIsLight_ = true;
    float lastFontScale_ = -1.0f;
    bool outlineEnabled_ = true;
    D2D1_COLOR_F outlineBrushCol_ = D2D1::ColorF(0, 0, 0, 0.85f);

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

    // Crisp 8-direction outline text renderer (黑字包白边 / 白字包黑边)
    void DrawOutlinedText(const std::wstring& txt, IDWriteTextFormat* fmt, const D2D1_RECT_F& rect, ID2D1Brush* fgBrush) {
        if (outlineEnabled_) {
            ID2D1SolidColorBrush* outBr = nullptr;
            d2dCtx_->CreateSolidColorBrush(outlineBrushCol_, &outBr);
            if (outBr) {
                static const float offs[8][2] = {
                    {-1.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {0.0f, 1.0f},
                    {-0.85f, -0.85f}, {0.85f, -0.85f}, {-0.85f, 0.85f}, {0.85f, 0.85f}
                };
                for (int i = 0; i < 8; ++i) {
                    D2D1_RECT_F r = D2D1::RectF(rect.left + offs[i][0], rect.top + offs[i][1],
                                                rect.right + offs[i][0], rect.bottom + offs[i][1]);
                    d2dCtx_->DrawTextW(txt.c_str(), (UINT32)txt.size(), fmt, r, outBr);
                }
                outBr->Release();
            }
        }
        d2dCtx_->DrawTextW(txt.c_str(), (UINT32)txt.size(), fmt, rect, fgBrush);
    }

    void EnsureTextFormats(float fontScale) {
        float fs = std::clamp(fontScale, 0.70f, 1.60f);
        if (std::fabs(fs - lastFontScale_) < 0.005f && fmtLabel_) return;
        SafeRelease(fmtTitle_); SafeRelease(fmtLabel_); SafeRelease(fmtValue_); SafeRelease(fmtBig_); SafeRelease(fmtTiny_);
        CreateTextFormats(fs);
    }

    void CreateTextFormats(float fs = 1.0f) {
        lastFontScale_ = fs;
        auto makeFmt = [&](float size, DWRITE_FONT_WEIGHT w, IDWriteTextFormat** out, DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING) {
            dwrite_->CreateTextFormat(L"Microsoft YaHei UI", nullptr, w, DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL, size * fs, L"zh-CN", out);
            if (*out) {
                (*out)->SetTextAlignment(align);
                (*out)->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                (*out)->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            }
        };
        makeFmt(11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, &fmtTitle_);
        makeFmt(12.2f, DWRITE_FONT_WEIGHT_SEMI_BOLD, &fmtLabel_);
        makeFmt(13.2f, DWRITE_FONT_WEIGHT_BOLD, &fmtValue_, DWRITE_TEXT_ALIGNMENT_TRAILING);
        makeFmt(24.0f, DWRITE_FONT_WEIGHT_BOLD, &fmtBig_, DWRITE_TEXT_ALIGNMENT_CENTER);
        makeFmt(10.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, &fmtTiny_, DWRITE_TEXT_ALIGNMENT_CENTER);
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
        wchar_t buf[64];

        if (cfg.showCpu) {
            swprintf_s(buf, L"%.0f%%", snap.cpuPercent);
            list.push_back({ L"CPU", buf, snap.cpuPercent, D2D1::ColorF(0.24f, 0.66f, 1.0f, 0.98f), &snap.cpuHistory });
        }
        if (cfg.showGpu) {
            swprintf_s(buf, L"%.0f%%", snap.gpuPercent);
            list.push_back({ L"GPU", buf, snap.gpuPercent, D2D1::ColorF(0.72f, 0.44f, 1.0f, 0.98f), &snap.gpuHistory });
        }
        if (cfg.showRam) {
            swprintf_s(buf, L"%.0f%%", snap.ramPercent);
            list.push_back({ L"内存", buf, snap.ramPercent, D2D1::ColorF(0.18f, 0.85f, 0.65f, 0.98f), nullptr });
        }
        if (cfg.showNetDown) {
            list.push_back({ L"下载 ↓", SystemMetrics::FormatSpeed(snap.netDownBps), -1.0f, D2D1::ColorF(0.15f, 0.82f, 0.98f, 0.98f), &snap.netHistory });
        }
        if (cfg.showNetUp) {
            list.push_back({ L"上传 ↑", SystemMetrics::FormatSpeed(snap.netUpBps), -1.0f, D2D1::ColorF(1.0f, 0.65f, 0.25f, 0.98f), nullptr });
        }
        if (cfg.showDisk) {
            swprintf_s(buf, L"%.0f%%", snap.diskPercent);
            list.push_back({ L"磁盘", buf, snap.diskPercent, D2D1::ColorF(0.98f, 0.45f, 0.56f, 0.98f), nullptr });
        }
        if (cfg.showBattery && snap.batteryPercent >= 0) {
            swprintf_s(buf, L"%d%%%s", snap.batteryPercent, snap.batteryCharging ? L" ⚡" : L"");
            list.push_back({ L"电量", buf, (float)snap.batteryPercent, D2D1::ColorF(0.32f, 0.90f, 0.45f, 0.98f), nullptr });
        }
        if (cfg.showPing) {
            if (snap.pingMs >= 0) swprintf_s(buf, L"%d ms", snap.pingMs);
            else swprintf_s(buf, L"超时");
            list.push_back({ L"延迟", buf, -1.0f, D2D1::ColorF(1.0f, 0.80f, 0.22f, 0.98f), nullptr });
        }
        if (cfg.showClock) {
            list.push_back({ L"时间", snap.clockStr, -1.0f, D2D1::ColorF(0.55f, 0.75f, 1.0f, 0.98f), nullptr });
        }
        for (const auto& cv : snap.customValues) {
            std::wstring v = cv.value + (cv.unit.empty() ? L"" : L" " + cv.unit);
            list.push_back({ cv.name, v, -1.0f, D2D1::ColorF(0.96f, 0.52f, 0.88f, 0.98f), nullptr });
        }
        if (list.empty()) {
            swprintf_s(buf, L"%.0f%%", snap.cpuPercent);
            list.push_back({ L"CPU", buf, snap.cpuPercent, D2D1::ColorF(0.24f, 0.66f, 1.0f, 0.98f), &snap.cpuHistory });
        }
        return list;
    }

    void DrawSparkline(float x, float y, float w, float h, const std::vector<float>& hist, D2D1_COLOR_F col, float strokeW) {
        if (hist.size() < 2) return;
        ID2D1SolidColorBrush* br = nullptr;
        d2dCtx_->CreateSolidColorBrush(col, &br);
        if (!br) return;
        float step = w / (float)(hist.size() - 1);
        for (size_t i = 1; i < hist.size(); ++i) {
            float x0 = x + (i - 1) * step;
            float y0 = y + h * (1.0f - std::clamp(hist[i - 1], 0.0f, 1.0f));
            float x1 = x + i * step;
            float y1 = y + h * (1.0f - std::clamp(hist[i], 0.0f, 1.0f));
            d2dCtx_->DrawLine(D2D1::Point2F(x0, y0), D2D1::Point2F(x1, y1), br, strokeW);
        }
        br->Release();
    }

    void DrawCardLayout(float gx, float gy, float gw, float gh, float s,
                        const std::vector<MetricEntry>& entries,
                        D2D1_COLOR_F ink1, D2D1_COLOR_F ink2, D2D1_COLOR_F trackCol, D2D1_COLOR_F divCol, float hover) {
        ID2D1SolidColorBrush* bInk1 = nullptr;
        ID2D1SolidColorBrush* bInk2 = nullptr;
        ID2D1SolidColorBrush* bTrack = nullptr;
        ID2D1SolidColorBrush* bDiv = nullptr;
        d2dCtx_->CreateSolidColorBrush(ink1, &bInk1);
        d2dCtx_->CreateSolidColorBrush(ink2, &bInk2);
        d2dCtx_->CreateSolidColorBrush(trackCol, &bTrack);
        d2dCtx_->CreateSolidColorBrush(divCol, &bDiv);

        D2D1_MATRIX_3X2_F prev;
        d2dCtx_->GetTransform(&prev);
        d2dCtx_->SetTransform(D2D1::Matrix3x2F::Scale(s, s, D2D1::Point2F(gx, gy)) * prev);

        float lw = gw / s;
        float lh = gh / s;

        // Trendy pill badge header
        ID2D1SolidColorBrush* bDot = nullptr;
        d2dCtx_->CreateSolidColorBrush(D2D1::ColorF(0.26f, 0.78f, 1.0f, 0.96f), &bDot);
        d2dCtx_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(gx + 17.0f, gy + 18.0f), 3.8f, 3.8f), bDot);
        bDot->Release();

        DrawOutlinedText(L"iLyk Glass", fmtTitle_, D2D1::RectF(gx + 26.0f, gy + 7.0f, gx + lw - 14.0f, gy + 29.0f), bInk2);

        if (hover > 0.05f) {
            D2D1_COLOR_F gripCol = ink2;
            gripCol.a *= hover * 0.78f;
            ID2D1SolidColorBrush* bGrip = nullptr;
            d2dCtx_->CreateSolidColorBrush(gripCol, &bGrip);
            d2dCtx_->DrawLine(D2D1::Point2F(gx + lw - 15.0f, gy + lh - 6.0f), D2D1::Point2F(gx + lw - 6.0f, gy + lh - 15.0f), bGrip, 1.5f);
            d2dCtx_->DrawLine(D2D1::Point2F(gx + lw - 10.0f, gy + lh - 6.0f), D2D1::Point2F(gx + lw - 6.0f, gy + lh - 10.0f), bGrip, 1.5f);
            bGrip->Release();
        }

        d2dCtx_->DrawLine(D2D1::Point2F(gx + 14.0f, gy + 32.0f), D2D1::Point2F(gx + lw - 14.0f, gy + 32.0f), bDiv, 0.9f);

        float rowY = gy + 38.0f;
        for (const auto& e : entries) {
            ID2D1SolidColorBrush* bAcc = nullptr;
            d2dCtx_->CreateSolidColorBrush(e.accent, &bAcc);

            d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(gx + 14.0f, rowY + 5.0f, gx + 17.8f, rowY + 18.0f), 1.9f, 1.9f), bAcc);

            DrawOutlinedText(e.label, fmtLabel_, D2D1::RectF(gx + 24.0f, rowY, gx + 96.0f, rowY + 21.0f), bInk2);

            if (e.history && !e.history->empty()) {
                D2D1_COLOR_F spCol = e.accent;
                spCol.a = 0.85f;
                DrawSparkline(gx + 84.0f, rowY + 3.0f, 56.0f, 14.0f, *e.history, spCol, 1.5f);
            }

            DrawOutlinedText(e.value, fmtValue_, D2D1::RectF(gx + 102.0f, rowY, gx + lw - 14.0f, rowY + 21.0f), bInk1);

            if (e.percent >= 0.0f) {
                float barX = gx + 24.0f;
                float barW = lw - 38.0f;
                float barY = rowY + 23.0f;
                d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(barX, barY, barX + barW, barY + 3.6f), 1.8f, 1.8f), bTrack);
                float fillW = barW * std::clamp(e.percent / 100.0f, 0.02f, 1.0f);
                d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(barX, barY, barX + fillW, barY + 3.6f), 1.8f, 1.8f), bAcc);
            }

            bAcc->Release();
            rowY += 31.0f;
        }

        d2dCtx_->SetTransform(prev);
        bInk1->Release(); bInk2->Release(); bTrack->Release(); bDiv->Release();
    }

    void DrawCapsuleLayout(float gx, float gy, float gw, float gh, float s,
                           const std::vector<MetricEntry>& entries,
                           D2D1_COLOR_F ink1, D2D1_COLOR_F ink2, D2D1_COLOR_F divCol) {
        ID2D1SolidColorBrush* bInk1 = nullptr;
        ID2D1SolidColorBrush* bInk2 = nullptr;
        ID2D1SolidColorBrush* bDiv = nullptr;
        d2dCtx_->CreateSolidColorBrush(ink1, &bInk1);
        d2dCtx_->CreateSolidColorBrush(ink2, &bInk2);
        d2dCtx_->CreateSolidColorBrush(divCol, &bDiv);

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
                d2dCtx_->DrawLine(D2D1::Point2F(cx, gy + 11.0f), D2D1::Point2F(cx, gy + lh - 11.0f), bDiv, 0.9f);
            }
            ID2D1SolidColorBrush* bAcc = nullptr;
            d2dCtx_->CreateSolidColorBrush(entries[i].accent, &bAcc);
            d2dCtx_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + 10.0f, gy + 14.5f), 3.2f, 3.2f), bAcc);
            bAcc->Release();

            DrawOutlinedText(entries[i].label, fmtTitle_, D2D1::RectF(cx + 16.0f, gy + 6.0f, cx + cellW - 4.0f, gy + 22.0f), bInk2);

            fmtLabel_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            DrawOutlinedText(entries[i].value, fmtLabel_, D2D1::RectF(cx + 4.0f, gy + 21.0f, cx + cellW - 4.0f, gy + 41.0f), bInk1);
            fmtLabel_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        }

        d2dCtx_->SetTransform(prev);
        bInk1->Release(); bInk2->Release(); bDiv->Release();
    }

    void DrawArc(float cx, float cy, float r, float startDeg, float sweepDeg, D2D1_COLOR_F col, float strokeW) {
        if (sweepDeg <= 0.5f) return;
        ID2D1PathGeometry* geo = nullptr;
        d2dFactory_->CreatePathGeometry(&geo);
        if (!geo) return;
        ID2D1GeometrySink* sink = nullptr;
        geo->Open(&sink);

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

        ID2D1SolidColorBrush* br = nullptr;
        d2dCtx_->CreateSolidColorBrush(col, &br);
        ID2D1StrokeStyle* st = nullptr;
        D2D1_STROKE_STYLE_PROPERTIES sp = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND);
        d2dFactory_->CreateStrokeStyle(&sp, nullptr, 0, &st);

        d2dCtx_->DrawGeometry(geo, br, strokeW, st);

        SafeRelease(st);
        SafeRelease(br);
        SafeRelease(geo);
    }

    void DrawOrbLayout(float gx, float gy, float gw, float gh, float s,
                       const AppConfig& cfg, const MetricsSnapshot& snap,
                       D2D1_COLOR_F ink1, D2D1_COLOR_F ink2, D2D1_COLOR_F trackCol) {
        ID2D1SolidColorBrush* bInk1 = nullptr;
        ID2D1SolidColorBrush* bInk2 = nullptr;
        d2dCtx_->CreateSolidColorBrush(ink1, &bInk1);
        d2dCtx_->CreateSolidColorBrush(ink2, &bInk2);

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
        D2D1_COLOR_F acc = D2D1::ColorF(0.24f, 0.68f, 1.0f, 0.98f);

        wchar_t buf[32];
        if (cfg.orbMetricIndex == 1) {
            title = L"GPU"; pct = snap.gpuPercent;
            acc = D2D1::ColorF(0.72f, 0.44f, 1.0f, 0.98f);
            swprintf_s(buf, L"%.0f%%", pct); mainVal = buf;
        } else if (cfg.orbMetricIndex == 2) {
            title = L"内存"; pct = snap.ramPercent;
            acc = D2D1::ColorF(0.18f, 0.85f, 0.65f, 0.98f);
            swprintf_s(buf, L"%.0f%%", pct); mainVal = buf;
        } else if (cfg.orbMetricIndex == 3) {
            title = L"下载"; pct = (float)std::clamp(snap.netDownBps / (10.0 * 1024.0 * 1024.0) * 100.0, 5.0, 100.0);
            acc = D2D1::ColorF(0.15f, 0.82f, 0.98f, 0.98f);
            mainVal = SystemMetrics::FormatSpeed(snap.netDownBps);
            subVal = L"↑ " + SystemMetrics::FormatSpeed(snap.netUpBps);
        } else {
            swprintf_s(buf, L"%.0f%%", pct); mainVal = buf;
        }

        DrawArc(cx, cy, ringR, -90.0f, 359.5f, trackCol, 6.2f);
        DrawArc(cx, cy, ringR, -90.0f, std::clamp(pct, 2.0f, 100.0f) * 3.6f, acc, 6.2f);

        DrawOutlinedText(title, fmtTiny_, D2D1::RectF(gx + 10.0f, cy - 31.0f, gx + lw - 10.0f, cy - 15.0f), bInk2);

        IDWriteTextFormat* valFmt = (cfg.orbMetricIndex == 3) ? fmtTitle_ : fmtBig_;
        valFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        DrawOutlinedText(mainVal, valFmt, D2D1::RectF(gx + 8.0f, cy - 14.0f, gx + lw - 8.0f, cy + 16.0f), bInk1);
        if (valFmt == fmtTitle_) fmtTitle_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

        DrawOutlinedText(subVal, fmtTiny_, D2D1::RectF(gx + 10.0f, cy + 17.0f, gx + lw - 10.0f, cy + 33.0f), bInk2);

        d2dCtx_->SetTransform(prev);
        bInk1->Release(); bInk2->Release();
    }

    void DrawTileLayout(float gx, float gy, float gw, float gh, float s,
                        const std::vector<MetricEntry>& entries,
                        D2D1_COLOR_F ink1, D2D1_COLOR_F ink2, D2D1_COLOR_F trackCol) {
        ID2D1SolidColorBrush* bInk1 = nullptr;
        ID2D1SolidColorBrush* bInk2 = nullptr;
        ID2D1SolidColorBrush* bTrack = nullptr;
        d2dCtx_->CreateSolidColorBrush(ink1, &bInk1);
        d2dCtx_->CreateSolidColorBrush(ink2, &bInk2);
        d2dCtx_->CreateSolidColorBrush(trackCol, &bTrack);

        D2D1_MATRIX_3X2_F prev;
        d2dCtx_->GetTransform(&prev);
        d2dCtx_->SetTransform(D2D1::Matrix3x2F::Scale(s, s, D2D1::Point2F(gx, gy)) * prev);

        float lw = gw / s;
        float lh = gh / s;
        float pad = 12.0f;
        float cw = (lw - pad * 3.0f) * 0.5f;
        float ch = (lh - pad * 3.0f) * 0.5f;

        int shown = std::min((int)entries.size(), 4);
        for (int i = 0; i < shown; ++i) {
            int col = i % 2;
            int row = i / 2;
            float x = gx + pad + col * (cw + pad);
            float y = gy + pad + row * (ch + pad);

            D2D1_COLOR_F cellBg = trackCol;
            cellBg.a *= 0.70f;
            ID2D1SolidColorBrush* bCell = nullptr;
            d2dCtx_->CreateSolidColorBrush(cellBg, &bCell);
            d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + cw, y + ch), 13.0f, 13.0f), bCell);
            bCell->Release();

            ID2D1SolidColorBrush* bAcc = nullptr;
            d2dCtx_->CreateSolidColorBrush(entries[i].accent, &bAcc);
            d2dCtx_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 11.0f, y + 14.0f), 3.4f, 3.4f), bAcc);

            DrawOutlinedText(entries[i].label, fmtTitle_, D2D1::RectF(x + 18.0f, y + 5.0f, x + cw - 4.0f, y + 23.0f), bInk2);

            fmtLabel_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            DrawOutlinedText(entries[i].value, fmtLabel_, D2D1::RectF(x + 4.0f, y + 25.0f, x + cw - 4.0f, y + 48.0f), bInk1);
            fmtLabel_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

            if (entries[i].percent >= 0.0f) {
                float bx = x + 8.0f, bw = cw - 16.0f, by = y + ch - 11.0f;
                d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by, bx + bw, by + 3.6f), 1.8f, 1.8f), bTrack);
                float fw = bw * std::clamp(entries[i].percent / 100.0f, 0.04f, 1.0f);
                d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by, bx + fw, by + 3.6f), 1.8f, 1.8f), bAcc);
            }
            bAcc->Release();
        }

        d2dCtx_->SetTransform(prev);
        bInk1->Release(); bInk2->Release(); bTrack->Release();
    }

    void DrawVerticalCapsuleLayout(float gx, float gy, float gw, float gh, float s,
                                   const std::vector<MetricEntry>& entries,
                                   D2D1_COLOR_F ink1, D2D1_COLOR_F ink2, D2D1_COLOR_F trackCol, D2D1_COLOR_F divCol) {
        ID2D1SolidColorBrush *bInk1 = nullptr, *bInk2 = nullptr, *bTrack = nullptr, *bDiv = nullptr;
        d2dCtx_->CreateSolidColorBrush(ink1, &bInk1);
        d2dCtx_->CreateSolidColorBrush(ink2, &bInk2);
        d2dCtx_->CreateSolidColorBrush(trackCol, &bTrack);
        d2dCtx_->CreateSolidColorBrush(divCol, &bDiv);

        D2D1_MATRIX_3X2_F prev;
        d2dCtx_->GetTransform(&prev);
        d2dCtx_->SetTransform(D2D1::Matrix3x2F::Scale(s, s, D2D1::Point2F(gx, gy)) * prev);

        float lw = gw / s;
        float lh = gh / s;
        int shown = std::min((int)entries.size(), 7);
        float cellH = (lh - 20.0f) / (float)std::max(1, shown);

        for (int i = 0; i < shown; ++i) {
            const auto& e = entries[i];
            float cy = gy + 10.0f + i * cellH;
            if (i > 0) {
                d2dCtx_->DrawLine(D2D1::Point2F(gx + 16.0f, cy), D2D1::Point2F(gx + lw - 16.0f, cy), bDiv, 0.8f);
            }

            ID2D1SolidColorBrush* bAcc = nullptr;
            d2dCtx_->CreateSolidColorBrush(e.accent, &bAcc);

            // Accent dot + short label centered on top row
            d2dCtx_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(gx + lw * 0.5f, cy + 9.0f), 2.8f, 2.8f), bAcc);
            DrawOutlinedText(e.label, fmtTiny_,
                D2D1::RectF(gx + 4.0f, cy + 12.0f, gx + lw - 4.0f, cy + 26.0f), bInk2);

            // Main metric value
            fmtLabel_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            DrawOutlinedText(e.value, fmtLabel_,
                D2D1::RectF(gx + 2.0f, cy + 24.0f, gx + lw - 2.0f, cy + 44.0f), bInk1);
            fmtLabel_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

            // Tiny progress bar for percentage metrics
            if (e.percent >= 0.0f) {
                float bx = gx + 14.0f, bw = lw - 28.0f, by = cy + 45.0f;
                d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by, bx + bw, by + 3.0f), 1.5f, 1.5f), bTrack);
                float fw = bw * std::clamp(e.percent / 100.0f, 0.04f, 1.0f);
                d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx, by, bx + fw, by + 3.0f), 1.5f, 1.5f), bAcc);
            }

            bAcc->Release();
        }

        d2dCtx_->SetTransform(prev);
        bInk1->Release(); bInk2->Release(); bTrack->Release(); bDiv->Release();
    }

    void DrawTuckedIndicator(float gx, float gy, float gw, float gh, float dpi, DockEdge edge, D2D1_COLOR_F ink) {
        ID2D1SolidColorBrush* br = nullptr;
        ink.a = 0.85f;
        d2dCtx_->CreateSolidColorBrush(ink, &br);
        if (!br) return;
        float barW = 3.8f * dpi;
        float barL = 34.0f * dpi;
        if (edge == DockEdge::Left) {
            float x = gx + gw - 7.0f * dpi;
            float y = gy + (gh - barL) * 0.5f;
            d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + barW, y + barL), barW * 0.5f, barW * 0.5f), br);
        } else if (edge == DockEdge::Right) {
            float x = gx + 4.0f * dpi;
            float y = gy + (gh - barL) * 0.5f;
            d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + barW, y + barL), barW * 0.5f, barW * 0.5f), br);
        } else if (edge == DockEdge::Top) {
            float x = gx + (gw - barL) * 0.5f;
            float y = gy + gh - 7.0f * dpi;
            d2dCtx_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + barL, y + barW), barW * 0.5f, barW * 0.5f), br);
        }
        br->Release();
    }
};
