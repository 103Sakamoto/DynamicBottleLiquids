#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "OpticalViewport.h"
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {
void Check(HRESULT hr, const char* what) {
    if (FAILED(hr)) throw std::runtime_error(std::string(what) + " failed");
}

void Require(bool cond, const char* msg) {
    if (!cond) throw std::runtime_error(msg);
}

struct RGBA {
    float r, g, b, a;
};

ComPtr<ID3D11Texture2D> MakeTex2D(ID3D11Device* d, UINT w, UINT h, DXGI_FORMAT fmt, UINT bind, const void* init, UINT pitch) {
    D3D11_TEXTURE2D_DESC td{};
    td.Width = w;
    td.Height = h;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = fmt;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = bind;
    D3D11_SUBRESOURCE_DATA sd{init, pitch, 0};
    ComPtr<ID3D11Texture2D> tex;
    Check(d->CreateTexture2D(&td, init ? &sd : nullptr, &tex), "CreateTexture2D");
    return tex;
}

std::vector<RGBA> ReadbackRGBA32F(ID3D11Device* d, ID3D11DeviceContext* c, ID3D11Texture2D* tex) {
    D3D11_TEXTURE2D_DESC td{};
    tex->GetDesc(&td);
    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    Check(d->CreateTexture2D(&td, nullptr, &staging), "CreateTexture2D staging");
    c->CopyResource(staging.Get(), tex);
    D3D11_MAPPED_SUBRESOURCE map{};
    Check(c->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map), "Map");
    std::vector<RGBA> out(td.Width * td.Height);
    for (UINT y = 0; y < td.Height; ++y) {
        const auto* row = reinterpret_cast<const RGBA*>(static_cast<const std::uint8_t*>(map.pData) + y * map.RowPitch);
        std::copy_n(row, td.Width, out.data() + y * td.Width);
    }
    c->Unmap(staging.Get(), 0);
    return out;
}

ComPtr<ID3DBlob> LoadBlob(const std::filesystem::path& p) {
    ComPtr<ID3DBlob> b;
    Check(D3DReadFileToBlob(p.c_str(), &b), p.string().c_str());
    return b;
}

void RunOpticalComposePS(
    ID3D11Device* d, ID3D11DeviceContext* c, const std::filesystem::path& shaderDir,
    const char* psName, UINT w, UINT h, float extentX, float extentY, float postUpscaleFlag,
    ID3D11ShaderResourceView* const* inputs, ID3D11RenderTargetView* outRtv) {
    auto vsBlob = LoadBlob(shaderDir / "OpticalCompose.vs.cso");
    auto psBlob = LoadBlob(shaderDir / psName);
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    Check(d->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &vs), "CreateVS");
    Check(d->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &ps), "CreatePS");

    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    ComPtr<ID3D11SamplerState> samp;
    Check(d->CreateSamplerState(&sd, &samp), "CreateSampler");

    float region[4]{extentX, extentY, postUpscaleFlag, 0.f};
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = 16;
    bd.Usage = D3D11_USAGE_IMMUTABLE;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    D3D11_SUBRESOURCE_DATA init{region, 0, 0};
    ComPtr<ID3D11Buffer> cb;
    Check(d->CreateBuffer(&bd, &init, &cb), "CreateCB");

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    ComPtr<ID3D11RasterizerState> rs;
    Check(d->CreateRasterizerState(&rd, &rs), "CreateRS");

    D3D11_VIEWPORT vp{0, 0, float(w), float(h), 0, 1};
    c->OMSetRenderTargets(1, &outRtv, nullptr);
    c->RSSetState(rs.Get());
    c->RSSetViewports(1, &vp);
    c->VSSetShader(vs.Get(), nullptr, 0);
    c->PSSetShader(ps.Get(), nullptr, 0);
    auto* cbPtr = cb.Get();
    c->PSSetConstantBuffers(11, 1, &cbPtr);
    c->PSSetShaderResources(0, 6, inputs);
    auto* sPtr = samp.Get();
    c->PSSetSamplers(0, 1, &sPtr);
    c->IASetInputLayout(nullptr);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->Draw(3, 0);
    ID3D11ShaderResourceView* nulls[6]{};
    c->PSSetShaderResources(0, 6, nulls);
    c->OMSetRenderTargets(0, nullptr, nullptr);
}

