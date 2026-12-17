// Link only into this test executable. No OpenXR loader or game is used.
// The session and input events are synthetic. Stereo draws into real WARP textures.
#include "../src/headset.hpp"
#include "../src/stereo.hpp"
#include <wrl/client.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define REQUIRE(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (0)
#define STUB(name, ...) extern "C" XRAPI_ATTR XrResult XRAPI_CALL xr##name(__VA_ARGS__)

void vrLog(const char*, ...) {}

namespace {
using Microsoft::WRL::ComPtr;
template<class T> T id(uintptr_t n) { return reinterpret_cast<T>(n); }
constexpr unsigned W=96, H=64;
constexpr auto fmt=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
constexpr auto valid=XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
constexpr auto tracked=valid | XR_SPACE_LOCATION_POSITION_TRACKED_BIT | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT;
constexpr auto validViews=XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT;
const XrSession session=id<XrSession>(1);
const XrSpace local=id<XrSpace>(2), head=id<XrSpace>(3);
ComPtr<ID3D11Device> device;
LUID adapter{};
struct Eye {
    ComPtr<ID3D11Texture2D> texture;
    int step=0;
} eyes[2];
Eye& eye(XrSwapchain chain) {
    REQUIRE(chain==id<XrSwapchain>(1) || chain==id<XrSwapchain>(2));
    return eyes[uintptr_t(chain)-1];
}
ComPtr<ID3D11Texture2D> texture(DXGI_FORMAT format=DXGI_FORMAT_R8G8B8A8_UNORM) {
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width=W; desc.Height=H; desc.Format=format;
    desc.SampleDesc.Count=desc.MipLevels=desc.ArraySize=1;
    desc.BindFlags=D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> out;
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc,nullptr,&out)));
    return out;
}
struct Fake {
    XrSessionState event=XR_SESSION_STATE_UNKNOWN;
    bool running=false, wrongAdapter=false, visible=true, timeout=false, inactive=false;
    int instances=0, sessions=0, sets=0, spaces=0, chains=0, actions=0, profiles=0;
    int phase=0, begins=0, ends=0, submitted=0, syncs=0, pulses=0, stops=0;
    int acquired=0, waited=0, released=0, count=2;
    XrTime predicted=100;
    XrViewStateFlags viewFlags=validViews;
    XrSpaceLocationFlags headFlags=tracked, handFlags=tracked;
    XrResult syncResult=XR_SUCCESS, endResult=XR_SUCCESS;
    std::vector<std::string> paths;
    std::vector<std::string> names;
    void clean() const {
        REQUIRE(!instances && !sessions && !sets && !spaces && !chains);
        REQUIRE(!phase && begins==ends && acquired==released);
    }
} f;
XrResult XRAPI_CALL requirements(XrInstance,XrSystemId,XrGraphicsRequirementsD3D11KHR* out) {
    out->adapterLuid=adapter;
    if (f.wrongAdapter) out->adapterLuid.LowPart^=1;
    out->minFeatureLevel=D3D_FEATURE_LEVEL_10_0;
    return XR_SUCCESS;
}
} // namespace

