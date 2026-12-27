#pragma once
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <vector>
#include <cmath>
#include <algorithm>

class DesktopCapture {
public:
    DesktopCapture() = default;
    ~DesktopCapture() { Shutdown(); }

    bool Init(ID3D11Device* dev, ID3D11DeviceContext* ctx) {
        dev_ = dev;
        ctx_ = ctx;
        TryInitDxgiForPoint(120, 120);
        return true;
    }

    void Shutdown() {
        ReleaseTarget();
        ReleaseDxgi();
        if (gdiBmp_) { DeleteObject(gdiBmp_); gdiBmp_ = nullptr; }
        if (gdiDc_) { DeleteDC(gdiDc_); gdiDc_ = nullptr; }
    }

    bool CaptureRegion(int screenX, int screenY, int width, int height) {
        if (width <= 0 || height <= 0 || !dev_ || !ctx_) return false;
        EnsureTarget(width, height);

        int cx = screenX + width / 2;
        int cy = screenY + height / 2;
        if (dupl_ && (cx < outRect_.left || cx >= outRect_.right || cy < outRect_.top || cy >= outRect_.bottom)) {
            TryInitDxgiForPoint(cx, cy);
        }

        if (dupl_ && screenX >= outRect_.left && screenY >= outRect_.top &&
            screenX + width <= outRect_.right && screenY + height <= outRect_.bottom) {
            if (CaptureViaDxgi(screenX - outRect_.left, screenY - outRect_.top, width, height)) {
                return true;
            }
        }
        return CaptureViaGdi(screenX, screenY, width, height);
    }

    ID3D11ShaderResourceView* GetSRV() const { return srv_; }
    float GetLuminance() const { return lastLuminance_; }

private:
    ID3D11Device* dev_ = nullptr;
    ID3D11DeviceContext* ctx_ = nullptr;

    IDXGIOutputDuplication* dupl_ = nullptr;
    ID3D11Texture2D* desktopCache_ = nullptr;
    RECT outRect_ = {0, 0, 0, 0};
    int dxgiFailCount_ = 0;
    bool hasValidDxgiFrame_ = false;

    ID3D11Texture2D* cropTex_ = nullptr;
    ID3D11ShaderResourceView* srv_ = nullptr;
    ID3D11Texture2D* lumStaging_ = nullptr;
    int texW_ = 0;
    int texH_ = 0;

    HDC gdiDc_ = nullptr;
    HBITMAP gdiBmp_ = nullptr;
    void* gdiBits_ = nullptr;
    int gdiW_ = 0;
    int gdiH_ = 0;

    float lastLuminance_ = 0.25f;
    bool hasLumSample_ = false;
    int frameCounter_ = 0;

    void ReleaseDxgi() {
        if (dupl_) { dupl_->Release(); dupl_ = nullptr; }
        if (desktopCache_) { desktopCache_->Release(); desktopCache_ = nullptr; }
        hasValidDxgiFrame_ = false;
    }

    void ReleaseTarget() {
        if (srv_) { srv_->Release(); srv_ = nullptr; }
        if (cropTex_) { cropTex_->Release(); cropTex_ = nullptr; }
        if (lumStaging_) { lumStaging_->Release(); lumStaging_ = nullptr; }
        texW_ = texH_ = 0;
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
                    }
                    output1->Release();
                }
                chosen->Release();
            }
            adapter->Release();
        }
        dxgiDev->Release();
    }

    void EnsureTarget(int w, int h) {
        if (texW_ == w && texH_ == h && cropTex_ && srv_) return;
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

        D3D11_TEXTURE2D_DESC sd = td;
        sd.Usage = D3D11_USAGE_STAGING;
        sd.BindFlags = 0;
        sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        dev_->CreateTexture2D(&sd, nullptr, &lumStaging_);
    }

    bool CaptureViaDxgi(int relX, int relY, int w, int h) {
        if (!dupl_ || !desktopCache_ || !cropTex_) return false;

        IDXGIResource* res = nullptr;
        DXGI_OUTDUPL_FRAME_INFO info{};
        HRESULT hr = dupl_->AcquireNextFrame(0, &info, &res);
        if (SUCCEEDED(hr) && res) {
            ID3D11Texture2D* frameTex = nullptr;
            if (SUCCEEDED(res->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&frameTex))) {
                ctx_->CopyResource(desktopCache_, frameTex);
                frameTex->Release();
                hasValidDxgiFrame_ = true;
            }
            res->Release();
            dupl_->ReleaseFrame();
            dxgiFailCount_ = 0;
        } else if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
            // Static desktop before first frame: fall back to GDI so we never sample uninitialized black!
            if (!hasValidDxgiFrame_) return false;
        } else if (hr == DXGI_ERROR_ACCESS_LOST) {
            ReleaseDxgi();
            return false;
        } else {
            if (++dxgiFailCount_ > 10) ReleaseDxgi();
            return false;
        }

        D3D11_BOX box{};
        box.left = (UINT)std::max(0, relX);
        box.top = (UINT)std::max(0, relY);
        box.right = (UINT)std::min((int)(outRect_.right - outRect_.left), relX + w);
        box.bottom = (UINT)std::min((int)(outRect_.bottom - outRect_.top), relY + h);
        box.front = 0;
        box.back = 1;
        if (box.right > box.left && box.bottom > box.top) {
            ctx_->CopySubresourceRegion(cropTex_, 0, 0, 0, 0, desktopCache_, 0, &box);
        }

        if ((!hasLumSample_ || (++frameCounter_ % 4) == 0) && lumStaging_) {
            ctx_->CopyResource(lumStaging_, cropTex_);
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (SUCCEEDED(ctx_->Map(lumStaging_, 0, D3D11_MAP_READ, 0, &mapped))) {
                ComputeLuminanceFromBGRA((const BYTE*)mapped.pData, w, h, mapped.RowPitch);
                ctx_->Unmap(lumStaging_, 0);
            }
        }
        return true;
    }

    bool CaptureViaGdi(int screenX, int screenY, int w, int h) {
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

        if (!hasLumSample_ || (++frameCounter_ % 4) == 0) {
            ComputeLuminanceFromBGRA((const BYTE*)gdiBits_, w, h, w * 4);
        }
        return true;
    }

    void ComputeLuminanceFromBGRA(const BYTE* data, int w, int h, UINT pitch) {
        if (!data || w <= 8 || h <= 8) return;
        int x0 = w / 4, x1 = (w * 3) / 4;
        int y0 = h / 4, y1 = (h * 3) / 4;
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
