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
#include <dxgi1_2.h>
#include <vector>
#include <cmath>
#include <algorithm>

// High-performance, zero-stall desktop backdrop capture:
// - Uses DXGI Desktop Duplication directly on the display-owning adapter (iGPU on Optimus laptops)
// - Copies ONLY the tiny widget crop rect when stationary (50x less VRAM bandwidth than full-screen copy)
// - Uses double-buffered 64x64 staging textures with D3D11_MAP_FLAG_DO_NOT_WAIT (zero GPU-CPU pipeline stall!)
// - Strictly rate-limits GDI BitBlt fallback (never stalls dwm.exe if DXGI is temporarily unavailable)
class DesktopCapture {
public:
    DesktopCapture() = default;
    ~DesktopCapture() { Shutdown(); }

    bool Init(ID3D11Device* dev, ID3D11DeviceContext* ctx) {
        dev_ = dev;
        ctx_ = ctx;
        EnsureLumStaging();
        TryInitDxgiForPoint(120, 120);
        return true;
    }

    void Shutdown() {
        ReleaseTarget();
        ReleaseLumStaging();
        ReleaseDxgi();
        if (gdiBmp_) { DeleteObject(gdiBmp_); gdiBmp_ = nullptr; }
        if (gdiDc_) { DeleteDC(gdiDc_); gdiDc_ = nullptr; }
    }

    // Returns true if backdrop texture pixels were updated this call
    bool CaptureRegion(int screenX, int screenY, int width, int height, bool isMoving, bool needLuminance) {
        if (width <= 0 || height <= 0 || !dev_ || !ctx_) return false;
        bool resized = EnsureTarget(width, height);
        bool regionChanged = resized || (screenX != lastX_ || screenY != lastY_ || width != lastW_ || height != lastH_);
        lastX_ = screenX; lastY_ = screenY; lastW_ = width; lastH_ = height;

        ULONGLONG now = GetTickCount64();

        int cx = screenX + width / 2;
        int cy = screenY + height / 2;
        if (dupl_ && (cx < outRect_.left || cx >= outRect_.right || cy < outRect_.top || cy >= outRect_.bottom)) {
            TryInitDxgiForPoint(cx, cy);
        } else if (!dupl_ && (now - lastDxgiRetryTick_ >= 5000)) {
            lastDxgiRetryTick_ = now;
            TryInitDxgiForPoint(cx, cy);
        }

        if (dupl_ && screenX >= outRect_.left && screenY >= outRect_.top &&
            screenX + width <= outRect_.right && screenY + height <= outRect_.bottom) {
            bool updated = false;
            if (CaptureViaDxgi(screenX - outRect_.left, screenY - outRect_.top, width, height,
                               regionChanged, isMoving, needLuminance, now, updated)) {
                return updated;
            }
        }

        // Fallback to GDI only when DXGI cannot cover this region — strictly rate-limited so dwm.exe never stutters!
        ULONGLONG minGdiInterval = isMoving ? 90ULL : 260ULL;
        if (hasValidCrop_ && !resized && (now - lastGdiTick_ < minGdiInterval)) {
            return false;
        }
        lastGdiTick_ = now;
        return CaptureViaGdi(screenX, screenY, width, height, needLuminance, now);
    }

    ID3D11ShaderResourceView* GetSRV() const { return srv_; }
    float GetLuminance() const { return lastLuminance_; }
    bool IsUsingDxgi() const { return dupl_ != nullptr && hasValidDxgiFrame_; }

private:
    static constexpr UINT LUM_SIZE = 64;

    ID3D11Device* dev_ = nullptr;
    ID3D11DeviceContext* ctx_ = nullptr;

    IDXGIOutputDuplication* dupl_ = nullptr;
    ID3D11Texture2D* desktopCache_ = nullptr;
    RECT outRect_ = {0, 0, 0, 0};
    int dxgiFailCount_ = 0;
    bool hasValidDxgiFrame_ = false;
    bool hasDesktopCache_ = false;
    ULONGLONG lastDxgiRetryTick_ = 0;

    ID3D11Texture2D* cropTex_ = nullptr;
    ID3D11ShaderResourceView* srv_ = nullptr;
    int texW_ = 0;
    int texH_ = 0;
    bool hasValidCrop_ = false;

