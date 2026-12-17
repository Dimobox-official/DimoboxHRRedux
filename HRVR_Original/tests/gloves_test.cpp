// GPU-independent D3D11 test. Pass --bmp to write the simulated left-eye view.
#include "../src/gloves.hpp"
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
using Microsoft::WRL::ComPtr;

void vrLog(const char* fmt,...) {
    va_list args;
    va_start(args,fmt);
    std::vfprintf(stderr,fmt,args);
    va_end(args);
    std::fputc('\n',stderr);
}
static void check(bool result,const char* label) {
    if(!result) { std::fprintf(stderr,"FAILED: %s\n",label);std::exit(1); }
}
constexpr UINT W=960,H=640;
using Pixels=std::vector<uint32_t>;

static void bitmap(const Pixels& pixels,const char* path) {
    BITMAPFILEHEADER outer{};
    BITMAPINFOHEADER info{};
    outer.bfType=0x4d42;
    outer.bfOffBits=sizeof(outer)+sizeof(info);
    outer.bfSize=outer.bfOffBits+4*W*H;
    info.biSize=sizeof(info); info.biPlanes=1;
    info.biWidth=W; info.biHeight=-int(H); info.biBitCount=32;
    FILE* file=std::fopen(path,"wb");
    check(file!=nullptr,"open preview BMP");
    std::fwrite(&outer,sizeof outer,1,file); std::fwrite(&info,sizeof info,1,file);
    for(auto x:pixels) {
        uint32_t bgra=(x&0xff00ff00)|((x&0xff)<<16)|((x>>16)&0xff);
        std::fwrite(&bgra,sizeof bgra,1,file);
    }
    check(!std::fclose(file),"close preview BMP");
}

