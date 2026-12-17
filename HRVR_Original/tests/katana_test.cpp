// Run from HRVR_Original with the original archives in its parent directory.
// Optional first argument is a BMP path for a simulated left-eye view.
#include "../src/katana.hpp"
#include "../src/hero.hpp"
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
constexpr UINT W=1440,H=440;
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
    Katana katana;
    check(katana.init(device.Get(),".."),"sword_energetic geometry, all materials and shaders");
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
    GloveInfo info;
    info.slot=3;info.drawBlade=true;
    f.hand[1].grip=VrPose{{-.38f,0,-.7f},{0,-.70710678f,0,.70710678f},true};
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
        if(hand) hero.draw(deferred.Get(),f,info.mainHand,info,true);
        katana.draw(deferred.Get(),f,info,true);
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
    Frame left=render(),right=render(1);
    vrLog("Katana WARP left %d..%d right %d..%d pixels %d glow %d",
        left.left,left.right,right.left,right.right,left.pixels,left.glow);
    Frame gripped=render(0,1,true);
    check(gripped.pixels>left.pixels+3000 && gripped.right==left.right,"Fletcher grip with shared depth and camera");
    if(argc>1) gripped.save(argv[1]);
    check(left.pixels>26000 && left.glow>500,"lit metal and emissive blade");
    check(left.left-right.left>60 && left.right-right.right>60,"parallax");
    check(!render(0,.1f).pixels,"energy occluded behind hand depth");
    info.bladeFraction=.5f;
    Frame half=render();
    check(half.left==left.left && left.right-half.right>425 && left.right-half.right<475,
          "half blade clip without moving guard");
    info.bladeFraction=0;
    Frame hilt=render();
    check(hilt.pixels>4000 && hilt.left==left.left && hilt.right-left.left<270,"handle only at wall");
    info.bladeFraction=1;
    info.twoHand=true;
    f.hand[0].grip=f.hand[1].grip;
    f.hand[0].grip.p[0]-=.12f;
    Frame rear=render();
    check(left.left-rear.left>=58 && left.left-rear.left<=65,"two-hand rear support");
    info.mainHand=0;
    Frame front=render();
    check(std::abs(front.right-rear.right)<=1,"same blade with opposite primary grip");
    f.hand[0].grip.ok=false;
    check(!render().pixels,"lost tracking");
    f.hand[0].grip.ok=true;
    info.slot=1;
    check(!render().pixels,"other slot");
    vrLog("Katana WARP OK");
}
