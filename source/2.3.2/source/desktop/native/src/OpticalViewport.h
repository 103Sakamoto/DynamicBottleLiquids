#pragma once
#include <d3d11.h>
#include <cmath>
namespace nuka {
enum class ComposeViewportMode : unsigned {
    Full = 0,
    PreUpscaleScaled = 1,
    PostUpscaleRemap = 2,
};

struct DynamicResolutionSnapshot {
    bool valid = false;
    bool active = false;
    float widthRatio = 1.f;
    float heightRatio = 1.f;
};

// Native opaque/depth and Utility passes use pixel-rounded extents. Effect
// colour passes can retain fractional upscaler extents. Keep depth rasterization
// aligned, but never substitute an unrelated viewport or alter the depth range.
inline D3D11_VIEWPORT OpticalDepthViewport(const D3D11_VIEWPORT& captured,
                                         const D3D11_VIEWPORT* native, UINT count) {
    if(count!=1 || !native)return captured;
    const auto& v=*native;
    if(v.TopLeftX!=captured.TopLeftX || v.TopLeftY!=captured.TopLeftY ||
       v.MinDepth!=captured.MinDepth || v.MaxDepth!=captured.MaxDepth ||
       !std::isfinite(v.Width) || !std::isfinite(v.Height) ||
       v.Width<=0 || v.Height<=0 ||
       v.Width!=std::floor(captured.Width) ||
       v.Height!=std::floor(captured.Height))return captured;
    return v;
}

// Distinguish pre-upscale scaled composition (scene & depth still occupy [0..sceneViewport])
// from post-upscale fallback composition (an upscaler already promoted scene & depth to
// full allocation dimensions and restored RenderTargetManager's dynamic ratio to 1.0).
inline ComposeViewportMode SelectComposeViewportMode(
    const D3D11_VIEWPORT& sceneViewport, UINT targetWidth, UINT targetHeight,
    const DynamicResolutionSnapshot& captureDr,
    const DynamicResolutionSnapshot& composeDr) {
    if (targetWidth == 0 || targetHeight == 0) return ComposeViewportMode::Full;
    const bool scaled = sceneViewport.Width != float(targetWidth) || sceneViewport.Height != float(targetHeight);
    if (!scaled) return ComposeViewportMode::Full;
    if (composeDr.valid) {
        const float vpRatioX = sceneViewport.Width / float(targetWidth);
        const float vpRatioY = sceneViewport.Height / float(targetHeight);
        const bool viewportSubNative = vpRatioX < 0.995f || vpRatioY < 0.995f;
        const bool composeFullRes = composeDr.widthRatio >= 0.999f && composeDr.heightRatio >= 0.999f;
        const bool captureWasScaled = !captureDr.valid || captureDr.widthRatio < 0.995f ||
                                      captureDr.heightRatio < 0.995f || captureDr.active;
        if (viewportSubNative && composeFullRes && captureWasScaled) {
            return ComposeViewportMode::PostUpscaleRemap;
        }
    }
    return ComposeViewportMode::PreUpscaleScaled;
}
}
