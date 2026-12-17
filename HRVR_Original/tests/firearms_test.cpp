// Run from HRVR_Original with the original archives in its parent directory.
// Optional arguments name the CLN and NRG preview BMPs with both hands.
#include "../src/firearms.hpp"
#include "../src/hero.hpp"
#include "../src/motion.hpp"
#include <wrl/client.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
using Microsoft::WRL::ComPtr;

void vrLog(const char* fmt,...) {
    va_list args;
    va_start(args,fmt); std::vfprintf(stderr,fmt,args); va_end(args);
    std::fputc('\n',stderr);
}
static void check(bool result,const char* name) {
    if(!result) { std::fprintf(stderr,"FAILED: %s\n",name);std::exit(1); }
}
constexpr UINT W=1024,H=400;
struct Frame {
    int left=int(W),right=-1,pixels=0,glow=0;
    std::vector<uint32_t> bgra;
    void save(const char* path) {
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
        check(std::fwrite(bgra.data(),sizeof(uint32_t),bgra.size(),file)==bgra.size(),"write BMP");
        check(!std::fclose(file),"close preview BMP");
    }
};

int main(int argc,char** argv) {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx,deferred;
    check(SUCCEEDED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,
        D3D11_SDK_VERSION,&device,nullptr,&ctx)),"D3D11 WARP");
    check(SUCCEEDED(device->CreateDeferredContext(0,&deferred)),"deferred context");
    Firearms guns;
    check(guns.init(device.Get(),".."),"CLN and NRG meshes, maps, clips, shaders");
    Hero hero;
    check(hero.init(device.Get(),".."),"Fletcher hand geometry and materials");

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width=W; desc.Height=H; desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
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
    desc.Usage=D3D11_USAGE_DEFAULT; desc.BindFlags=D3D11_BIND_DEPTH_STENCIL;
    desc.Format=DXGI_FORMAT_D32_FLOAT; desc.CPUAccessFlags=0;
    check(SUCCEEDED(device->CreateTexture2D(&desc,nullptr,&depth)),"depth");
    check(SUCCEEDED(device->CreateDepthStencilView(depth.Get(),nullptr,&dsv)),"depth view");
    ComPtr<ID3D11RasterizerState> raster;
    D3D11_RASTERIZER_DESC rs{};
    rs.FillMode=D3D11_FILL_SOLID; rs.CullMode=D3D11_CULL_NONE; rs.DepthClipEnable=TRUE;
    check(SUCCEEDED(device->CreateRasterizerState(&rs,&raster)),"rasterizer");
    ComPtr<ID3D11Buffer> camera;
    D3D11_BUFFER_DESC b{};b.ByteWidth=64;b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    check(SUCCEEDED(device->CreateBuffer(&b,nullptr,&camera)),"camera");

    VrFrame f{};
    motion::Motion input;
    auto& info=input.info;
    f.head.ok=true;
    input.hands[1].valid=true;
    input.hands[1].dir={1,0,0};
    info.slot=1;info.drawGun=true; info.modeCurrent=1;
    f.hand[1].grip=VrPose{{-.23f,-.125f,-.89f},{0,0,0,1},true};
    f.hand[0].grip.ok=true;
    auto render=[&](int side=0,float z=1.f,bool hand=false) {
        float c[16]={side?.032f:-.032f,0,0,1, 1,0,0,float(W)/H, 0,1,0,0, 0,0,-1,0};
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
        if(hand) for(int h=0;h<2;++h) hero.draw(deferred.Get(),f,h,info,true);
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
            for(int x=0;x<int(W);++x) if(row[x]!=result.bgra[0]) {
                result.left=std::min(result.left,x);
                result.right=std::max(result.right,x);
                ++result.pixels;
                if((row[x]&255)>160 && ((row[x]>>8)&255)>115 && ((row[x]>>16)&255)<155)
                    ++result.glow;
            }
        }
        ctx->Unmap(read.Get(),0);
        return result;
    };
    for(int slot=1;slot<=2;++slot) {
        info.slot=slot;
        info.modeCurrent=1;info.shotAge=10.f;info.twoHand=true;
        input.fitToGun(f);
        f.hand[1].aim.p[0]=10.f; // Only the grip defines the weapon origin.
        Frame left=render(),right=render(1);
        vrLog("slot %d WARP left %d..%d right %d..%d pixels %d glow %d",
              slot,left.left,left.right,right.left,right.right,left.pixels,left.glow);
        auto held=render(0,1.f,true);
        if(argc>slot) held.save(argv[slot]);
        check(held.pixels>left.pixels+3400,"visible hands below gun housing");
        check(left.pixels>12000 && left.right-left.left>320,"weapon at grip, aligned with aim");
        check(left.left-right.left>24 && left.right-right.right>24,"stereo parallax");
        check(!render(0,.1f).pixels,"shared depth occludes metal and FX");
        for(int mode=1;mode<=5;++mode) {
            info.modeCurrent=mode;info.shotAge=10.f;
            Frame idle=render();
            info.shotAge=.17f;
            Frame shot=render();
            check(idle.pixels>11000 && shot.pixels>11000,"mode idle and shot");
            check(idle.bgra!=shot.bgra,"weapon moves during shot");
            if(mode>1) check(idle.bgra!=left.bgra,"mode changes model");
        }
    }
    f.hand[0]=f.hand[1];info.mainHand=0;info.twoHand=true;
    check(render().pixels>11000,"left grip, support hand");
    f.hand[0].grip.ok=false;
    check(!render().pixels,"lost tracking");
    f.hand[0].grip.ok=true;info.slot=3;
    check(!render().pixels,"other slot");
    vrLog("Firearms WARP OK");
}
