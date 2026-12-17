// Run from HRVR_Original with the original archives in its parent directory.
// Optional first argument is a BMP path for a simulated left-eye view.
#include "../src/wrist_hud.hpp"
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
constexpr UINT W=960,H=720;
struct Frame {
    int left=int(W),right=-1,pixels=0,red=0,cyan=0,green=0;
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
    WristHud wrist_hud;
    check(wrist_hud.init(device.Get(),".."),"hud geometry, dial and shaders");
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
    info.slot=1;info.health=94;info.armor=67;info.ammo=235;info.modeCurrent=2;
    info.ammoFraction=.62f; info.xpFraction=.32f;
    info.hudTimeMs=500;
    f.head.ok=f.eye[0].ok=f.eye[1].ok=true;
    f.hand[0].grip=VrPose{{-.07f,0,-.38f},{0,.70710678f,0,.70710678f},true};
    auto render=[&](int side=0,bool hand=false) {
        float c[16]={side?.032f:-.032f,0,0,1.85f, 1,0,0,1.85f*W/H, 0,1,0,0, 0,0,-1,0};
        const float bg[]={.002f,.004f,.009f,1};
        D3D11_VIEWPORT viewport{0,0,float(W),float(H),0,1};
        deferred->ClearRenderTargetView(view.Get(),bg);
        deferred->ClearDepthStencilView(dsv.Get(),D3D11_CLEAR_DEPTH,1.f,0);
        deferred->OMSetRenderTargets(1,view.GetAddressOf(),dsv.Get());
        deferred->RSSetState(raster.Get());
        deferred->RSSetViewports(1,&viewport);
        deferred->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        deferred->UpdateSubresource(camera.Get(),0,nullptr,c,0,0);
        deferred->VSSetConstantBuffers(0,1,camera.GetAddressOf());
        if(hand) hero.draw(deferred.Get(),f,1-info.mainHand,info,true);
        wrist_hud.draw(deferred.Get(),f,side,info);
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
                int r=(row[x]>>16)&255,g=(row[x]>>8)&255,b=row[x]&255;
                if(r>150&&g<r*.8f&&b<r*.8f) ++result.red;
                if(g>150&&b>150&&r<110) ++result.cyan;
                if(g>150&&r<125&&b<125) ++result.green;
            }
        }
        ctx->Unmap(read.Get(),0);
        return result;
    };
    Frame left=render(),right=render(1);
    vrLog("WristHud WARP left %d..%d right %d..%d pixels %d green %d red %d cyan %d",
        left.left,left.right,right.left,right.right,left.pixels,left.green,left.red,left.cyan);
    if(argc>1) {
        auto g=f.hand[0].grip;
        f.hand[0].grip=VrPose{{-.012f,-.046f,-.38f},{-.5f,.5f,.5f,.5f},true};
        info.skillPoints=3;
        render(0,true).save(argv[1]);
        info.skillPoints=0;
        f.hand[0].grip=g;
    }
    check(left.pixels>26000 && left.green>300 && left.red>300,"lit numeric display");
    check(left.left-right.left>160 && left.right-right.right>160,"parallax");
    // Keep XP fixed. Only the glyph changes, including in the plus range.
    auto pointsMask=[&](int n,uint64_t time=500) {
        info.skillPoints=n;
        info.hudTimeMs=time;
        auto current=render();
        std::vector<size_t> bright;
        for(size_t i=0;i<left.bgra.size();++i) {
            int r=(current.bgra[i]>>16)&255, old=(left.bgra[i]>>16)&255;
            if(r>old+24) bright.push_back(i);
        }
        return bright;
    };
    check(pointsMask(0).empty() && pointsMask(-1).empty(),"hide zero or missing points");
    std::vector<std::vector<size_t>> glyphs;
    for(int n=1;n<=10;++n) {
        auto mark=pointsMask(n);
        check(mark.size()>20,"point digit or plus illuminated");
        check(std::find(glyphs.begin(),glyphs.end(),mark)==glyphs.end(),"distinct point glyphs");
        glyphs.push_back(mark);
    }
    check(pointsMask(11)==glyphs.back() && pointsMask(999)==glyphs.back(),"ten or more shows plus");
    check(pointsMask(3,1000).empty() && pointsMask(3,1500)==glyphs[2],"one-second point pulse");
    info.skillPoints=0;info.hudTimeMs=500;
    check(render().bgra==left.bgra,"last point spent without changing XP");
    info.slot=2;
    Frame energy=render();
    check(energy.cyan>left.cyan+300 && energy.red<left.red,"NRG ammo colors");
    info.slot=3;
    Frame sword=render();
    check(sword.red<left.red && sword.cyan<energy.cyan,"katana hides ammo line");
    info.slot=1; info.health=16;
    check(render().green<left.green,"low health pulse changes color");
    info.health=-1;
    check(!render().pixels,"menu with no live stats");
    info.health=94; info.ammoFraction=0;
    check(render().bgra!=left.bgra,"ammo ring");
    info.ammoFraction=.62f; info.xpFraction=1;
    check(render().bgra!=left.bgra,"XP ring");
    info.xpFraction=.32f; info.staminaFraction=.25f;
    check(render().bgra!=left.bgra,"sprint ring");
    info.staminaFraction=1.f; info.modeCurrent=4;
    check(render().bgra!=left.bgra,"weapon mode sprite changes independently");
    info.modeCurrent=2; info.armor=12;
    check(render().bgra!=left.bgra,"shield and numeric display");
    f.hand[0].grip.q[1]*=-1;
    check(!render().pixels,"palm facing head");
    info.mainHand=0;
    f.hand[1].grip=f.hand[0].grip; f.hand[1].grip.p[0]=.07f;
    check(render().pixels>26000,"right wrist while left carries a gun");
    f.hand[1].grip.ok=false;
    check(!render().pixels,"tracking lost");
    vrLog("WristHud WARP OK");
}
