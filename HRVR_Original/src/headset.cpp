// Dimobox HR Redux OpenXR session, adapted from HRMOD_port/pc/vr_win.cpp.
// D3D11 runtime, original Redux frame source. No GL context or window swap.
#include "headset.hpp"
#include "stereo.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
namespace {
constexpr auto stereoType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
bool ok(XrResult result,const char *op) {
    if (XR_SUCCEEDED(result)) return true;
    vrLog("OpenXR %s failed (%d)",op,int(result));
    return false;
}
void pose(VrPose& out,const XrPosef& p) {
    std::memcpy(out.q,&p.orientation,sizeof(out.q));
    std::memcpy(out.p,&p.position,sizeof(out.p));
    out.ok = true;
}
}
#define CHECK_XR(x) do { if (!ok((x), #x)) return false; } while(0)

bool Headset::init(ID3D11Device *device,float scale) {
    lost = false;
    const char *extensions[] = {XR_KHR_D3D11_ENABLE_EXTENSION_NAME};
    XrInstanceCreateInfo ci{XR_TYPE_INSTANCE_CREATE_INFO};
    strcpy(ci.applicationInfo.applicationName,"Dimobox HR Redux Original");
    strcpy(ci.applicationInfo.engineName,"Dimobox");
    ci.applicationInfo.apiVersion = XR_MAKE_VERSION(1,0,0);
    ci.enabledExtensionCount = 1;
    ci.enabledExtensionNames = extensions;
    CHECK_XR(xrCreateInstance(&ci,&inst));
    XrInstanceProperties props{XR_TYPE_INSTANCE_PROPERTIES};
    if (XR_SUCCEEDED(xrGetInstanceProperties(inst,&props))) vrLog("Runtime: %s",props.runtimeName);
    XrSystemGetInfo info{XR_TYPE_SYSTEM_GET_INFO};
    info.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    CHECK_XR(xrGetSystem(inst,&info,&sys));
    PFN_xrGetD3D11GraphicsRequirementsKHR requirements{};
    CHECK_XR(xrGetInstanceProcAddr(inst,"xrGetD3D11GraphicsRequirementsKHR",
        reinterpret_cast<PFN_xrVoidFunction*>(&requirements)));
    XrGraphicsRequirementsD3D11KHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_D3D11_KHR};
    if (!requirements) return false;
    CHECK_XR(requirements(inst,sys,&req));
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    DXGI_ADAPTER_DESC desc{};
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(&dxgi))) ||
        FAILED(dxgi->GetAdapter(&adapter)) || FAILED(adapter->GetDesc(&desc))) return false;
    if (std::memcmp(&req.adapterLuid,&desc.AdapterLuid,sizeof(LUID)) ||
        device->GetFeatureLevel()<req.minFeatureLevel) {
        vrLog("The headset needs another graphics adapter or feature level");
        return false;
    }
    XrGraphicsBindingD3D11KHR binding{XR_TYPE_GRAPHICS_BINDING_D3D11_KHR};
    binding.device = device;
    XrSessionCreateInfo sc{XR_TYPE_SESSION_CREATE_INFO};
    sc.systemId = sys;
    sc.next = &binding;
    CHECK_XR(xrCreateSession(inst,&sc,&session));
    XrReferenceSpaceCreateInfo space{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    space.poseInReferenceSpace.orientation.w = 1;
    space.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    CHECK_XR(xrCreateReferenceSpace(session,&space,&local));
    space.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    CHECK_XR(xrCreateReferenceSpace(session,&space,&view));
    uint32_t count=0;
    XrViewConfigurationView config[2]{{XR_TYPE_VIEW_CONFIGURATION_VIEW},{XR_TYPE_VIEW_CONFIGURATION_VIEW}};
    CHECK_XR(xrEnumerateViewConfigurationViews(inst,sys,stereoType,2,&count,config));
    if (count != 2) { vrLog("Two XR views required"); return false; }
    CHECK_XR(xrEnumerateSwapchainFormats(session,0,&count,nullptr));
    std::vector<int64_t> formats(count);
    CHECK_XR(xrEnumerateSwapchainFormats(session,count,&count,formats.data()));
    fmt=DXGI_FORMAT_UNKNOWN;
    for (auto f : {DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB,
                   DXGI_FORMAT_R8G8B8A8_UNORM,DXGI_FORMAT_B8G8R8A8_UNORM}) {
        if (std::find(formats.begin(),formats.end(),int64_t(f)) != formats.end()) {fmt=f; break;}
    }
    if (fmt==DXGI_FORMAT_UNKNOWN) {vrLog("No supported RGBA8/BGRA8 XR format"); return false;}
    for(int i=0;i<2;++i) {
        auto& e=eyes[i];
        const auto& c=config[i];
        e.w=std::min(int(c.maxImageRectWidth),int(std::lround(scale*c.recommendedImageRectWidth)));
        e.h=std::min(int(c.maxImageRectHeight),int(std::lround(scale*c.recommendedImageRectHeight)));
        XrSwapchainCreateInfo chain{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        chain.usageFlags=XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
        chain.format=fmt;
        chain.sampleCount=chain.faceCount=chain.arraySize=chain.mipCount=1;
        chain.width=e.w; chain.height=e.h;
        CHECK_XR(xrCreateSwapchain(session,&chain,&e.chain));
        CHECK_XR(xrEnumerateSwapchainImages(e.chain,0,&count,nullptr));
        if(!count) return false;
        e.images.assign(count,{XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR});
        CHECK_XR(xrEnumerateSwapchainImages(e.chain,count,&count,
            reinterpret_cast<XrSwapchainImageBaseHeader*>(e.images.data())));
        vrLog("XR eye %d: %dx%d, %u images, DXGI %d",i,e.w,e.h,count,int(fmt));
    }
    if (!actions.init(inst,session)) {vrLog("Controller actions unavailable, keyboard and mouse remain active");}
    return true;
}
bool Headset::events() {
    for(;;) {
        XrEventDataBuffer buffer{XR_TYPE_EVENT_DATA_BUFFER};
        auto r=xrPollEvent(inst,&buffer);
        if(r==XR_EVENT_UNAVAILABLE) return true;
        if(!ok(r,"xrPollEvent") || buffer.type==XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) return false;
        if(buffer.type!=XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) continue;
        auto& ev=reinterpret_cast<XrEventDataSessionStateChanged&>(buffer);
        if(ev.session!=session) continue;
        vrLog("XR state %d",int(ev.state));
        focus=ev.state==XR_SESSION_STATE_FOCUSED;
        if(ev.state==XR_SESSION_STATE_READY && !running) {
            XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};
            begin.primaryViewConfigurationType=stereoType;
            CHECK_XR(xrBeginSession(session,&begin));
            running=true;
        } else if(ev.state==XR_SESSION_STATE_STOPPING && running) {
            running=false;
            CHECK_XR(xrEndSession(session));
        } else if(ev.state==XR_SESSION_STATE_LOSS_PENDING || ev.state==XR_SESSION_STATE_EXITING) return false;
    }
}
bool Headset::begin(VrFrame& frame) {
    frame=VrFrame{};
    frame.render=false;
    if(!inst || lost || open) return false;
    if(!events()) { lost=true; return false; }
    if(!running) return false;
    XrFrameState fs{XR_TYPE_FRAME_STATE};
    XrFrameWaitInfo wait{XR_TYPE_FRAME_WAIT_INFO};
    XrFrameBeginInfo begin{XR_TYPE_FRAME_BEGIN_INFO};
    if(!ok(xrWaitFrame(session,&wait,&fs),"xrWaitFrame") ||
       !ok(xrBeginFrame(session,&begin),"xrBeginFrame")) {lost=true;return false;}
    open=true; canSubmit=false;
    predicted=fs.predictedDisplayTime;
    if(!fs.shouldRender) return true;
    XrViewLocateInfo li{XR_TYPE_VIEW_LOCATE_INFO};
    li.viewConfigurationType=stereoType;
    li.displayTime=predicted;
    li.space=local;
    XrViewState vs{XR_TYPE_VIEW_STATE};
    uint32_t n=0;
    constexpr auto good=XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_POSITION_VALID_BIT;
    if(XR_FAILED(xrLocateViews(session,&li,&vs,2,&n,views)) ||
       n!=2 || (vs.viewStateFlags&good)!=good) return true;
    XrSpaceLocation head{XR_TYPE_SPACE_LOCATION};
    constexpr auto valid=XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;
    if(XR_FAILED(xrLocateSpace(view,local,predicted,&head)) ||
       (head.locationFlags&valid)!=valid) return true;
    pose(frame.head,head.pose);
    for(int i=0;i<2;++i) {
        pose(frame.eye[i],views[i].pose);
        const auto& f=views[i].fov;
        frame.fov[i][0]=f.angleLeft; frame.fov[i][1]=f.angleRight;
        frame.fov[i][2]=f.angleUp; frame.fov[i][3]=f.angleDown;
    }
    frame.w=eyes[0].w;frame.h=eyes[0].h;
    frame.render=true; canSubmit=true;
    if(focus) actions.poll(local,predicted,frame);
    return true;
}
bool Headset::draw(int i,Stereo& renderer,const EyeView &params) {
    auto& e=eyes[i];
    uint32_t index=0;
    XrSwapchainImageAcquireInfo acq{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    CHECK_XR(xrAcquireSwapchainImage(e.chain,&acq,&index));
    XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wait.timeout=XR_INFINITE_DURATION;
    XrResult result;
    do {result=xrWaitSwapchainImage(e.chain,&wait);} while(result==XR_TIMEOUT_EXPIRED);
    if(!ok(result,"xrWaitSwapchainImage")) return false;
    bool done=index<e.images.size() && renderer.draw(e.images[index].texture,fmt,params);
    if(done && overlay && frameSource && hands && !overlay->draw(e.images[index].texture,fmt,*frameSource,i,*hands))
        vrLog("Glove overlay failed for eye %d",i);
    XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    CHECK_XR(xrReleaseSwapchainImage(e.chain,&release));
    return done;
}
void Headset::end(Stereo *renderer,const EyeView *params,Gloves *gloves,const VrFrame *frame,const GloveInfo *state) {
    if(!open) return;
    overlay=gloves; frameSource=frame; hands=state;
    XrCompositionLayerProjectionView pv[2]{};
    bool submit=canSubmit && renderer && params;
    for(int i=0;submit && i<2;++i) {
        if(!draw(i,*renderer,params[i])) { lost=true; submit=false; break; }
        pv[i].type=XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
        pv[i].pose=views[i].pose; pv[i].fov=views[i].fov;
        pv[i].subImage.swapchain=eyes[i].chain;
        pv[i].subImage.imageRect.extent={eyes[i].w,eyes[i].h};
    }
    overlay=nullptr;frameSource=nullptr;hands=nullptr;
    XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    layer.space=local; layer.viewCount=2; layer.views=pv;
    auto header=reinterpret_cast<const XrCompositionLayerBaseHeader*>(&layer);
    XrFrameEndInfo ei{XR_TYPE_FRAME_END_INFO};
    ei.displayTime=predicted;
    ei.environmentBlendMode=XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    ei.layerCount=submit?1:0; ei.layers=submit?&header:nullptr;
    open=false;
    if(!ok(xrEndFrame(session,&ei),"xrEndFrame")) lost=true;
}
void Headset::shutdown() {
    if(open) end();
    actions.shutdown();
    for(auto& e:eyes) { if(e.chain) xrDestroySwapchain(e.chain); e={}; }
    if(view) xrDestroySpace(view);
    if(local) xrDestroySpace(local);
    view=local=XR_NULL_HANDLE;
    if(session) xrDestroySession(session);
    session=XR_NULL_HANDLE;
    if(inst) xrDestroyInstance(inst);
    inst=XR_NULL_HANDLE;
    running=focus=false;
}

