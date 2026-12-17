// From HRVR_Original, pass optional PC and headset contact-sheet BMP paths.
#include "hl2_models.hpp"
#include "hero.hpp"
#include "motion.hpp"
#include <wrl/client.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <vector>
using Microsoft::WRL::ComPtr;

void vrLog(const char* fmt,...) {
    va_list args;
    va_start(args,fmt);std::vfprintf(stderr,fmt,args);va_end(args);
    std::fputc('\n',stderr);
}
static void check(bool result,const char* name) {
    if(!result) { std::fprintf(stderr,"FAILED: %s\n",name);std::exit(1); }
}
constexpr UINT W=448,H=252;
struct Frame {
    int pixels=0;
    std::vector<uint32_t> bgra;
};
struct Sheet {
    std::vector<uint32_t> image=std::vector<uint32_t>(16*W*H,0xff121820);
    void add(int i,const Frame& frame) {
        for(UINT y=0;y<H-1;++y) {
            auto* p=image.data()+(H*(i/4)+y)*4*W+(i%4)*W;
            std::copy_n(frame.bgra.data()+y*W,W-1,p);
        }
    }
    void save(const char* path) {
        BITMAPFILEHEADER outer{};
        BITMAPINFOHEADER info{};
        outer.bfType=0x4d42;
        outer.bfOffBits=sizeof(outer)+sizeof(info);
        outer.bfSize=outer.bfOffBits+DWORD(4*image.size());
        info.biSize=sizeof(info);info.biPlanes=1;
        info.biWidth=W*4;info.biHeight=-int(H*4);info.biBitCount=32;
        FILE* file=std::fopen(path,"wb");
        check(file!=nullptr,"open preview BMP");
        std::fwrite(&outer,sizeof outer,1,file);std::fwrite(&info,sizeof info,1,file);
        check(std::fwrite(image.data(),4,image.size(),file)==image.size(),"write BMP");
        check(!std::fclose(file),"close preview BMP");
    }
};