STUB(CreateInstance,const XrInstanceCreateInfo* info,XrInstance* out) {
    REQUIRE(info->enabledExtensionCount==1 &&
            !std::strcmp(info->enabledExtensionNames[0],XR_KHR_D3D11_ENABLE_EXTENSION_NAME));
    ++f.instances; *out=id<XrInstance>(1); return XR_SUCCESS;
}
STUB(GetInstanceProperties,XrInstance,XrInstanceProperties* props) {
    std::strcpy(props->runtimeName,"offline"); return XR_SUCCESS;
}
STUB(GetSystem,XrInstance,const XrSystemGetInfo*,XrSystemId* out) { *out=1; return XR_SUCCESS; }
STUB(GetInstanceProcAddr,XrInstance,const char* name,PFN_xrVoidFunction* out) {
    REQUIRE(!std::strcmp(name,"xrGetD3D11GraphicsRequirementsKHR"));
    *out=reinterpret_cast<PFN_xrVoidFunction>(requirements); return XR_SUCCESS;
}
STUB(CreateSession,XrInstance,const XrSessionCreateInfo* info,XrSession* out) {
    REQUIRE(static_cast<const XrGraphicsBindingD3D11KHR*>(info->next)->device==device.Get());
    ++f.sessions; *out=session; return XR_SUCCESS;
}
STUB(CreateReferenceSpace,XrSession,const XrReferenceSpaceCreateInfo* info,XrSpace* out) {
    *out=info->referenceSpaceType==XR_REFERENCE_SPACE_TYPE_LOCAL ? local : head;
    ++f.spaces; return XR_SUCCESS;
}
STUB(EnumerateViewConfigurationViews,XrInstance,XrSystemId,XrViewConfigurationType type,
     uint32_t cap,uint32_t* n,XrViewConfigurationView* out) {
    REQUIRE(type==XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO && cap==2);
    *n=2;
    for (int i=0;i<2;++i) {
        out[i].maxImageRectWidth=out[i].recommendedImageRectWidth=W;
        out[i].maxImageRectHeight=out[i].recommendedImageRectHeight=H;
    }
    return XR_SUCCESS;
}
STUB(EnumerateSwapchainFormats,XrSession,uint32_t cap,uint32_t* n,int64_t* out) {
    *n=2;
    if (cap) { REQUIRE(cap>=2); out[0]=DXGI_FORMAT_B8G8R8A8_UNORM; out[1]=fmt; }
    return XR_SUCCESS;
}
STUB(CreateSwapchain,XrSession,const XrSwapchainCreateInfo* info,XrSwapchain* out) {
    REQUIRE(info->format==fmt && info->width==W && info->height==H);
    *out=id<XrSwapchain>(++f.chains); eye(*out).texture=texture(fmt); return XR_SUCCESS;
}
STUB(EnumerateSwapchainImages,XrSwapchain chain,uint32_t cap,uint32_t* n,XrSwapchainImageBaseHeader* out) {
    *n=1;
    if (cap) {
        REQUIRE(out->type==XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR);
        reinterpret_cast<XrSwapchainImageD3D11KHR*>(out)->texture=eye(chain).texture.Get();
    }
    return XR_SUCCESS;
}
STUB(PollEvent,XrInstance,XrEventDataBuffer* buffer) {
    if (f.event==XR_SESSION_STATE_UNKNOWN) return XR_EVENT_UNAVAILABLE;
    XrEventDataSessionStateChanged ev{XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED};
    ev.session=session; ev.state=f.event; f.event=XR_SESSION_STATE_UNKNOWN;
    std::memcpy(buffer,&ev,sizeof ev); return XR_SUCCESS;
}
STUB(BeginSession,XrSession,const XrSessionBeginInfo*) {
    REQUIRE(!f.running); f.running=true; return XR_SUCCESS;
}
STUB(EndSession,XrSession) { REQUIRE(f.running && !f.phase); f.running=false; return XR_SUCCESS; }
STUB(WaitFrame,XrSession,const XrFrameWaitInfo*,XrFrameState* out) {
    REQUIRE(f.running && !f.phase); f.phase=1;
    out->predictedDisplayTime=++f.predicted; out->shouldRender=f.visible; return XR_SUCCESS;
}
STUB(BeginFrame,XrSession,const XrFrameBeginInfo*) {
    REQUIRE(f.phase==1); f.phase=2; ++f.begins; return XR_SUCCESS;
}
STUB(LocateViews,XrSession,const XrViewLocateInfo* info,XrViewState* state,
     uint32_t cap,uint32_t* count,XrView* out) {
    REQUIRE(f.visible && info->space==local && info->displayTime==f.predicted && cap==2);
    *count=f.count; state->viewStateFlags=f.viewFlags;
    for (int i=0;i<f.count;++i) {
        out[i].pose.orientation.w=1; out[i].pose.position.x=i ? .032f : -.032f;
        out[i].fov={-.8f,.8f,.6f,-.6f};
    }
    return XR_SUCCESS;
}
STUB(LocateSpace,XrSpace space,XrSpace base,XrTime time,XrSpaceLocation* out) {
    REQUIRE(base==local && time==f.predicted);
    out->locationFlags=space==head ? f.headFlags : f.handFlags;
    out->pose.orientation.w=1; out->pose.position.y=space==head ? 1.65f : .9f;
    if (auto* speed=static_cast<XrSpaceVelocity*>(out->next)) {
        speed->velocityFlags=XR_SPACE_VELOCITY_LINEAR_VALID_BIT;
        speed->linearVelocity.z=2;
    }
    return XR_SUCCESS;
}
STUB(AcquireSwapchainImage,XrSwapchain c,const XrSwapchainImageAcquireInfo*,uint32_t* out) {
    REQUIRE(f.visible && f.phase==2 && !eye(c).step);
    eye(c).step=1; *out=0; ++f.acquired; return XR_SUCCESS;
}
STUB(WaitSwapchainImage,XrSwapchain c,const XrSwapchainImageWaitInfo* wait) {
    REQUIRE(eye(c).step==1 && wait->timeout==XR_INFINITE_DURATION);
    ++f.waited;
    if (f.timeout) { f.timeout=false; return XR_TIMEOUT_EXPIRED; }
    eye(c).step=2; return XR_SUCCESS;
}
STUB(ReleaseSwapchainImage,XrSwapchain c,const XrSwapchainImageReleaseInfo*) {
    REQUIRE(eye(c).step==2); eye(c).step=0; ++f.released; return XR_SUCCESS;
}
STUB(EndFrame,XrSession,const XrFrameEndInfo* info) {
    REQUIRE(f.phase==2 && info->displayTime==f.predicted && !eyes[0].step && !eyes[1].step);
    if (info->layerCount) {
        REQUIRE(info->layerCount==1 && f.visible && info->layers[0]->type==XR_TYPE_COMPOSITION_LAYER_PROJECTION);
        const auto* p=reinterpret_cast<const XrCompositionLayerProjection*>(info->layers[0]);
        REQUIRE(p->space==local && p->viewCount==2);
        for (int i=0;i<2;++i) {
            const auto& v=p->views[i];
            REQUIRE(v.subImage.swapchain==id<XrSwapchain>(i+1) && v.subImage.imageRect.extent.width==W);
            REQUIRE(v.pose.position.x==(i ? .032f : -.032f) && v.fov.angleUp==.6f);
        }
        ++f.submitted;
    }
    f.phase=0; ++f.ends; return f.endResult;
}

