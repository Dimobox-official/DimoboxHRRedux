// Standalone offline D3D11 WARP check. No application, OpenXR runtime or headset.
#include "../src/stereo.hpp"
#include <wrl/client.h>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <vector>

using Microsoft::WRL::ComPtr;

void vrLog(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    std::vfprintf(stderr, fmt, args);
    va_end(args);
    std::fputc('\n', stderr);
}

static void check(bool valid, const char* label) {
    if (!valid) { std::fprintf(stderr, "FAILED: %s\n", label); std::exit(1); }
}

int main() {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    check(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0,
        nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &ctx)), "WARP device");
    Stereo stereo;
    check(stereo.init(device.Get()), "compile and initialize");
    constexpr unsigned W = 256, H = 160;
    std::vector<unsigned> color(W*H), z(W*H, 0x00bfffff); // D24 depth 0.75
    for (unsigned i = 0; i < W*H; ++i) color[i] = 0xff208000u | (i % W);
    auto texture = [&](DXGI_FORMAT format, UINT bind, const unsigned* data = nullptr) {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = W; desc.Height = H;
        desc.ArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
        desc.Format = format;
        desc.BindFlags = bind;
        if (!bind) { desc.Usage = D3D11_USAGE_STAGING; desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ; }
        D3D11_SUBRESOURCE_DATA bytes{data, W*4, 0};
        ComPtr<ID3D11Texture2D> t;
        check(SUCCEEDED(device->CreateTexture2D(&desc, data ? &bytes : nullptr, &t)), "texture");
        return t;
    };
    auto source = texture(DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET, color.data());
    auto depth = texture(DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL, z.data());
    D3D11_SHADER_RESOURCE_VIEW_DESC vd{};
    vd.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    vd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    vd.Texture2D.MipLevels = 1;
    ComPtr<ID3D11ShaderResourceView> srv;
    check(SUCCEEDED(device->CreateShaderResourceView(depth.Get(), &vd, &srv)), "depth SRV");
    auto dest = texture(DXGI_FORMAT_R8G8B8A8_TYPELESS, D3D11_BIND_RENDER_TARGET);
    auto staging = texture(DXGI_FORMAT_R8G8B8A8_UNORM, 0);
    auto pixel = [&](unsigned x, unsigned y) {
        ctx->CopyResource(staging.Get(), dest.Get());
        D3D11_MAPPED_SUBRESOURCE map{};
        check(SUCCEEDED(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map)), "read test pixel");
        auto* row = static_cast<unsigned char*>(map.pData) + y * map.RowPitch;
        unsigned value = reinterpret_cast<const unsigned*>(row)[x];
        ctx->Unmap(staging.Get(), 0);
        return value;
    };
    const float h = std::atan(float(H)/W), w = std::atan(1.f);
    EyeView eye{-w, w, h, -h, 1, h*360 / 3.14159265f, 0, false};
    constexpr auto fmt = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    auto draw = [&](float side) {
        eye.shift = side;
        check(stereo.draw(dest.Get(), fmt, eye), "draw");
        return int(pixel(W/2, H/2) & 255);
    };
    D3D11_VIEWPORT sentinel{3,5,111,113,0,1};
    ctx->RSSetViewports(1, &sentinel);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
    check(!stereo.draw(dest.Get(), fmt, eye), "reject missing capture");
    check(stereo.capture(source.Get(), nullptr), "mono capture");
    int mono = draw(1);
    check(mono == draw(-1) && std::abs(mono - 128) <= 1, "mono and sRGB round trip");
    check(stereo.capture(source.Get(), srv.Get()), "stereo capture");
    int left = draw(1), right = draw(-1);
    check(left < mono && right > mono && std::abs((right-left) - 20.352f) < 2, "calibrated stereo disparity");
    eye.menu = true;
    check(draw(1) == draw(-1) && pixel(5, H/2) == 0xff000000, "menu plane");
    eye.cursorX = 0.5f;
    eye.cursorY = 0.5f + 0.5f/(H*0.8f); // horizontal ring through the sampled row center
    draw(1);
    check(((pixel(129, 80) >> 8) & 255) > 160, "menu pointer");
    eye.cursorX = -1;
    eye.hands[0][0]=1.f/W; eye.hands[0][1]=-1.f/W;
    eye.hands[0][2]=.04f; eye.hands[0][3]=.8f;
    draw(1);
    check(((pixel(W/2,H/2)>>16)&255)>210, "left Touch marker");
    eye.hands[0][2]=0;
    eye.hands[1][0]=1.f/W; eye.hands[1][1]=-1.f/W;
    eye.hands[1][2]=.04f; eye.hands[1][3]=.8f;
    check(draw(1)>210,"right Touch marker");
    eye.hands[1][2]=0;
    // Per-pixel XY ramp for the front page. The central pixel is exactly on
    // the eye axis with this slightly asymmetric test frustum.
    for(unsigned i=0;i<W*H;i++)color[i]=0xff200000u | ((i/W)<<8) | (i%W);
    auto menuSource=texture(DXGI_FORMAT_R8G8B8A8_UNORM,D3D11_BIND_RENDER_TARGET,color.data());
    check(stereo.capture(menuSource.Get(),srv.Get()),"menu capture");
    eye.left=std::atan(-1.f-1.f/W);eye.right=std::atan(1.f-1.f/W);
    eye.up=std::atan(float(H+1)/W);eye.down=std::atan((1.f-H)/W);
    tracking::MenuPlane panel;
    VrPose center;
    center.ok=true; center.p[1]=1.72f;
    panel.update(true,false,center);
    auto panelPixel=[&](VrPose view) {
        eye.panel=panel.forEye(view);
        draw(1);
        return pixel(W/2,H/2);
    };
    auto matchesPointer=[&](VrPose view) {
        float u=0,v=0;
        check(tracking::project(tracking::pointerRay(panel.anchor,view,true,0),
                                float(W)/H,95,true,u,v),"controller intersects panel");
        auto p=panelPixel(view);
        check(std::abs(float(p&255)+.5f-u*W)<1.5f &&
              std::abs(float((p>>8)&255)+.5f-v*H)<1.5f,"controller ray and eye projection agree");
    };
    VrPose lEye=center,rEye=center;
    lEye.p[0]=-.032f;rEye.p[0]=.032f;
    int a=panelPixel(lEye)&255,b=panelPixel(rEye)&255;
    check(std::abs((b-a)-6.4f)<1.5f,"menu parallax for 64 mm IPD");
    matchesPointer(lEye);matchesPointer(rEye);
    VrPose turn=center;
    turn.q[1]=-std::sin(.19f);turn.q[3]=std::cos(.19f);
    panel.update(true,false,turn);
    check((panelPixel(turn)&255)>185,"yaw moves the panel left");
    matchesPointer(turn);
    turn.p[0]+=.108f;turn.p[1]+=.06f;turn.p[2]-=.12f;
    matchesPointer(turn);
    VrPose pitch=center;
    pitch.q[0]=std::sin(.13f);pitch.q[3]=std::cos(.13f);
    check(((panelPixel(pitch)>>8)&255)<42,"pitch reveals the top of the panel");
    matchesPointer(pitch);
    VrPose roll=center;
    roll.q[2]=roll.q[3]=std::sqrt(.5f);
    panelPixel(roll);
    check(std::abs(int(pixel(W/2,H/4)&255)-78)<=2,"roll keeps menu fixed");
    VrPose away=center;away.q[1]=1;away.q[3]=0;
    check(panelPixel(away)==0xff000000,"panel behind the user is not mirrored");
    panel.update(true,true,away);
    check(std::abs(int(panelPixel(away)&255)-128)<=1,"recenter moved panel into view");
    matchesPointer(away);
    panel.update(false,false,away);
    check(!panel.forEye(away).active,"exit clears menu reference");
    eye.panel={};
    eye.up=h;eye.down=-h;
    eye.menu = false;
    eye.left = std::atan(-0.5f); eye.right = std::atan(1.5f);
    check(std::abs(draw(0) - 192) <= 1, "asymmetric frustum");
    eye.roll = 1.57079633f;
    check(std::abs(draw(0) - 128) <= 1, "roll");
    D3D11_VIEWPORT after{};
    UINT count = 1;
    ctx->RSGetViewports(&count, &after);
    D3D11_PRIMITIVE_TOPOLOGY topology;
    ctx->IAGetPrimitiveTopology(&topology);
    check(count == 1 && after.Width == sentinel.Width && after.TopLeftX == sentinel.TopLeftX &&
        topology == D3D11_PRIMITIVE_TOPOLOGY_LINELIST, "host state restoration");
    check(!stereo.capture(nullptr, srv.Get()) && !stereo.draw(dest.Get(), fmt, eye), "discard stale capture");
    stereo.shutdown();
    check(!stereo.capture(source.Get(), nullptr), "shutdown");
    std::printf("Stereo WARP passed. Left %d, mono %d, right %d, disparity %d px. Tracked panel disparity %d px, yaw, pitch, roll, pointer and recenter OK\n",left,mono,right,right-left,b-a);
}