void TestViewportModePolicy() {
    using nuka::ComposeViewportMode;
    using nuka::DynamicResolutionSnapshot;
    using nuka::SelectComposeViewportMode;

    const D3D11_VIEWPORT nativeVp{0, 0, 2560.f, 1440.f, 0.f, 1.f};
    const D3D11_VIEWPORT qualityVp{0, 0, 1707.f, 960.f, 0.f, 1.f};
    const D3D11_VIEWPORT ultraPerfVp{0, 0, 853.f, 480.f, 0.f, 1.f};

    const DynamicResolutionSnapshot nativeDr{true, false, 1.0f, 1.0f};
    const DynamicResolutionSnapshot qualityDr{true, true, 1707.f / 2560.f, 960.f / 1440.f};
    const DynamicResolutionSnapshot ultraPerfDr{true, true, 853.f / 2560.f, 480.f / 1440.f};
    const DynamicResolutionSnapshot invalidDr{};

    // Native / DLAA / FSR Native AA -> Full
    Require(SelectComposeViewportMode(nativeVp, 2560, 1440, nativeDr, nativeDr) == ComposeViewportMode::Full,
            "Native AA must select Full");

    // Layer 1: DrawWorld::Imagespace pre-upscale entry (CS / Doodlum-HDR2 / Jarari before Upscale()) -> PreUpscaleScaled
    Require(SelectComposeViewportMode(qualityVp, 2560, 1440, qualityDr, qualityDr) == ComposeViewportMode::PreUpscaleScaled,
            "Pre-upscale DLSS Quality must select PreUpscaleScaled");
    Require(SelectComposeViewportMode(ultraPerfVp, 2560, 1440, ultraPerfDr, ultraPerfDr) == ComposeViewportMode::PreUpscaleScaled,
            "Pre-upscale DLSS Ultra Performance must select PreUpscaleScaled");

    // Layer 2: Post-upscale fallback (upscaler already promoted RT_MAIN & reset dynamic ratio to 1.0) -> PostUpscaleRemap
    Require(SelectComposeViewportMode(qualityVp, 2560, 1440, qualityDr, nativeDr) == ComposeViewportMode::PostUpscaleRemap,
            "Post-upscale DLSS Quality must select PostUpscaleRemap");
    Require(SelectComposeViewportMode(ultraPerfVp, 2560, 1440, ultraPerfDr, nativeDr) == ComposeViewportMode::PostUpscaleRemap,
            "Post-upscale DLSS Ultra Performance must select PostUpscaleRemap");

    // Vanilla dynamic resolution / TAA-stage upscaler (dynamic ratio still < 1.0 at HDR) -> PreUpscaleScaled
    Require(SelectComposeViewportMode(qualityVp, 2560, 1440, qualityDr, qualityDr) == ComposeViewportMode::PreUpscaleScaled,
            "TAA-stage upscaler must remain PreUpscaleScaled");

    // Missing RTM metadata fails safely to PreUpscaleScaled
    Require(SelectComposeViewportMode(qualityVp, 2560, 1440, invalidDr, invalidDr) == ComposeViewportMode::PreUpscaleScaled,
            "Invalid RTM snapshot must default to PreUpscaleScaled");
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 2) {
            std::cerr << "Usage: UpscalingComposeTests.exe <shader_dir>\n";
            return 2;
        }
        TestViewportModePolicy();

        const std::filesystem::path shaderDir = argv[1];
        ComPtr<ID3D11Device> d;
        ComPtr<ID3D11DeviceContext> c;
        Check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
            D3D11_SDK_VERSION, &d, nullptr, &c), "D3D11CreateDevice");

        constexpr UINT W = 128, H = 128;
        constexpr UINT RW = 85, RH = 85;
        const float extentX = float(RW) / float(W);
        const float extentY = float(RH) / float(H);

        auto makeSRV = [&](ID3D11Texture2D* t) {
            ComPtr<ID3D11ShaderResourceView> v;
            Check(d->CreateShaderResourceView(t, nullptr, &v), "CreateSRV");
            return v;
        };

        // Shared bottle MRTs rendered at RenderSize (85x85) centered at (64,64) = normalized (0.75, 0.75).
        std::vector<RGBA> light(W * H, {0.f, 0.f, 0.f, 0.f});
        std::vector<RGBA> trans(W * H, {1.f, 1.f, 1.f, 0.f});
        std::vector<RGBA> dist(W * H, {0.5f, 0.5f, 0.f, 0.f});
        std::vector<float> bottleDepth(W * H, 1.0f);
        for (int y = 60; y <= 68; ++y) {
            for (int x = 60; x <= 68; ++x) {
                const UINT idx = UINT(y) * W + UINT(x);
                light[idx] = {1.f, 0.f, 0.f, 1.f};
                trans[idx] = {0.f, 0.f, 0.f, 0.25f};
                dist[idx] = {0.5f, 0.5f, 0.f, 1.f};
                bottleDepth[idx] = 0.25f;
            }
        }
        auto lightTex = MakeTex2D(d.Get(), W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, light.data(), W * 16);
        auto transTex = MakeTex2D(d.Get(), W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, trans.data(), W * 16);
        auto distTex = MakeTex2D(d.Get(), W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, dist.data(), W * 16);
        auto bdTex = MakeTex2D(d.Get(), W, H, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, bottleDepth.data(), W * 4);
        auto lightSrv = makeSRV(lightTex.Get());
        auto transSrv = makeSRV(transTex.Get());
        auto distSrv = makeSRV(distTex.Get());
        auto bdSrv = makeSRV(bdTex.Get());
        auto outTex = MakeTex2D(d.Get(), W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET, nullptr, 0);
        ComPtr<ID3D11RenderTargetView> outRtv;
        Check(d->CreateRenderTargetView(outTex.Get(), nullptr, &outRtv), "CreateRTV");

        // --- Test 1: Layer 2 Post-Upscale Fallback (scene & depth already upscaled to 128x128) ---
        {
            std::vector<RGBA> bg(W * H, {0.f, 0.f, 1.f, 1.f});
            std::vector<float> sceneDepth(W * H, 0.50f);
            for (UINT y = 85; y <= 107; ++y)
                for (UINT x = 97; x <= 110; ++x)
                    sceneDepth[y * W + x] = 0.10f; // foreground occluder on right half of upscaled bottle

            auto bgTex = MakeTex2D(d.Get(), W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, bg.data(), W * 16);
            auto sdTex = MakeTex2D(d.Get(), W, H, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, sceneDepth.data(), W * 4);
            auto bgSrv = makeSRV(bgTex.Get());
            auto sdSrv = makeSRV(sdTex.Get());
            ID3D11ShaderResourceView* inputs[]{bgSrv.Get(), lightSrv.Get(), transSrv.Get(), distSrv.Get(), sdSrv.Get(), bdSrv.Get()};

            const auto mode = nuka::SelectComposeViewportMode(
                D3D11_VIEWPORT{0, 0, float(RW), float(RH), 0, 1}, W, H,
                nuka::DynamicResolutionSnapshot{true, true, extentX, extentY},
                nuka::DynamicResolutionSnapshot{true, false, 1.f, 1.f});
            Require(mode == nuka::ComposeViewportMode::PostUpscaleRemap, "Expected PostUpscaleRemap");

            RunOpticalComposePS(d.Get(), c.Get(), shaderDir, "OpticalCompose.scaled.ps.cso",
                                W, H, extentX, extentY, 1.f, inputs, outRtv.Get());
            auto pixels = ReadbackRGBA32F(d.Get(), c.Get(), outTex.Get());
            auto at = [&](UINT x, UINT y) { return pixels[y * W + x]; };

            const auto upscaledUnoccluded = at(94, 96);
            const auto upscaledOccluded = at(99, 96);
            const auto staleRenderSpot = at(64, 64);

            Require(upscaledUnoccluded.r > 0.9f && upscaledUnoccluded.b < 0.1f,
                    "Post-upscale: bottle missing at upscaled screen position (94,96)");
            Require(upscaledOccluded.b > 0.9f && upscaledOccluded.r < 0.1f,
                    "Post-upscale: foreground occluder at (99,96) was overwritten");
            Require(staleRenderSpot.b > 0.9f && staleRenderSpot.r < 0.1f,
                    "Post-upscale: floating ghost bottle appeared at render coordinate (64,64)");
        }

        // --- Test 2: Layer 1 Pre-Upscale Composition (composing at DrawWorld::Imagespace BEFORE CS Upscale) ---
        {
            std::vector<RGBA> bg(W * H, {0.f, 0.f, 1.f, 1.f});
            std::vector<float> sceneDepth(W * H, 0.50f);
            for (UINT y = 55; y <= 75; ++y)
                for (UINT x = 65; x <= 75; ++x)
                    sceneDepth[y * W + x] = 0.10f; // foreground occluder on right half of render-space bottle

            auto bgTex = MakeTex2D(d.Get(), W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, bg.data(), W * 16);
            auto sdTex = MakeTex2D(d.Get(), W, H, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, sceneDepth.data(), W * 4);
            auto bgSrv = makeSRV(bgTex.Get());
            auto sdSrv = makeSRV(sdTex.Get());
            ID3D11ShaderResourceView* inputs[]{bgSrv.Get(), lightSrv.Get(), transSrv.Get(), distSrv.Get(), sdSrv.Get(), bdSrv.Get()};

            const auto mode = nuka::SelectComposeViewportMode(
                D3D11_VIEWPORT{0, 0, float(RW), float(RH), 0, 1}, W, H,
                nuka::DynamicResolutionSnapshot{true, true, extentX, extentY},
                nuka::DynamicResolutionSnapshot{true, true, extentX, extentY});
            Require(mode == nuka::ComposeViewportMode::PreUpscaleScaled, "Expected PreUpscaleScaled");

            RunOpticalComposePS(d.Get(), c.Get(), shaderDir, "OpticalCompose.scaled.ps.cso",
                                W, H, extentX, extentY, 0.f, inputs, outRtv.Get());
            auto preUpscale = ReadbackRGBA32F(d.Get(), c.Get(), outTex.Get());
            auto atPre = [&](UINT x, UINT y) { return preUpscale[y * W + x]; };

            // In render space before upscaling: left half (62,64) has bottle, right half (66,64) occluded, outside render rect (96,96) untouched.
            Require(atPre(62, 64).r > 0.9f && atPre(62, 64).b < 0.1f, "Pre-upscale: bottle missing at render (62,64)");
            Require(atPre(66, 64).b > 0.9f && atPre(66, 64).r < 0.1f, "Pre-upscale: occluder overwritten at render (66,64)");
            Require(atPre(96, 96).b > 0.9f && atPre(96, 96).r < 0.1f, "Pre-upscale: wrote outside active render extent");

            // Simulate CS DLSS/FSR upscaling the composed render-space image [0..85,0..85] -> [0..128,0..128].
            auto sampleUpscaled = [&](UINT x, UINT y) {
                const UINT sx = std::min(RW - 1, UINT(std::floor((float(x) + 0.5f) * extentX)));
                const UINT sy = std::min(RH - 1, UINT(std::floor((float(y) + 0.5f) * extentY)));
                return atPre(sx, sy);
            };
            Require(sampleUpscaled(94, 96).r > 0.9f, "Pre-upscale + upscale: bottle missing at upscaled (94,96)");
            Require(sampleUpscaled(99, 96).b > 0.9f, "Pre-upscale + upscale: occluded side lost at (99,96)");
            Require(sampleUpscaled(64, 64).b > 0.9f, "Pre-upscale + upscale: ghost at (64,64)");
        }

        // --- Test 3: Post-Upscale Refraction Displacement Stays In Full Screen Space ---
        {
            // Background has green stripe at x in [104..115], blue elsewhere.
            std::vector<RGBA> bg(W * H, {0.f, 0.f, 1.f, 1.f});
            for (UINT y = 0; y < H; ++y)
                for (UINT x = 104; x <= 115; ++x)
                    bg[y * W + x] = {0.f, 1.f, 0.f, 1.f};
            std::vector<float> sceneDepth(W * H, 0.50f);

            // Pure refractive clear glass at render pixel (64,64) with rightwards shift (+deltaX):
            // In OpticalCompose: delta.x = -0.25 * d.b * (d.r - 0.5). Setting d.r = 0.0, d.b = 1.0 -> delta.x = +0.125 (render UV),
            // Wait: use smaller shift d.r = 0.25, d.b = 1.0 -> delta.x = +0.0625; / extentX (~0.664) -> +0.094 full UV (~+12 px: 96 -> 108, hits green stripe!).
            std::vector<RGBA> glassLight(W * H, {0.f, 0.f, 0.f, 0.f});
            std::vector<RGBA> glassTrans(W * H, {1.f, 1.f, 1.f, 0.25f});
            std::vector<RGBA> glassDist(W * H, {0.5f, 0.5f, 0.f, 0.f});
            for (int y = 60; y <= 68; ++y)
                for (int x = 60; x <= 68; ++x)
                    glassDist[UINT(y) * W + UINT(x)] = {0.25f, 0.5f, 1.f, 1.f};

            auto bgTex = MakeTex2D(d.Get(), W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, bg.data(), W * 16);
            auto sdTex = MakeTex2D(d.Get(), W, H, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, sceneDepth.data(), W * 4);
            auto glTex = MakeTex2D(d.Get(), W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, glassLight.data(), W * 16);
            auto gtTex = MakeTex2D(d.Get(), W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, glassTrans.data(), W * 16);
            auto gdTex = MakeTex2D(d.Get(), W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, glassDist.data(), W * 16);

            auto bgSrv = makeSRV(bgTex.Get());
            auto sdSrv = makeSRV(sdTex.Get());
            auto glSrv = makeSRV(glTex.Get());
            auto gtSrv = makeSRV(gtTex.Get());
            auto gdSrv = makeSRV(gdTex.Get());
            ID3D11ShaderResourceView* inputs[]{bgSrv.Get(), glSrv.Get(), gtSrv.Get(), gdSrv.Get(), sdSrv.Get(), bdSrv.Get()};

            RunOpticalComposePS(d.Get(), c.Get(), shaderDir, "OpticalCompose.scaled.ps.cso",
                                W, H, extentX, extentY, 1.f, inputs, outRtv.Get());
            auto pixels = ReadbackRGBA32F(d.Get(), c.Get(), outTex.Get());
            const auto refracted = pixels[96 * W + 96];
            Require(refracted.g > 0.9f && refracted.b < 0.1f,
                    "Post-upscale refraction did not sample full-screen displaced background");
        }

        std::cout << "PASS: UpscalingComposeTests (viewport policy, pre-upscale CS path, post-upscale fallback, depth occlusion, refraction)\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
