#pragma once
#include <windows.h>
#include <d3d11.h>
#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_D3D11
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <vector>
#include "actions.hpp"
#include "gloves.hpp"

void vrLog(const char *fmt,...);
class Stereo;
struct EyeView;

// Per-swapchain session. The game's render thread owns every XR call.
class Headset {
    struct Eye {
        XrSwapchain chain{};
        int w{},h{};
        std::vector<XrSwapchainImageD3D11KHR> images;
    } eyes[2];
    XrInstance inst{};
    XrSystemId sys{};
    XrSession session{};
    XrSpace local{}, view{};
    XrView views[2]{{XR_TYPE_VIEW},{XR_TYPE_VIEW}};
    XrTime predicted{};
    DXGI_FORMAT fmt{};
    bool running{}, open{}, canSubmit{}, lost{}, focus{};
    bool events();
    bool draw(int eye,Stereo& renderer,const EyeView &params);
    Gloves* overlay{};
    const VrFrame* frameSource{};
    const GloveInfo* hands{};
public:
    Actions actions;
    bool focused() const { return focus && running && !lost; }
    bool ended() const { return lost; }
    bool init(ID3D11Device *device,float scale);
    // When true, end() is required even if rendering is skipped.
    bool begin(VrFrame& frame);
    void end(Stereo *renderer=nullptr, const EyeView *params=nullptr,
             Gloves *gloves=nullptr,const VrFrame* frame=nullptr,const GloveInfo* state=nullptr);
    void shutdown();
};

