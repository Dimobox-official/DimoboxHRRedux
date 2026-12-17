// Dimobox original-game VR. The isolated ReShade profile loads this add-on.
#include "controls.hpp"
#include <reshade.hpp>
#include <wrl/client.h>
#include <cstdio>
#include <cstdarg>
#include <memory>
#include <cstring>

void vrLog(const char *fmt,...) {
    char text[1024]{};
    va_list args;
    va_start(args,fmt);
    vsnprintf(text,sizeof text,fmt,args);
    va_end(args);
    reshade::log::message(reshade::log::level::info,text);
    if(auto file=fopen("DimoboxVR.log","a")) {
        fprintf(file,"%llu  %s\n",(unsigned long long)GetTickCount64(),text);
        fclose(file);
    }
}
namespace {
using Microsoft::WRL::ComPtr;
using Runtime=reshade::api::effect_runtime;
extern "C" uint64_t reduxBackBuffer(Runtime *);
extern "C" uint64_t reduxDepth(Runtime *);
struct Bridge {
    Runtime* owner{};
    ID3D11Device* device{};
    Stereo renderer;
    Gloves gloves;
    bool mod=false,flat=false;
    bool showGloves=false, demo=false, toggle=false;
    ULONGLONG started=0;
    Controls controls;
    Headset headset;
    ComPtr<ID3D11Texture2D> half;
    int depth=-1;
    unsigned frames=0;
    bool xr=false, preview=false, previous=false, succeeded=false, failed=false;