int main(int argc,char** argv) {
    bool save=argc>1&&std::strcmp(argv[1],"--bmp")==0;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    check(SUCCEEDED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,
        D3D11_SDK_VERSION,&device,nullptr,&ctx)),"D3D11 WARP");
    Gloves gloves;
    check(gloves.init(device.Get(),".."),"compile glove shaders on WARP");
    check(gloves.hasHero(),"Fletcher mesh, skeleton, original materials and GPU skinning available");
    constexpr auto fmt=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width=W; desc.Height=H; desc.Format=fmt;
    desc.ArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
    desc.BindFlags=D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> target,read;
    ComPtr<ID3D11RenderTargetView> view;
    check(SUCCEEDED(device->CreateTexture2D(&desc,nullptr,&target)),"target");
    check(SUCCEEDED(device->CreateRenderTargetView(target.Get(),nullptr,&view)),"view");
    desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;
    desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    check(SUCCEEDED(device->CreateTexture2D(&desc,nullptr,&read)),"readback");

    VrFrame f;
    f.head.ok=true;
    for(int h=0;h<2;++h) {
        float s=h?1.f:-1.f;
        f.eye[h].ok=true;
        f.eye[h].p[0]=s*.032f;
        f.fov[h][0]=-std::atan(.6f);f.fov[h][1]=std::atan(.6f);
        f.fov[h][2]=std::atan(.4f);f.fov[h][3]=-std::atan(.4f);
        f.hand[h].grip=VrPose{{s*.104f,.016f,-.41f},{s*.70710678f,0,.70710678f,0},false};
    }
    GloveInfo info;
    info.health=78; info.armor=94; info.ammo=250;
    info.ammoFraction=.62f; info.xpFraction=.44f;
    D3D11_VIEWPORT original{7,11,101,103,0,1};
    ctx->RSSetViewports(1,&original);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    auto render=[&](int eye=0){
        const float bg[]={.002f,.004f,.009f,1};
        ctx->ClearRenderTargetView(view.Get(),bg);
        check(gloves.draw(target.Get(),fmt,f,eye,info),"glove draw");
        ctx->CopyResource(read.Get(),target.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check(SUCCEEDED(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&mapped)),"read target");
        Pixels pixels(W*H);
        for(unsigned y=0;y<H;++y)
            std::memcpy(&pixels[y*W],static_cast<const unsigned char*>(mapped.pData)+mapped.RowPitch*y,W*4);
        ctx->Unmap(read.Get(),0);
        return pixels;
    };
    auto changed=[](const Pixels& a,const Pixels& b) {
        unsigned n=0;
        for(size_t i=0;i<a.size();++i) if(a[i]!=b[i]) ++n;
        return n;
    };
    Pixels clear=render();
    check(std::count(clear.begin(),clear.end(),clear[0])==W*H,"tracking loss leaves background untouched");
    info.achievementAge=1.f;info.achievementIndex=19518898;info.achievementStars=2;
    auto notice=render();
    check(changed(notice,clear)>5000,"achievement shown independently of hand tracking");
    check(changed(notice,render(1))>900,"notification stereo disparity");
    info.english=true;
    check(changed(notice,render())>250,"English notification");
    info.english=false;
    info.achievementIndex=31176995;
    check(changed(notice,render())>160,"localized title comes from the game archives");
    info.achievementAge=3.1f;
    check(clear==render(),"notification timeout");
    info.achievementIndex=0;
    info.terminal=1;
    auto instructions=render();
    check(changed(instructions,clear)>3000,"terminal controls visible");
    info.terminal=2;
    check(changed(instructions,render())>500,"confirm prompt");
    info.terminal=3;
    check(changed(instructions,render())>500,"pointing away");
    info.terminal=0;
    f.hand[0].grip.ok=f.hand[1].grip.ok=true;
    auto open=render();
    unsigned active=changed(open,clear);
    check(active>10000&&active<W*H/2&&open[0]==clear[0],"hands visible, surrounding scene preserved");
    if(save) bitmap(open,"build/gloves-open.bmp");
    auto other=render(1);
    auto center=[&](const Pixels& a) {
        double sx=0,n=0;
        for(unsigned i=0;i<a.size();++i) if(a[i]!=clear[i]) {sx+=i%W;++n;}
        return sx/n;
    };
    auto disparity=center(open)-center(other);
    check(disparity>90 && disparity<165,"stereo parallax");
    info.health=12;info.armor=0;info.ammo=22;
    check(changed(open,render())>250,"HUD updates visible on wrist facing viewer");
    f.hand[0].grip.q[0]*=-1;
    auto turned=render();
    info.health=78;info.armor=94;info.ammo=250;
    check(turned==render(),"HUD hidden when wrist faces away");
    f.hand[0].grip.q[0]*=-1;
    f.hand[1].squeeze=1;
    auto pointing=render();
    check(changed(open,pointing)>3000,"three curled fingers");
    f.hand[1].trigger=1;
    auto fist=render();
    check(changed(pointing,fist)>1000,"index and thumb close into fist");
    f.hand[0].idxTouch=f.hand[0].thumbTouch=true;
    f.hand[0].squeeze=.72f;
    if(save) bitmap(render(),"build/gloves-fist.bmp");
    f.hand[0].idxTouch=f.hand[0].thumbTouch=false;
    f.hand[0].squeeze=0;
    info.heldMask=2;
    check(changed(fist,render())>1300,"held object grip");
    info.heldMask=0;info.slot=1;info.mainHand=1;info.twoHand=true;
    auto two=render();
    check(changed(open,two)>3000,"two-hand grip");
    // Look down towards the right hip. A shoulder holster is behind us.
    auto oldEye=f.eye[0];
    f.eye[0].q[0]=-.70710678f;f.eye[0].q[3]=.70710678f;
    auto waist=render();
    info.nearSlot[1]=1;
    check(changed(waist,render())>200,"holster cue");
    f.eye[0]=oldEye;
    // Both eyes see the same wheel in room space. Centre it over a normally
    // held controller, with its closed fingers below the readable part.
    f.hand[0].grip.ok=false;
    f.hand[1].grip=VrPose{{.050f,-.132f,-.334f},{0,0,0,1},true};
    info=GloveInfo{};
    info.slot=2;info.modeMask=31;info.modeCurrent=4;info.modeSelected=2;
    auto closed=render();
    info.wheel=true;
    auto modes=render();
    if(save) bitmap(modes,"build/gloves-wheel.bmp");
    if(save) {
        info.health=78;info.armor=94;info.ammo=250;
        info.ammoFraction=.62f; info.xpFraction=.44f;
        f.hand[0].grip.ok=true;
        const auto initialGrip=f.hand[0].grip;
        f.hand[0].grip.p[0]=-.117f;
        f.hand[0].grip.p[2]=-.54f;
        f.hand[0].squeeze=.20f;
        f.hand[0].trigger=.32f;
        f.hand[1].grip.p[0]=.067f;
        f.hand[1].grip.p[1]=-.078f;
        bitmap(render(),"build/fletcher-wheel.bmp");
        info.wheel=false;info.slot=0;
        f.hand[1].grip.ok=false;
        info.achievementIndex=19518898;info.achievementAge=1.f;
        info.terminal=2;info.skillPoints=3;info.hudTimeMs=500;
        bitmap(render(),"build/gloves-interface.bmp");
        info.wheel=true;info.slot=2;f.hand[1].grip.ok=true;
        info.achievementIndex=info.terminal=info.skillPoints=0;
        info.hudTimeMs=0;
        info.health=info.armor=info.ammo=-1;
        f.hand[0].grip=initialGrip; f.hand[0].grip.ok=false;
        f.hand[0].squeeze=f.hand[0].trigger=0;
        f.hand[1].grip.p[0]=.050f; f.hand[1].grip.p[1]=-.132f;
    }
    info.english=true;
    check(changed(modes,render())>500,"translated weapon names");
    info.english=false;
    check(changed(closed,modes)>75000,"weapon mode wheel");
    check(changed(modes,render(1))>20000,"wheel stereo parallax");
    info.modeSelected=3;
    check(changed(modes,render())>4200,"thumbstick highlight");
    info.modeSelected=2;info.modeCurrent=1;
    check(changed(modes,render())>500,"current changes independently of selection");
    info.slot=1;info.modeMask=0x15;info.modeSelected=3;
    auto sparse=render();
    if(save) bitmap(sparse,"build/gloves-wheel-cln.bmp");
    info.modeSelected=2;
    auto hidden=render();
    check(changed(sparse,hidden)>1500,"available modes include nonconsecutive IDs");
    info.modeSelected=4;
    check(hidden==render(),"locked modes have no slot");
    info.modeMask=0;
    auto none=render();
    info.wheel=false;
    check(none==render(),"empty wheel hidden");
    info.wheel=true; info.slot=3;info.modeMask=31;
    auto blade=render();
    info.wheel=false;
    check(blade==render(),"sword hides wheel");
    check(changed(blade,clear)>5000,"katana grip stays visible");
    if(save) bitmap(blade,"build/gloves-blade.bmp");
    info.wheel=true; info.slot=2; info.nearSlot[0]=1;info.nearSlot[1]=2;
    f.hand[0].grip.ok=true;
    info.ammo=8888;info.health=88;info.armor=88;
    check(changed(render(),clear)>60000,"full wheel plus hands, holsters, wrist display");
    f.hand[0].grip.ok=f.hand[1].grip.ok=false;
    check(render()==clear,"tracking loss hides hands");
    UINT count=1;
    D3D11_VIEWPORT after{}; ctx->RSGetViewports(&count,&after);
    D3D11_PRIMITIVE_TOPOLOGY topology;
    ctx->IAGetPrimitiveTopology(&topology);
    check(count==1&&after.Width==101&&after.TopLeftY==11&&topology==D3D11_PRIMITIVE_TOPOLOGY_POINTLIST,"context state preserved");
    check(!gloves.draw(target.Get(),fmt,f,-1,info),"bad eye rejected");
    gloves.shutdown();
    check(!gloves.draw(target.Get(),fmt,f,1,info),"shutdown");
    std::printf("Gloves WARP passed. %u covered pixels, %.1f px stereo disparity. HUD, poses, holster and render state OK.\n",
        active,disparity);
}