    // Double-buffered tiny 64x64 staging textures for non-blocking async luminance readback
    ID3D11Texture2D* lumStaging_[2] = { nullptr, nullptr };
    bool lumPending_[2] = { false, false };
    int lumWriteIdx_ = 0;
    ULONGLONG lastLumCopyTick_ = 0;

    int lastX_ = -99999, lastY_ = -99999, lastW_ = 0, lastH_ = 0;

    HDC gdiDc_ = nullptr;
    HBITMAP gdiBmp_ = nullptr;
    void* gdiBits_ = nullptr;
    int gdiW_ = 0;
    int gdiH_ = 0;
    ULONGLONG lastGdiTick_ = 0;

    float lastLuminance_ = 0.25f;
    bool hasLumSample_ = false;

    void ReleaseDxgi() {
        if (dupl_) { dupl_->Release(); dupl_ = nullptr; }
        if (desktopCache_) { desktopCache_->Release(); desktopCache_ = nullptr; }
        hasValidDxgiFrame_ = false;
        hasDesktopCache_ = false;
    }

    void ReleaseTarget() {
        if (srv_) { srv_->Release(); srv_ = nullptr; }
        if (cropTex_) { cropTex_->Release(); cropTex_ = nullptr; }
        texW_ = texH_ = 0;
        hasValidCrop_ = false;
    }

    void ReleaseLumStaging() {
        for (int i = 0; i < 2; ++i) {
            if (lumStaging_[i]) { lumStaging_[i]->Release(); lumStaging_[i] = nullptr; }
            lumPending_[i] = false;
        }
    }

    void EnsureLumStaging() {
        if (!dev_ || lumStaging_[0]) return;
        D3D11_TEXTURE2D_DESC sd{};
        sd.Width = LUM_SIZE;
        sd.Height = LUM_SIZE;
        sd.MipLevels = 1;
        sd.ArraySize = 1;
        sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.Usage = D3D11_USAGE_STAGING;
        sd.BindFlags = 0;
        sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        for (int i = 0; i < 2; ++i) {
            dev_->CreateTexture2D(&sd, nullptr, &lumStaging_[i]);
            lumPending_[i] = false;
        }
    }

    void TryInitDxgiForPoint(int ptX, int ptY) {
        ReleaseDxgi();
        if (!dev_) return;

        IDXGIDevice* dxgiDev = nullptr;
        if (FAILED(dev_->QueryInterface(__uuidof(IDXGIDevice), (void**)&dxgiDev))) return;

        IDXGIAdapter* adapter = nullptr;
        if (SUCCEEDED(dxgiDev->GetAdapter(&adapter))) {
            IDXGIOutput* chosen = nullptr;
            DXGI_OUTPUT_DESC chosenDesc{};
            for (UINT i = 0; i < 8; ++i) {
                IDXGIOutput* out = nullptr;
                if (FAILED(adapter->EnumOutputs(i, &out)) || !out) break;
                DXGI_OUTPUT_DESC desc{};
                out->GetDesc(&desc);
                if (desc.AttachedToDesktop) {
                    if (ptX >= desc.DesktopCoordinates.left && ptX < desc.DesktopCoordinates.right &&
                        ptY >= desc.DesktopCoordinates.top && ptY < desc.DesktopCoordinates.bottom) {
                        if (chosen) chosen->Release();
                        chosen = out;
                        chosenDesc = desc;
                        break;
                    }
                    if (!chosen) {
                        chosen = out;
                        chosenDesc = desc;
                        continue;
                    }
                }
                out->Release();
            }

            if (chosen) {
                outRect_ = chosenDesc.DesktopCoordinates;
                IDXGIOutput1* output1 = nullptr;
                if (SUCCEEDED(chosen->QueryInterface(__uuidof(IDXGIOutput1), (void**)&output1))) {
                    HRESULT hr = output1->DuplicateOutput(dev_, &dupl_);
                    if (SUCCEEDED(hr) && dupl_) {
                        D3D11_TEXTURE2D_DESC td{};
                        td.Width = (UINT)std::max(1L, outRect_.right - outRect_.left);
                        td.Height = (UINT)std::max(1L, outRect_.bottom - outRect_.top);
                        td.MipLevels = 1;
                        td.ArraySize = 1;
                        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                        td.SampleDesc.Count = 1;
                        td.Usage = D3D11_USAGE_DEFAULT;
                        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                        dev_->CreateTexture2D(&td, nullptr, &desktopCache_);
                        dxgiFailCount_ = 0;
                        hasValidDxgiFrame_ = false;
                        hasDesktopCache_ = false;
                    }
                    output1->Release();
                }
                chosen->Release();
            }
            adapter->Release();
        }
        dxgiDev->Release();
    }