int main(int argc,char** argv) {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx,deferred;
    check(SUCCEEDED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,
        D3D11_SDK_VERSION,&device,nullptr,&ctx)),"D3D11 WARP");
    check(SUCCEEDED(device->CreateDeferredContext(0,&deferred)),"deferred context");
    Hl2Models guns;
    check(!guns.init(device.Get(),"missing-directory")&&!guns.has(1),"absent pack");
    check(guns.init(device.Get(),".."),"HVM and HVA models, skins, shaders");
    check(!guns.has(0)&&!guns.has(14)&&!guns.has(-1),"invalid slot IDs");
    Hero hero;
    check(hero.init(device.Get(),".."),"Fletcher mesh");

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width=W;desc.Height=H;desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    desc.ArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
    desc.BindFlags=D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> target,read,depth;
    ComPtr<ID3D11RenderTargetView> view;
    ComPtr<ID3D11DepthStencilView> dsv;
    check(SUCCEEDED(device->CreateTexture2D(&desc,nullptr,&target)),"target");
    check(SUCCEEDED(device->CreateRenderTargetView(target.Get(),nullptr,&view)),"view");
    desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;
    desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    check(SUCCEEDED(device->CreateTexture2D(&desc,nullptr,&read)),"readback");
    desc.Usage=D3D11_USAGE_DEFAULT;desc.BindFlags=D3D11_BIND_DEPTH_STENCIL;
    desc.Format=DXGI_FORMAT_D32_FLOAT;desc.CPUAccessFlags=0;
    check(SUCCEEDED(device->CreateTexture2D(&desc,nullptr,&depth)),"depth");
    check(SUCCEEDED(device->CreateDepthStencilView(depth.Get(),nullptr,&dsv)),"depth view");
    ComPtr<ID3D11RasterizerState> raster;
    D3D11_RASTERIZER_DESC rs{};
    rs.FillMode=D3D11_FILL_SOLID;rs.CullMode=D3D11_CULL_NONE;rs.DepthClipEnable=TRUE;
    check(SUCCEEDED(device->CreateRasterizerState(&rs,&raster)),"rasterizer");
    ComPtr<ID3D11Buffer> camera;
    D3D11_BUFFER_DESC b{};b.ByteWidth=64;b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    check(SUCCEEDED(device->CreateBuffer(&b,nullptr,&camera)),"camera");
    VrFrame f{};
    GloveInfo info;
    f.head.ok=true;
    auto render=[&](int side=0,float z=1.f,bool hand=false) {
        const float tangent=info.flat?std::tan(22.f/tracking::deg):.53f;
        const float shift=info.flat?0:side?.032f:-.032f;
        float c[16]={shift,0,0,float(H)/(W*tangent), 1,0,0,1.f/tangent, 0,1,0,0, 0,0,-1,0};
        const float bg[]={.002f,.004f,.009f,1};
        D3D11_VIEWPORT viewport{0,0,float(W),float(H),0,1};
        deferred->ClearRenderTargetView(view.Get(),bg);
        deferred->ClearDepthStencilView(dsv.Get(),D3D11_CLEAR_DEPTH,z,0);
        deferred->OMSetRenderTargets(1,view.GetAddressOf(),dsv.Get());
        deferred->RSSetState(raster.Get());
        deferred->RSSetViewports(1,&viewport);
        deferred->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        deferred->UpdateSubresource(camera.Get(),0,nullptr,c,0,0);
        deferred->VSSetConstantBuffers(0,1,camera.GetAddressOf());
        if(hand) {
            hero.draw(deferred.Get(),f,info.mainHand,info,true);
            if(info.twoHand) hero.draw(deferred.Get(),f,1-info.mainHand,info,true);
        }
        guns.draw(deferred.Get(),f,info,true);
        ComPtr<ID3D11CommandList> cmds;
        check(SUCCEEDED(deferred->FinishCommandList(FALSE,&cmds)),"record eye");
        ctx->ExecuteCommandList(cmds.Get(),TRUE);
        ctx->CopyResource(read.Get(),target.Get());
        D3D11_MAPPED_SUBRESOURCE map{};
        check(SUCCEEDED(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&map)),"read eye");
        Frame result;
        result.bgra.reserve(W*H);
        for(UINT y=0;y<H;++y) {
            const auto* row=reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(map.pData)+y*map.RowPitch);
            result.bgra.insert(result.bgra.end(),row,row+W);
            for(UINT x=0;x<W;++x) if(row[x]!=result.bgra[0]) ++result.pixels;
        }
        ctx->Unmap(read.Get(),0);
        return result;
    };
    Sheet desktop,vr;
    for(int id=1;id<=13;++id) {
        check(guns.has(id),"complete collection");
        info={};info.hl2Weapon=id;info.hudTimeMs=2000*id;
        info.flat=true;
        render(); // let the draw animation finish before sampling the idle pose
        info.hudTimeMs+=1500;
        Frame pc=render();
        desktop.add(id-1,pc);
        info.shotAge=.032f;
        Frame shot=render();
        if(id==1) desktop.add(13,shot);
        info.shotAge=10;
        if(id<=7) {
            info.reloadProgress=.46f;
            auto reloading=render();
            check(pc.bgra!=reloading.bgra,"flat reload animation");
            if(id==2||id==5) desktop.add(id==2?14:15,reloading);
            info.reloadProgress=-1;
        }
        float length=guns.muzzle(id);
        bool club=id==9||id==12;
        float distance=std::max(id==7?.72f:.32f,length*1.14f);
        tracking::Vec palm{-.032f-.33f*length,-.024f,-distance};
        auto& main=f.hand[1];
        main.aim=motion::basis(palm,{1,0,0},{0,1,0});
        main.grip=club?main.aim:motion::basis(palm,{.13f,1,0},{-1,.13f,0});
        info.flat=false;info.slot=club?3:1;info.drawGun=!club;
        info.twoHand=motion::frontGrip(info.slot,id).reach>0;
        motion::Motion pose;
        pose.info=info;
        pose.hands[1].valid=true;
        pose.hands[1].dir={1,0,0};
        f.hand[0].grip=main.grip;
        pose.fitToGun(f);
        auto left=render(),right=render(1);
        vrLog("HL2 %02d PC %d (%d firing) XR %d / %d",id,pc.pixels,shot.pixels,left.pixels,right.pixels);
        vr.add(id-1,render(0,1.f,true));
        if(id<=7) {
            info.reloadProgress=.46f;
            auto reloading=render();
            check(reloading.pixels>150,"XR reload keeps receiver tracked");
            info.reloadProgress=-1;
        }
        if(id==1||id==4||id==5) {
            info.shotAge=.013f;
            auto heated=render(0,1.f,true);
            vr.add(id==1?13:id==4?14:15,heated);
            check(!render(0,.1f).pixels,"shared depth occludes flash");
        }
        check(pc.pixels>150 && pc.bgra!=shot.bgra,"flat mesh and firing animation");
        check(left.pixels>150 && right.pixels>150 && left.bgra!=right.bgra,"stereo projection");
        check(!render(0,.1f).pixels,"shared depth");
    }
    if(argc>1) desktop.save(argv[1]);
    if(argc>2) vr.save(argv[2]);
    info.mainHand=0;
    check(render().pixels>100,"left hand");
    f.hand[0].grip.ok=false;
    check(!render().pixels,"lost tracking");
    info.flat=true;info.terminal=1;
    check(!render().pixels,"terminal");
    info.terminal=0;info.hl2Weapon=0;
    check(!render().pixels,"stock pass");
    vrLog("HL2 WARP passed");
}