STUB(StringToPath,XrInstance,const char* name,XrPath* out) {
    for (size_t i=0;i<f.paths.size();++i)
        if (f.paths[i]==name) { *out=i+1; return XR_SUCCESS; }
    f.paths.emplace_back(name); *out=f.paths.size(); return XR_SUCCESS;
}
STUB(CreateActionSet,XrInstance,const XrActionSetCreateInfo*,XrActionSet* out) {
    ++f.sets; *out=id<XrActionSet>(1); return XR_SUCCESS;
}
STUB(CreateAction,XrActionSet,const XrActionCreateInfo* info,XrAction* out) {
    f.names.emplace_back(info->actionName);
    REQUIRE(info->countSubactionPaths==2 && info->subactionPaths[0]!=info->subactionPaths[1]);
    *out=id<XrAction>(++f.actions); return XR_SUCCESS;
}
STUB(SuggestInteractionProfileBindings,XrInstance,const XrInteractionProfileSuggestedBinding* info) {
    REQUIRE(info->countSuggestedBindings>=10); ++f.profiles;
    if(f.profiles==1) {
        REQUIRE(f.paths.at(info->interactionProfile-1)=="/interaction_profiles/oculus/touch_controller");
        auto bound=[&](const char* name,std::string path){
            for(unsigned k=0;k<info->countSuggestedBindings;++k) {
                auto b=info->suggestedBindings[k];
                if(f.names.at(uintptr_t(b.action)-1)==name && f.paths.at(b.binding-1)==path) return true;
            }
            return false;
        };
        for(std::string hand:{"left","right"}) {
            std::string root="/user/hand/"+hand+"/";
            REQUIRE(bound("aim_pose",root+"input/aim/pose"));
            REQUIRE(bound("grip_pose",root+"input/grip/pose"));
            REQUIRE(bound("stick",root+"input/thumbstick"));
            REQUIRE(bound("stick_click",root+"input/thumbstick/click"));
            REQUIRE(bound("trigger",root+"input/trigger/value"));
            REQUIRE(bound("squeeze",root+"input/squeeze/value"));
            REQUIRE(bound("haptic",root+"output/haptic"));
            REQUIRE(bound("button1",root+(hand=="left"?"input/x/click":"input/a/click")));
            REQUIRE(bound("button2",root+(hand=="left"?"input/y/click":"input/b/click")));
        }
        REQUIRE(bound("menu","/user/hand/left/input/menu/click"));
    }
    return f.profiles==2 ? XR_ERROR_PATH_UNSUPPORTED : XR_SUCCESS;
}
STUB(CreateActionSpace,XrSession,const XrActionSpaceCreateInfo*,XrSpace* out) {
    *out=id<XrSpace>(10 + ++f.spaces); return XR_SUCCESS;
}
STUB(AttachSessionActionSets,XrSession,const XrSessionActionSetsAttachInfo* info) {
    REQUIRE(info->countActionSets==1); return XR_SUCCESS;
}
STUB(SyncActions,XrSession,const XrActionsSyncInfo*) { ++f.syncs; return f.syncResult; }
STUB(GetActionStatePose,XrSession,const XrActionStateGetInfo*,XrActionStatePose* out) {
    out->isActive=!f.inactive; return XR_SUCCESS;
}
STUB(GetActionStateBoolean,XrSession,const XrActionStateGetInfo*,XrActionStateBoolean* out) {
    out->isActive=!f.inactive; out->currentState=true; return XR_SUCCESS;
}
STUB(GetActionStateFloat,XrSession,const XrActionStateGetInfo*,XrActionStateFloat* out) {
    out->isActive=!f.inactive; out->currentState=.75f; return XR_SUCCESS;
}
STUB(GetActionStateVector2f,XrSession,const XrActionStateGetInfo*,XrActionStateVector2f* out) {
    out->isActive=!f.inactive; out->currentState={-.4f,.7f}; return XR_SUCCESS;
}
STUB(ApplyHapticFeedback,XrSession,const XrHapticActionInfo* info,const XrHapticBaseHeader* pulse) {
    REQUIRE(f.paths.at(info->subactionPath-1)=="/user/hand/right");
    const auto* vib=reinterpret_cast<const XrHapticVibration*>(pulse);
    REQUIRE(vib->amplitude==1 && vib->duration==125000000); ++f.pulses; return XR_SUCCESS;
}
STUB(StopHapticFeedback,XrSession,const XrHapticActionInfo*) { ++f.stops; return XR_SUCCESS; }
STUB(DestroyActionSet,XrActionSet) { --f.sets; return XR_SUCCESS; }
STUB(DestroySpace,XrSpace) { --f.spaces; return XR_SUCCESS; }
STUB(DestroySwapchain,XrSwapchain c) { eye(c).texture.Reset(); --f.chains; return XR_SUCCESS; }
STUB(DestroySession,XrSession) { REQUIRE(!f.phase && !f.spaces && !f.chains); --f.sessions; return XR_SUCCESS; }
STUB(DestroyInstance,XrInstance) { REQUIRE(!f.sessions && !f.sets); --f.instances; return XR_SUCCESS; }