    bool EnsureTarget(int w, int h) {
        if (texW_ == w && texH_ == h && cropTex_ && srv_) return false;
        ReleaseTarget();
        texW_ = w;
        texH_ = h;

        D3D11_TEXTURE2D_DESC td{};
        td.Width = (UINT)w;
        td.Height = (UINT)h;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (SUCCEEDED(dev_->CreateTexture2D(&td, nullptr, &cropTex_))) {
            dev_->CreateShaderResourceView(cropTex_, nullptr, &srv_);
        }
        return true;
    }

    void PumpAsyncLuminance(int w, int h, ULONGLONG now) {
        if (!cropTex_ || !lumStaging_[0] || !lumStaging_[1]) return;

        // 1. Try non-blocking read of the older staging buffer (ZERO GPU pipeline stall!)
        int readIdx = 1 - lumWriteIdx_;
        if (lumPending_[readIdx]) {
            D3D11_MAPPED_SUBRESOURCE mapped{};
            HRESULT hr = ctx_->Map(lumStaging_[readIdx], 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
            if (SUCCEEDED(hr)) {
                ComputeLuminanceFromBGRA((const BYTE*)mapped.pData, (int)LUM_SIZE, (int)LUM_SIZE, mapped.RowPitch, true);
                ctx_->Unmap(lumStaging_[readIdx], 0);
                lumPending_[readIdx] = false;
            }
        }

        // 2. Schedule a tiny 64x64 GPU copy every ~300ms (or immediately on startup)
        ULONGLONG interval = hasLumSample_ ? 300ULL : 40ULL;
        if (!lumPending_[lumWriteIdx_] && (now - lastLumCopyTick_ >= interval)) {
            UINT copyW = std::min(LUM_SIZE, (UINT)std::max(1, w));
            UINT copyH = std::min(LUM_SIZE, (UINT)std::max(1, h));
            UINT srcX = (UINT)std::max(0, (w - (int)copyW) / 2);
            UINT srcY = (UINT)std::max(0, (h - (int)copyH) / 2);
            D3D11_BOX srcBox{ srcX, srcY, 0, srcX + copyW, srcY + copyH, 1 };
            ctx_->CopySubresourceRegion(lumStaging_[lumWriteIdx_], 0, 0, 0, 0, cropTex_, 0, &srcBox);
            lumPending_[lumWriteIdx_] = true;
            lumWriteIdx_ = 1 - lumWriteIdx_;
            lastLumCopyTick_ = now;
        }
    }

    bool CaptureViaDxgi(int relX, int relY, int w, int h, bool regionChanged, bool isMoving,
                        bool needLuminance, ULONGLONG now, bool& outUpdated) {
        outUpdated = false;
        if (!dupl_ || !desktopCache_ || !cropTex_) return false;

        int monW = (int)(outRect_.right - outRect_.left);
        int monH = (int)(outRect_.bottom - outRect_.top);
        D3D11_BOX box{};
        box.left = (UINT)std::clamp(relX, 0, monW);
        box.top = (UINT)std::clamp(relY, 0, monH);
        box.right = (UINT)std::clamp(relX + w, 0, monW);
        box.bottom = (UINT)std::clamp(relY + h, 0, monH);
        box.front = 0;
        box.back = 1;

        IDXGIResource* res = nullptr;
        DXGI_OUTDUPL_FRAME_INFO info{};
        HRESULT hr = dupl_->AcquireNextFrame(0, &info, &res);

        if (SUCCEEDED(hr) && res) {
            bool hasImageUpdate = (info.LastPresentTime.QuadPart != 0) || !hasValidDxgiFrame_;
            if (hasImageUpdate) {
                ID3D11Texture2D* frameTex = nullptr;
                if (SUCCEEDED(res->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&frameTex))) {
                    // Always copy the tiny crop region directly (fast ~0.3MB vs 16MB full-screen)
                    if (box.right > box.left && box.bottom > box.top) {
                        ctx_->CopySubresourceRegion(cropTex_, 0, 0, 0, 0, frameTex, 0, &box);
                        hasValidCrop_ = true;
                        outUpdated = true;
                    }
                    // Keep full-screen cache updated only when moving or not yet populated (for static-desktop drag)
                    if (isMoving || !hasDesktopCache_) {
                        ctx_->CopyResource(desktopCache_, frameTex);
                        hasDesktopCache_ = true;
                    }
                    frameTex->Release();
                    hasValidDxgiFrame_ = true;
                }
            }
            res->Release();
            dupl_->ReleaseFrame();
            dxgiFailCount_ = 0;

            if (!outUpdated && regionChanged && hasDesktopCache_ && box.right > box.left && box.bottom > box.top) {
                ctx_->CopySubresourceRegion(cropTex_, 0, 0, 0, 0, desktopCache_, 0, &box);
                hasValidCrop_ = true;
                outUpdated = true;
            }
        } else if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
            // Static desktop before first DXGI frame: fall back to rate-limited GDI so we never sample uninitialized black
            if (!hasValidDxgiFrame_) return false;
            if (regionChanged && hasDesktopCache_ && box.right > box.left && box.bottom > box.top) {
                ctx_->CopySubresourceRegion(cropTex_, 0, 0, 0, 0, desktopCache_, 0, &box);
                hasValidCrop_ = true;
                outUpdated = true;
            }
        } else if (hr == DXGI_ERROR_ACCESS_LOST) {
            ReleaseDxgi();
            return false;
        } else {
            if (++dxgiFailCount_ > 10) ReleaseDxgi();
            return false;
        }

