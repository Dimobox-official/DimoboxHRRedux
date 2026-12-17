// Isolated D3D11 test. No keyboard events, script execution or writes to user settings.
#include "mod_menu.hpp"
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
    ModMenu ui;
    assert(ui.init(device.Get()));
    ModOptions opts;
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
    D3D11_VIEWPORT viewport{10,12,460,340,0,1};
    context->RSSetViewports(1,&viewport);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP);
    bool vr=false;
    auto frame=[&](bool main=true) {
        float color[4]={.105f,.125f,.160f,1};
        context->ClearRenderTargetView(view.Get(),color);
        return ui.draw(nullptr,texture.Get(),main,vr,opts);
    };
    auto image=[&](int arg) {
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
    auto click=[&](float x,float y) {
        ui.point(x/W,y/H,true);frame();
        ui.point(x/W,y/H,false);frame();
    };
    assert(!frame(false));
    auto clear=image(0);
    assert(!frame());
    auto entry=image(1);
    assert(clear[0]==entry[0] && clear[721*W+1260]!=entry[721*W+1260]);
    assert(clear[800*W+1260]!=entry[800*W+1260]);
    assert(ui.point(.75f,800.f/H,false));frame();
    click(1200,800);assert(ui.open());
    click(502,400);click(1020,400);assert(ui.open()&&!opts.map&&!opts.sandbox);
    auto locked=image(6);
    click(680,614);assert(ui.open());
    click(1187,205);assert(!ui.open());
    assert(!ui.point(.3f,.5f,false));
    assert(ui.point(.75f,.8f,true));
    assert(frame() && ui.open());
    ui.point(445.f/W,333.f/H,true);frame();
    assert(!opts.hl2);
    ui.point(-1,-1,false);frame();
    click(780,325);assert(opts.hl2);
    click(880,585);assert(!opts.map && ui.open());
    click(988,448);assert(opts.sandbox);
    auto panel=image(2);assert(panel!=entry);
    click(540,600);assert(!ui.open() && opts.map==1);opts.map=0;
    click(1200,805);assert(ui.open());
    auto maps=image(5);assert(maps!=locked && maps!=panel);
    click(502,438);assert(!ui.open() && opts.map==1);opts.map=0;
    vr=true;
    click(1220,805);assert(ui.open());
    ui.navigate(false,true,false,false,false);frame();frame();
    ui.navigate(false,false,true,false,false);frame();frame();
    assert(!ui.open() && opts.map==2);opts.map=0;
    click(1220,805);click(1041,430);assert(!ui.open() && opts.map==2);opts.map=0;
    ui.navigate(false,false,false,false,true);assert(frame());frame();
    click(950,599);assert(!ui.open() && opts.map==2);opts.map=0;
    click(1188,726);assert(ui.open());
    opts.scripts={{L"Dark city",true},{L"Режим призрака",false},{L"Skyline",false},
        {L"Резерв",true},{L"Мод с очень длинным именем, которое не должно наползать на соседний текст",false}};
    click(925,211);
    auto scripts=image(3);
    click(518,320);assert(!opts.scripts[0].second);
    click(1183,598);click(518,320);assert(opts.scripts[4].second);
    click(422,608);
    ui.navigate(false,true,false,false,false);frame();frame();
    ui.navigate(false,false,true,false,false);frame();frame();
    assert(opts.scripts[1].second);
    click(690,202);assert(opts.hl2);
    opts.english=true;frame();auto english=image(4);assert(scripts!=english);
    opts.assetsHL2=opts.assetsMaps=false;
    click(588,328);click(588,328);assert(!opts.hl2);
    click(588,452);click(588,452);assert(!opts.sandbox);
    click(510,576);assert(!opts.map);
    click(1190,205);assert(!ui.open());
    click(1220,805);click(500,400);click(1000,400);assert(ui.open() && !opts.map);
    click(1190,205);assert(!ui.open());
    click(1188,726);assert(ui.open());
    ui.navigate(false,false,false,true,false);frame();assert(!ui.open());
    frame();
    click(1188,726);assert(ui.open());
    assert(!frame(false) && !ui.open());
    assert(image(0)==clear);
    for(auto size:{std::pair<int,int>{2756,1133},{1024,768},{960,540}}) {
        desc.Width=size.first;desc.Height=size.second;
        desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;desc.BindFlags=D3D11_BIND_RENDER_TARGET;
        desc.CPUAccessFlags=0;desc.Usage=D3D11_USAGE_DEFAULT;
        ComPtr<ID3D11Texture2D> resized;
        assert(SUCCEEDED(device->CreateTexture2D(&desc,nullptr,&resized)));
        assert(!ui.draw(nullptr,resized.Get(),true,true,opts));
        float s=std::min(size.first/1600.f,size.second/900.f);
        assert(!ui.point(.02f,.25f,false));
        assert(ui.point(.5f+440*s/size.first,.5f+350*s/size.second,false));
        assert(ui.point(.5f+440*s/size.first,.5f+270*s/size.second,true));
        assert(ui.draw(nullptr,resized.Get(),true,true,opts));
        assert(!ui.draw(nullptr,resized.Get(),false,true,opts));
    }
    D3D11_PRIMITIVE_TOPOLOGY topology;
    context->IAGetPrimitiveTopology(&topology);assert(topology==D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP);
    UINT count=1;D3D11_VIEWPORT after{};context->RSGetViewports(&count,&after);
    assert(count==1 && after.Width==460 && after.TopLeftX==10);
    puts("Mods D3D11 WARP passed: focus, pointer, gamepad, scripts, missing assets and maps.");
}