int main() {
    REQUIRE(SUCCEEDED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,
                                        D3D11_SDK_VERSION,&device,nullptr,nullptr)));
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> gpu;
    DXGI_ADAPTER_DESC desc{};
    REQUIRE(SUCCEEDED(device.As(&dxgi)) && SUCCEEDED(dxgi->GetAdapter(&gpu)) && SUCCEEDED(gpu->GetDesc(&desc)));
    adapter=desc.AdapterLuid;
    Stereo stereo;
    Gloves gloves;
    GloveInfo hands{};
    REQUIRE(gloves.init(device.Get()));
    REQUIRE(stereo.init(device.Get()) && stereo.capture(texture().Get(),nullptr));
    EyeView params[2]{{-.8f,.8f,.6f,-.6f,1,80,0,false},{-.8f,.8f,.6f,-.6f,-1,80,0,false}};
    Headset xr;
    VrFrame frame;
    f.wrongAdapter=true;
    REQUIRE(!xr.init(device.Get(),1.f) && !f.sessions);
    xr.shutdown(); f.clean(); f={};

    REQUIRE(xr.init(device.Get(),1.5f) && f.profiles==4 && f.actions==12 && f.spaces==6);
    REQUIRE(!xr.begin(frame) && !xr.focused() && !xr.ended());
    f.event=XR_SESSION_STATE_READY; f.visible=false;
    REQUIRE(xr.begin(frame) && !frame.render && !frame.head.ok);
    // Even if a caller accidentally passes the previous frame's renderer,
    // hidden frames and invalid tracking must submit zero layers.
    xr.end(&stereo,params); xr.end();
    REQUIRE(!f.acquired && f.ends==1);
    f.visible=true; f.event=XR_SESSION_STATE_FOCUSED;
    REQUIRE(xr.begin(frame) && frame.render && xr.focused());
    REQUIRE(frame.head.ok && frame.head.p[1]==1.65f && frame.eye[0].p[0]==-.032f && frame.w==W && frame.h==H);
    REQUIRE(frame.hand[0].grip.ok && frame.hand[1].aim.ok && frame.hand[0].vel[2]==2);
    REQUIRE(frame.hand[0].trigger==.75f && frame.hand[1].b1 && frame.hand[0].sx==-.4f);
    xr.actions.haptic(1,2.f,.125f); xr.actions.haptic(1,0,.1f);
    REQUIRE(f.pulses==1 && f.stops==1);
    f.timeout=true;
    hands.wheel=true;hands.modeMask=31;hands.slot=1;hands.modeSelected=2;hands.modeCurrent=1;
    xr.end(&stereo,params,&gloves,&frame,&hands);
    REQUIRE(f.acquired==2 && f.waited==3 && f.released==2 && f.submitted==1);

    auto skipped = [&]() {
        REQUIRE(xr.begin(frame) && !frame.render && !frame.head.ok && !frame.hand[1].aim.ok);
        xr.end(&stereo,params); REQUIRE(f.acquired==2 && f.submitted==1);
    };
    f.count=1; skipped(); f.count=2;
    f.viewFlags=XR_VIEW_STATE_POSITION_VALID_BIT; skipped(); f.viewFlags=validViews;
    f.headFlags=XR_SPACE_LOCATION_ORIENTATION_VALID_BIT; skipped(); f.headFlags=tracked;
    f.handFlags=valid;
    REQUIRE(xr.begin(frame) && frame.render && !frame.hand[0].grip.ok && !frame.hand[1].aim.ok);
    xr.end(); f.handFlags=tracked; f.inactive=true;
    REQUIRE(xr.begin(frame) && !frame.hand[0].grip.ok && !frame.hand[1].click && !frame.hand[1].trigger);
    xr.end(); f.inactive=false; f.syncResult=XR_SESSION_NOT_FOCUSED;
    REQUIRE(xr.begin(frame) && frame.render && !frame.hand[1].aim.ok && !frame.hand[0].b1);
    xr.end(); f.syncResult=XR_SUCCESS;
    const int syncs=f.syncs;
    f.event=XR_SESSION_STATE_VISIBLE;
    REQUIRE(xr.begin(frame) && !xr.focused() && frame.render && f.syncs==syncs);
    xr.end(&stereo,params);
    f.event=XR_SESSION_STATE_STOPPING;
    REQUIRE(!xr.begin(frame) && !f.running && !xr.ended());
    f.event=XR_SESSION_STATE_READY;
    REQUIRE(xr.begin(frame) && frame.render);
    xr.end();
    f.event=XR_SESSION_STATE_LOSS_PENDING;
    REQUIRE(!xr.begin(frame) && xr.ended());
    xr.shutdown(); xr.shutdown(); f.clean();
    std::printf("Session WARP: %d balanced frames, %d stereo submissions, %d image releases\n",
                f.ends,f.submitted,f.released);

    for (int mode=0; mode<3; ++mode) {
        f={}; REQUIRE(xr.init(device.Get(),1));
        f.event=XR_SESSION_STATE_READY; REQUIRE(xr.begin(frame));
        if (mode==1) {
            Stereo uncaptured;
            xr.end(&uncaptured,params);
            REQUIRE(xr.ended() && !f.submitted && f.released==1);
        } else if (mode==2) {
            f.endResult=XR_ERROR_SESSION_LOST;
            xr.end(); REQUIRE(xr.ended());
        }
        xr.shutdown(); f.clean();
    }
    std::puts("Open-frame shutdown, draw failure and end-frame failure passed");
    return 0;
}