        if (needLuminance && hasValidCrop_) {
            PumpAsyncLuminance(w, h, now);
        }
        return true;
    }

    bool CaptureViaGdi(int screenX, int screenY, int w, int h, bool needLuminance, ULONGLONG now) {
        if (!cropTex_) return false;
        if (gdiW_ != w || gdiH_ != h || !gdiBmp_) {
            if (gdiBmp_) { DeleteObject(gdiBmp_); gdiBmp_ = nullptr; }
            if (!gdiDc_) gdiDc_ = CreateCompatibleDC(nullptr);
            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = w;
            bmi.bmiHeader.biHeight = -h;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            gdiBmp_ = CreateDIBSection(gdiDc_, &bmi, DIB_RGB_COLORS, &gdiBits_, nullptr, 0);
            if (!gdiBmp_ || !gdiBits_) return false;
            SelectObject(gdiDc_, gdiBmp_);
            gdiW_ = w;
            gdiH_ = h;
        }

        HDC screenDc = GetDC(nullptr);
        if (!screenDc) return false;
        BitBlt(gdiDc_, 0, 0, w, h, screenDc, screenX, screenY, SRCCOPY);
        ReleaseDC(nullptr, screenDc);

        ctx_->UpdateSubresource(cropTex_, 0, nullptr, gdiBits_, w * 4, 0);
        hasValidCrop_ = true;

        if (needLuminance && (!hasLumSample_ || (now - lastLumCopyTick_ >= 300ULL))) {
            ComputeLuminanceFromBGRA((const BYTE*)gdiBits_, w, h, (UINT)(w * 4), false);
            lastLumCopyTick_ = now;
        }
        return true;
    }

    void ComputeLuminanceFromBGRA(const BYTE* data, int w, int h, UINT pitch, bool fullRegion) {
        if (!data || w <= 4 || h <= 4) return;
        int x0 = fullRegion ? 0 : w / 4;
        int x1 = fullRegion ? w : (w * 3) / 4;
        int y0 = fullRegion ? 0 : h / 4;
        int y1 = fullRegion ? h : (h * 3) / 4;
        int stepX = std::max(1, (x1 - x0) / 8);
        int stepY = std::max(1, (y1 - y0) / 8);

        double sum = 0.0;
        int count = 0;
        for (int y = y0; y < y1; y += stepY) {
            const BYTE* row = data + y * pitch;
            for (int x = x0; x < x1; x += stepX) {
                const BYTE* px = row + x * 4;
                float b = px[0] / 255.0f;
                float g = px[1] / 255.0f;
                float r = px[2] / 255.0f;
                sum += 0.2126 * r + 0.7152 * g + 0.0722 * b;
                count++;
            }
        }
        if (count > 0) {
            lastLuminance_ = (float)std::clamp(sum / count, 0.0, 1.0);
            hasLumSample_ = true;
        }
    }
};
