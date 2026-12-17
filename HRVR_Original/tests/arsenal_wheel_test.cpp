// Isolated D3D11 test. No keyboard events, script execution or writes to user settings.
#include "gloves.hpp"
#include "port_wheel.hpp"
#include <cmath>
#include <wrl/client.h>
#include <algorithm>
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <vector>

using Microsoft::WRL::ComPtr;
void vrLog(const char* fmt,...) {
    va_list ap;va_start(ap,fmt);std::vprintf(fmt,ap);va_end(ap);std::puts("");
}
int main(int argc,char** argv) {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    assert(SUCCEEDED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,
        D3D11_SDK_VERSION,&device,nullptr,&context)));
    PortWheel wheel;
    assert(wheel.init(device.Get(),".."));
    GloveInfo info;
    VrFrame f;
    f.head.ok=f.eye[0].ok=f.eye[1].ok=true;
    constexpr int W=1600,H=900;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width=W;desc.Height=H;desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;
    desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.BindFlags=D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> texture,read;
    ComPtr<ID3D11RenderTargetView> view;
    assert(SUCCEEDED(device->CreateTexture2D(&desc,nullptr,&texture)));
    assert(SUCCEEDED(device->CreateRenderTargetView(texture.Get(),nullptr,&view)));
    desc.BindFlags=0;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    assert(SUCCEEDED(device->CreateTexture2D(&desc,nullptr,&read)));
    D3D11_VIEWPORT viewport{0,0,float(W),float(H),0,1};
    context->RSSetViewports(1,&viewport);
    context->OMSetRenderTargets(1,view.GetAddressOf(),nullptr);
    f.w=W;f.h=H;
    for(auto& a:f.fov) {
        a[1]=std::atan(.4f*W/H);a[0]=-a[1];
        a[2]=std::atan(.4f);a[3]=-a[2];
    }
    auto frame=[&](int arg=0,int eye=0) {
        const float color[4]={.105f,.125f,.160f,1};
        context->ClearRenderTargetView(view.Get(),color);
        wheel.draw(context.Get(),f,eye,info);
        context->CopyResource(read.Get(),texture.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        assert(SUCCEEDED(context->Map(read.Get(),0,D3D11_MAP_READ,0,&mapped)));
        std::vector<uint32_t> pixels(W*H);
        for(int y=0;y<H;++y)
            std::memcpy(&pixels[y*W],static_cast<const unsigned char*>(mapped.pData)+mapped.RowPitch*y,W*4);
        context->Unmap(read.Get(),0);
        if(arg>0 && arg<argc) {
            FILE* f=std::fopen(argv[arg],"wb");assert(f);
            BITMAPFILEHEADER fh{};BITMAPINFOHEADER ih{};
            fh.bfType=0x4d42;fh.bfOffBits=sizeof(fh)+sizeof(ih);fh.bfSize=fh.bfOffBits+pixels.size()*4;
            ih.biSize=sizeof(ih);ih.biWidth=W;ih.biHeight=-H;ih.biPlanes=1;ih.biBitCount=32;
            std::fwrite(&fh,sizeof(fh),1,f);std::fwrite(&ih,sizeof(ih),1,f);
            std::fwrite(pixels.data(),4,pixels.size(),f);std::fclose(f);
        }
        return pixels;
    };
    const auto empty=frame();
    info.wheel=info.arsenal=true;
    info.hl2Weapon=3;
    constexpr float scale=H/(.8f*1.6f);
    for(int i=0;i<14;++i) {
        info.highlighted=i;
        auto pixels=frame(i==4?1:0);
        for(int j=0;j<14;++j) {
            float angle=6.28318530718f*j/14;
            int x=int(W*.5f+.551f*scale*std::sin(angle));
            int y=int(H*.5f-.551f*scale*std::cos(angle));
            uint32_t rgba=pixels[y*W+x];
            assert(((rgba>>16 & 255)>200)==(i==j));
        }
    }
    WeaponCatalog catalog;
    std::istringstream entries("1 96 10 TRIO Triple shot\n2 97 6 MAG Heavy .357\n");
    assert(catalog.extend(entries) && catalog.count()==16 && catalog.model(14)==1 && catalog.model(15)==2);
    std::istringstream bad("1 96 -1 INV Broken\n");assert(!catalog.extend(bad));
    info.catalog=&catalog; info.selectedId=14;info.hl2Weapon=1;info.highlighted=14;
    auto custom=frame();
    info.highlighted=15; assert(custom!=frame());
    info.catalog=nullptr;info.selectedId=0;info.hl2Weapon=3;info.highlighted=13;
    f.eye[0].p[0]=-.032f;f.eye[1].p[0]=.032f;
    info.english=true;
    auto left=frame(4),right=frame(0,1);
    assert(left!=right);
    f.hand[1].click=true;
    assert(left!=frame());
    f.hand[1].click=false;
    info.wheel=info.arsenal=false;
    info.flat=true;info.english=false;
    info.hl2Weapon=5;info.ammo=3;info.reserve=138;info.reloadProgress=.66f;
    auto loading=frame(2);
    assert(loading!=empty && loading==frame(0,1));
    for(int y=0;y<H;++y) for(int x=0;x<W;++x)
        if(x<1300||y<720) assert(loading[y*W+x]==empty[y*W+x]);
    info.reloadProgress=-1;
    auto normal=frame();
    assert(normal!=loading && normal!=empty);
    info.flat=false;
    assert(frame(3)!=normal);
    info.hl2Weapon=9;
    auto melee=frame();
    info.reserve=0;info.ammo=0;
    assert(melee==frame() && melee!=empty);
    info.hl2Weapon=14;
    assert(empty==frame());
    info.hl2Weapon=0;info.slot=1;info.wheel=true;info.modeMask=31;
    f.hand[1].grip.ok=true;f.hand[1].grip.p[2]=-.4f;
    assert(frame()!=empty);
    puts("D3D11 WARP passed: 14 clockwise sectors, stereo, reload, reserve, melee and stock modes.");
}