    bool start(Runtime *rt,bool emulate) {
        owner=rt;
        preview=emulate;
        device=reinterpret_cast<ID3D11Device*>(rt->get_device()->get_native());
        controls.settings.load();
        mod=mods::enabled();flat=mod && !preview && GetEnvironmentVariableW(L"DIMOBOX_MOD_FLAT",nullptr,0)>0;
        vrLog("Dimobox Redux 0.5.1  D3D11  mode=%s",flat?"Mods PC":preview?"SBS preview":"OpenXR");
        if(!device || (!flat && !renderer.init(device))) return false;
        started=GetTickCount64();
        showGloves=(flat || controls.settings.gloves) && gloves.init(device,".",flat);
        if(mod)controls.startMods(device,flat,showGloves && gloves.hasHl2());
        controls.motion.overlay=showGloves && gloves.hasKatana();
        controls.motion.gunOverlay=showGloves && gloves.hasFirearms();
        if(!showGloves) vrLog("Gloves disabled, using tracking markers");
        if(!preview && !flat) {
            xr=headset.init(device,controls.settings.scale);
            if(!xr) {
                headset.shutdown();
                vrLog("Headset unavailable. The original game stays on the monitor.");
                return false;
            }
        }
        return true;
    }
    void stop() {
        controls.suspend();
        headset.shutdown();
        half.Reset();
        gloves.shutdown();
        renderer.shutdown();
        vrLog("Bridge closed after %u frames",frames);
    }
    // Test poses only. Never send a simulated action to the original game.
    bool previewHands(ID3D11Texture2D* dest, DXGI_FORMAT fmt, const EyeView& eye, int i,float t) {
        VrFrame f;
        f.head.ok=f.eye[i].ok=true;
        f.eye[i].p[0]=i?.032f:-.032f;
        f.fov[i][0]=eye.left; f.fov[i][1]=eye.right;
        f.fov[i][2]=eye.up; f.fov[i][3]=eye.down;
        for(int h=0;h<2;++h) {
            float s=h?1.f:-1.f;
            auto& hand=f.hand[h];
            hand.grip=VrPose{{s*.135f,-.046f+.017f*std::sin(t*3+s),-.275f},
                             {s*.70710678f,0,.70710678f,0},true};
            hand.squeeze=std::clamp(2.f*std::sin(t*1.570796f+s),0.f,1.f);
            hand.trigger=std::clamp(2.f*std::sin(t*.785398f+s),0.f,1.f);
            hand.idxTouch=hand.trigger>.1f;
            hand.thumbTouch=hand.squeeze>.5f;
        }
        GloveInfo info;
        info.english=controls.settings.english;
        info.health=78;info.armor=94;info.ammo=250;
        info.skillPoints=3;info.hudTimeMs=1+uint64_t(t*1000);
        if(t<3.f) {
            info.achievementIndex=19518898;
            info.achievementAge=t;
        } else if(t>=16.f) {
            info.terminal=t<18.f?1:2;
            return gloves.draw(dest,fmt,f,i,info);
        }
        info.ammoFraction=.65f;info.xpFraction=.44f;
        if(t>=12.f && gloves.hasKatana()) {
            using motion::operator-;
            using motion::operator*;
            info.slot=3;info.drawBlade=true;info.twoHand=true;
            auto axis=motion::unit({-.85f,.42f+.18f*std::sin(t*3.f),-.2f});
            tracking::Vec palm{.29f,-.175f,-.43f};
            f.hand[1].grip=motion::basis(palm,axis,{0,0,1});
            palm=palm-axis*.115f;
            f.hand[0].grip=motion::basis(palm,axis,{0,0,1});
        } else if(t>=7.f && gloves.hasFirearms()) {
            info.drawGun=info.twoHand=true;
            info.slot=t<9.5f?1:2;
            info.modeCurrent=1+int((t-7.f)*2)%5;
            info.shotAge=std::fmod(t,.5f);
            f.hand[1].grip.p[0]=.17f;f.hand[1].grip.p[1]=-.134f;f.hand[1].grip.p[2]=-.34f;
            motion::Motion sample;
            sample.info=info;
            auto& h=sample.hands[1];
            h.valid=true;
            h.dir=motion::unit({-.71f,.06f*std::sin(t*4.f),-.64f});
            h.up={0,1,0};
            sample.fitToGun(f);
        } else if(t>=3.f) {
            f.hand[1].aim=VrPose{{.066f,-.076f,-.264f},{0,0,0,1},true};
            info.wheel=true; info.slot=t<5.f?1:2;
            info.modeMask=31;info.modeCurrent=1;
            info.modeSelected=1+int((t-3.f)*2)%5;
        }
        return gloves.draw(dest,fmt,f,i,info);
    }
    // Side-by-side preview exercises the same capture and renderer without an XR runtime.
    bool monitor(ID3D11Texture2D *source,const D3D11_TEXTURE2D_DESC& src,float aspect) {
        if(src.Width<2) return false;
        DXGI_FORMAT fmt;
        switch(src.Format) {
            case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
            case DXGI_FORMAT_B8G8R8A8_TYPELESS: fmt=DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;break;
            default: fmt=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;break;
        }
        if(!half) {
            D3D11_TEXTURE2D_DESC t{};
            t.Width=src.Width/2;t.Height=src.Height;
            t.ArraySize=t.MipLevels=t.SampleDesc.Count=1;
            t.Format=fmt;
            t.BindFlags=D3D11_BIND_RENDER_TARGET;
            if(FAILED(device->CreateTexture2D(&t,nullptr,&half))) return false;
        }
        ComPtr<ID3D11DeviceContext> ctx;
        device->GetImmediateContext(&ctx);
        float vfov=controls.settings.vfov;
        float v=vfov/(tracking::deg*2);
        // Keep the game proportions, letterbox when necessary.
        float h=std::atan(std::tan(v)*aspect);
        float y=std::atan(std::tan(v)*2);
        float demoTime=float((GetTickCount64()-started)%20000)*.001f;
        for(int i=0;i<2;++i) {
            EyeView eye{-h,h,y,-y,(i?-1.f:1.f)*controls.settings.separation,vfov,0,false};
            if(!renderer.draw(half.Get(),fmt,eye)) return false;
            if(demo && showGloves && !previewHands(half.Get(),fmt,eye,i,demoTime)) return false;
            ctx->CopySubresourceRegion(source,0,i*(src.Width/2),0,0,half.Get(),0,nullptr);
        }
        return true;
    }
    bool capture(ID3D11Texture2D *source, const D3D11_TEXTURE2D_DESC& desc) {
        auto z=reinterpret_cast<ID3D11ShaderResourceView*>(reduxDepth(owner));
        if(!renderer.capture(source,z)) return false;
        int now=renderer.hasDepth();
        if(depth!=now) {
            depth=now;
            vrLog("Frame %ux%u DXGI %d depth=%s",desc.Width,desc.Height,int(desc.Format),now?"valid":"unavailable (mono)");
        }
        return true;
    }
    void present() {
        if(failed) return;
        ++frames;
        auto hwnd=static_cast<HWND>(owner->get_hwnd());
        auto color=reinterpret_cast<ID3D11Texture2D*>(reduxBackBuffer(owner));
        if(!color) return;
        D3D11_TEXTURE2D_DESC desc{};
        color->GetDesc(&desc);
        if(!desc.Width || !desc.Height) return;
        float aspect=float(desc.Width)/float(desc.Height);
        bool here=hwnd && GetForegroundWindow()==hwnd && !IsIconic(hwnd);
        if(flat) {
            controls.stepFlat(here,headset.actions,owner);
            const auto& info=controls.motion.info;
            if(here && info.hl2Weapon && showGloves){
                VrFrame f;
                f.head.ok=f.eye[0].ok=true;
                float t=std::max(std::tan(44.f*.008726646f),.56f/aspect);
                f.fov[0][1]=std::atan(t*aspect);f.fov[0][0]=-f.fov[0][1];
                f.fov[0][2]=std::atan(t);f.fov[0][3]=-f.fov[0][2];
                auto fmt=desc.Format;
                if(fmt==DXGI_FORMAT_R8G8B8A8_TYPELESS)fmt=DXGI_FORMAT_R8G8B8A8_UNORM;
                if(fmt==DXGI_FORMAT_B8G8R8A8_TYPELESS)fmt=DXGI_FORMAT_B8G8R8A8_UNORM;
                if(!gloves.draw(color,fmt,f,0,info)) {
                    vrLog("Flat weapon render failed, disabling arsenal");
                    controls.options.hl2=controls.options.assetsHL2=false;
                } else if(!succeeded){
                    succeeded=true;vrLog("First flat viewmodel rendered");
                }
            }
            controls.drawMods(owner,color,hwnd);
            return;
        }
        if(preview) {
            bool handKey=here && (GetAsyncKeyState(VK_F10)&0x8000);
            if(handKey && !toggle) demo=!demo;
            toggle=handKey;
            bool key=here && (GetAsyncKeyState(VK_F9)&0x8000);
            if(key && !previous) controls.mode=1-controls.mode;
            previous=key;
            if(controls.mode) return;
            if(!capture(color,desc) || !monitor(color,desc,aspect)) {
                failed=true;
                vrLog("SBS rendering failed");
            } else if(!succeeded) {
                succeeded=true;
                vrLog("SBS first pair rendered");
                if(demo && showGloves) vrLog("Both gloves rendered in preview: %s",gloves.hasHero()?"Fletcher":"procedural fallback");
            }
            return;
        }
        VrFrame f;
        if(!headset.begin(f)) {
            controls.suspend();
            if(headset.ended()) {failed=true;headset.shutdown();}
            return;
        }
        if(mod && f.render)controls.drawMods(owner,color,hwnd);
        if(!f.render || !capture(color,desc)) {
            controls.suspend();
            headset.end();
            return;
        }
        EyeView eyes[2]{};
        eyes[0].menu=true;
        if(here && headset.focused()) controls.step(hwnd,f,headset.actions,aspect,eyes[0]);
        else controls.suspend();
        eyes[1]=eyes[0];
        float sep=tracking::separation(f)*controls.settings.separation;
        for(int i=0;i<2;++i) {
            auto& e=eyes[i];
            e.shift=i?-sep:sep;
            if(e.menu) e.panel=controls.mainScreen.forEye(f.eye[i]);
            e.vfov=controls.settings.vfov;
            e.left=f.fov[i][0];e.right=f.fov[i][1];e.up=f.fov[i][2];e.down=f.fov[i][3];
            if(here && headset.focused() && !showGloves && controls.settings.markers)
                for(int h=0;h<2;++h) tracking::marker(f.eye[i],f.hand[h],e.hands[h]);
        }
        GloveInfo display=controls.motion.info;
        if(eyes[0].menu) display=GloveInfo{};
        else if(display.terminal) {
            // Restore free hand poses so the gun cannot obscure the terminal.
            display.drawGun=display.drawBlade=display.twoHand=display.wheel=display.arsenal=false;
            display.hl2Weapon=0;
        }
        else {
            controls.motion.fitToHandle(f);
            controls.motion.fitToGun(f);
        }
        display.english=controls.settings.english;
        display.hudTimeMs=GetTickCount64();
        headset.end(&renderer,eyes,showGloves && here && headset.focused()?&gloves:nullptr,&f,&display);
        if(!succeeded && !headset.ended()) {
            vrLog("First XR projection submitted");
            succeeded=true;
        }
    }
};
std::unique_ptr<Bridge> bridge;
bool preview=false, enabled=false, handDemo=false;
void onFrame(Runtime *rt) {
    if(!enabled || rt->get_device()->get_api()!=reshade::api::device_api::d3d11 || !rt->get_hwnd()) return;
    if(!bridge) {
        bridge=std::make_unique<Bridge>();
        bridge->demo=handDemo;
        bridge->failed=!bridge->start(rt,preview);
    }
    if(bridge->owner==rt) bridge->present();
}
void onDestroy(Runtime *rt) {
    if(bridge && bridge->owner==rt) {
        bridge->stop();
        bridge.reset();
    }
}
}
extern "C" {
__declspec(dllexport) const char *NAME="Dimobox HR Redux VR";
__declspec(dllexport) const char *DESCRIPTION="Original x64 OpenXR and stereoscopic preview";
__declspec(dllexport) bool AddonInit(HMODULE self,HMODULE host) {
    if(!reshade::register_addon(self,host)) return false;
    char mode[32]{};
    GetEnvironmentVariableA("DIMObox_HRVR",mode,sizeof mode);
    handDemo=std::strcmp(mode,"hands")==0;
    preview=handDemo || std::strcmp(mode,"preview")==0;
    enabled=preview || std::strcmp(mode,"openxr")==0 || (mods::enabled() && std::strcmp(mode,"mods")==0);
    if(enabled) {
        if(auto log=fopen("DimoboxVR.log","w")) fclose(log);
        vrLog("ReShade callback registered");
        reshade::register_event<reshade::addon_event::reshade_present>(onFrame);
        reshade::register_event<reshade::addon_event::destroy_effect_runtime>(onDestroy);
    }
    return true;
}
__declspec(dllexport) void AddonUninit(HMODULE self,HMODULE host) {
    if(bridge) onDestroy(bridge->owner);
    if(enabled) {
        reshade::unregister_event<reshade::addon_event::reshade_present>(onFrame);
        reshade::unregister_event<reshade::addon_event::destroy_effect_runtime>(onDestroy);
    }
    reshade::unregister_addon(self,host);
}
}


