// D3D11 wrist display, matching vrplay.inc, Game's item/hud and Hud::drawPanels.
#include "wrist_hud.hpp"
#include "hero_data.hpp"
#include "tracking.hpp"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <unordered_map>

extern void vrLog(const char*,...);
namespace {
using Microsoft::WRL::ComPtr;
using tracking::Vec;
Vec operator+(Vec a,Vec b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
Vec operator-(Vec a,Vec b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
Vec operator*(Vec a,float k){return {a.x*k,a.y*k,a.z*k};}
Vec xyz(const float* p){return {p[0],p[1],p[2]};}
float dot(Vec a,Vec b){return a.x*b.x+a.y*b.y+a.z*b.z;}
Vec unit(Vec a){return a*(1.f/std::sqrt(std::max(dot(a,a),1e-14f)));}
constexpr float scale=.85f;
struct Basis {
    Vec x; float padX=0;
    Vec y; float padY=0;
    Vec z; float padZ=0;
    Vec origin; float srgb=0;
};
bool placement(Basis& b,const VrFrame& f,const GloveInfo& info,Vec center) {
    const int hand=(info.slot==1||info.slot==2)&&info.mainHand==0?1:0;
    const auto& g=f.hand[hand].grip;
    if(!g.ok||!f.head.ok||info.health<0) return false;
    Vec back=tracking::rotate(g,{hand?1.f:-1.f,0,0});
    if(!(dot(back,unit(xyz(f.head.p)-xyz(g.p)))>.25f)) return false;
    Vec up={0,1,0};
    up=up-back*dot(up,back);
    if(dot(up,up)<.25f*.25f) {
        Vec horizontal=tracking::rotate(f.head,{0,0,-1});
        horizontal.y=0;
        if(dot(horizontal,horizontal)<1.e-5f) horizontal={0,0,-1};
        up=horizontal-back*dot(horizontal,back);
    }
    b.y=back*(-scale);
    b.z=unit(up)*scale;
    b.x=unit(tracking::cross(b.y,b.z))*scale;
    b.origin=xyz(g.p)+back*.06f+tracking::rotate(g,{0,0,.07f})-
             b.x*center.x-b.y*center.y-b.z*center.z;
    return true;
}
struct Point {float x,y;};
struct Tint {float r,g,b,a;};
struct Vertex { Vec p; Point uv,local; Tint color; };
struct Sprite { float x,y,w,h; };
constexpr size_t maxVertices=288;
// hud_bars.aix, skillpoints. Each half of the 1 s pulse uses a cubic
// Bezier with time on X. Fold the falling half back to the same Y curve.
float skillAlpha(uint64_t ms) {
    const unsigned phase=unsigned(ms%1000);
    if(!phase) return .03f;
    if(phase==500) return 1.f;
    const float x=std::min(phase,1000u-phase)*.001f;
    const float handle=phase<500?.192197f:.189421f;
    auto cubic=[](float a,float b,float c,float d,float t) {
        const float q=1-t;
        return q*q*q*a+3*q*t*(q*b+t*c)+t*t*t*d;
    };
    float lo=0,hi=1,t=x*2;
    for(int i=0;i<11;++i) {
        if(cubic(0,handle,.5f-.435801f,.5f,t)<x) lo=t;
        else hi=t;
        t=(lo+hi)*.5f;
    }
    return cubic(.03f,.03f+.00107499f,1,1,t);
}
struct Panels {
    std::unordered_map<std::string,Sprite> atlas;
    std::vector<Vertex> vertices;
    Vec barOrigin,barX,barY,statsOrigin;
    bool init(const HudData& model) {
        std::istringstream input(model.sprites);
        std::string line;
        while(std::getline(input,line)) {
            size_t end=line.find(".sprite"),pos=line.find(" Sprite ");
            if(end==line.npos||pos==line.npos) continue;
            Sprite s;
            if(std::sscanf(line.c_str()+pos+8,"%f %f %f %f",&s.x,&s.y,&s.w,&s.h)==4 && s.h>0 && s.w>0)
                atlas[line.substr(0,end)]=s;
        }
        for(const auto* name:{"hud_stats_bar","hud_font_0","hud_icon_health","hud_icon_shield","hud_xp_ball"})
            if(!atlas.count(name)) return false;
        int main=model.bone("main");
        if(main<0) return false;
        std::vector<float> world,palette;
        skinPalette(model.sk,model.sk.ref,world,palette);
        const auto* bone=world.data()+main*16;
        barX=xyz(bone)*.17f; barY=xyz(bone+8)*.17f;
        barOrigin=xyz(bone+12)+xyz(bone)*(-.003f)+xyz(bone+8)*.012f-barX*.5f-barY*.5f;
        statsOrigin=barOrigin+barX*.5f+barY*.44f-Vec{.0525f,.012f/scale,.0525f};
        vertices.reserve(maxVertices);
        return true;
    }

    // The five clipping polygons in hud_bars.aix are simple triangle fans
    // rooted at their first point. Transform those points into the rotating
    // sprite UVs instead of clearing the application's stencil buffer.
    void sprite(const char* name,float x,float y,float h,Tint color,bool stats=false,
                float turns=0,const Point* polygon=nullptr,int count=4) {
        auto it=atlas.find(name);
        if(it==atlas.end()) return;
        const Sprite& s=it->second;
        float w=h*s.w/s.h;
        float c=std::cos(turns*6.2831853f),r=std::sin(turns*6.2831853f);
        constexpr Point corners[]={{0,0},{1,0},{1,1},{0,1}};
        Vertex v[7];
        for(int i=0;i<count;++i) {
            float px,py,u,t;
            if(polygon) {
                px=polygon[i].x;py=polygon[i].y;
                u=.5f+((px-x)*c+(py-y)*r)/w;
                t=.5f+((px-x)*r-(py-y)*c)/h;
            } else {
                u=corners[i].x;t=corners[i].y;
                px=x+(u-.5f)*w*c+(t-.5f)*h*r;
                py=y+(u-.5f)*w*r-(t-.5f)*h*c;
            }
            Vec pos=stats?statsOrigin+Vec{px*.105f,0,py*.105f}:barOrigin+barX*px+barY*py;
            Point uv{(s.x+.5f+u*(s.w-1))/4096.f,(s.y+.5f+t*(s.h-1))/2048.f};
            v[i]={pos,uv,{u,t},color};
        }
        for(int i=2;i<count;++i) {
            vertices.push_back(v[0]);vertices.push_back(v[i-1]);vertices.push_back(v[i]);
        }
    }
    void number(int n,float cy,float h,Tint tint) {
        char digit[]="hud_font_0";
        n=std::clamp(n,0,999);
        for(int i=1;i>=-1;--i,n/=10) {
            digit[9]=char('0'+n%10);
            sprite(digit,.55f+i*h*.42f,cy,h,tint,true);
        }
    }
    void build(const GloveInfo& info) {
        vertices.clear();
        const float hp=std::clamp(info.health/100.f,0.f,1.f);
        const uint64_t now=info.hudTimeMs?info.hudTimeMs:GetTickCount64();
        const float pulse=std::sin(float(now%628319)*.01f);
        const float xp=std::clamp(info.xpFraction,0.f,1.f);
        const bool energy=info.slot==2,sword=info.slot==3;
        static constexpr Point health[]={{.38f,.92f},{.397f,.84f},{.66f,.67f},{.865f,.531f},{.972f,.558f},{.85f,.785f},{.62f,.95f}};
        static constexpr Point shield[]={{.423f,.84f},{.432f,.743f},{.777f,.465f},{.905f,.482f},{.74f,.78f}};
        static constexpr Point run[]={{.6f,.75f},{.56f,.73f},{.78f,.45f},{.82f,.46f},{.79f,.56f},{.75f,.64f},{.68f,.71f}};
        static constexpr Point ammo[]={{.32f,.134f},{.26f,.024f},{.59f,.05f},{.848f,.206f},{.75f,.264f},{.523f,.204f}};
        static constexpr Point exp[]={{.082f,.604f},{.11f,.33f},{.159f,.341f},{.21f,.51f},{.2615f,.6804f},{.2139f,.7316f}};
        auto bar=[&](auto& poly,float x,float y,float h,float from,float to,float value,Vec rgb,float alpha){
            Vec k=rgb*(2.2f/255);
            float turn=from+(to-from)*(1-std::clamp(value,0.f,1.f));
            sprite("hud_stats_bar",x,y,h,{k.x,k.y,k.z,alpha},false,turn,poly,int(sizeof(poly)/sizeof(Point)));
        };
        Vec hue=hp>.75f?Vec{12,120,18}:hp>.3f?Vec{88.5f,63,12}:Vec{165,6,6};
        bar(health,.47f,.43f,.99f,.041f,.285f,hp,hue,.5f*(hp<=.3f?.7f+.3f*pulse:1));
        bar(shield,.486f,.445f,.73f,.015f,.28f,info.armor/100.f,{255,100,0},.75f);
        bar(run,.49f,.442f,.67f,.01f,.21f,info.staminaFraction,{0,36,255},.75f);
        bar(ammo,.473f,.427f,.75f,.412f,.17f,info.ammoFraction,energy?Vec{0,255,255}:Vec{223,33,33},.5f);
        bar(exp,.482f,.43f,.75f,.375f,.545f,xp,{255,70,0},.5f);
        char icon[32];
        std::snprintf(icon,sizeof icon,energy?"hud_weapon_el_icon_%d":"hud_weapon_kin_icon_%d",
                      std::clamp(info.modeCurrent,1,5)-1);
        if(!sword) sprite(icon,.145f,.18f,.13f,energy?Tint{0,1.5f,1.5f,.6f}:Tint{1.5f,0,0,.6f});
        // The XP bar and available points are independent. The original
        // xp_ball_on_1 has a dim background beneath the orange digit.
        const float glow=info.skillPoints>0?.03f:.15f+.5f*xp;
        sprite("hud_xp_ball",.278f,.72f,.1f,{1.5f,70/255.f*1.5f,0,glow},false,.87f);
        if(info.skillPoints>0) {
            char glyph[]="hud_font_0";
            if(info.skillPoints<=9) glyph[9]=char('0'+info.skillPoints);
            // Align with the circular recess of the static VR mesh. The
            // desktop animated transform places the digit on its left rim.
            sprite(info.skillPoints>9?"hud_font_plus":glyph,.305f,.726f,.132f,
                   {1.5f,.41f,0,skillAlpha(now)});
        }
        for(int pass=0;pass<2;++pass) {
            float a=pass?.95f:.25f,k=pass?1.f:1.3f;
            float ih=.15f*k,nh=.235f*k;
            Tint life=hp<=.3f?Tint{1,0,0,a*(.6f+.4f*pulse)}:hp<=.7f?Tint{.6f,.8f,0,a}:Tint{0,1,0,a};
            Tint armor={1,.81f,0,a},rounds=energy?Tint{0,.85f,1,a}:Tint{1,.13f,.13f,a};
            sprite("hud_icon_health",.23f,.72f,ih,life,true);
            number(info.health,.71f,nh,life);
            sprite("hud_icon_shield",.23f,.5f,ih,armor,true);
            number(info.armor,.50f,nh,armor);
            if(!sword) {
                sprite(energy?"hud_icon_energy":"hud_icon_ammo",.23f,.3f,ih,rounds,true);
                number(info.ammo,.29f,nh,rounds);
            }
        }
    }
};
bool upload(ID3D11Device* device,const std::vector<uint8_t>& data,
            ComPtr<ID3D11ShaderResourceView>& view) {
    auto u=[&](size_t k){UINT n;std::memcpy(&n,data.data()+k,4);return n;};
    if(data.size()<128 || std::memcmp(data.data(),"DDS ",4) || u(4)!=124) return false;
    const bool bc3=u(84)==0x35545844;
    if(!bc3 && u(84)!=0x31545844) return false;
    D3D11_TEXTURE2D_DESC t{};
    t.Width=u(16); t.Height=u(12); t.MipLevels=std::max(1u,u(28));
    if(!t.Width||!t.Height||t.Width>16384||t.Height>16384||t.MipLevels>15) return false;
    t.ArraySize=t.SampleDesc.Count=1;
    t.Format=bc3?DXGI_FORMAT_BC3_UNORM:DXGI_FORMAT_BC1_UNORM;
    t.Usage=D3D11_USAGE_IMMUTABLE; t.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA levels[15]{};
    size_t off=128;
    for(UINT i=0;i<t.MipLevels;++i) {
        UINT row=(bc3?16:8)*std::max(1u,((t.Width>>i)+3)/4), n=row*std::max(1u,((t.Height>>i)+3)/4);
        if(n>data.size()-off) return false;
        levels[i]={data.data()+off,row,n}; off+=n;
    }
    ComPtr<ID3D11Texture2D> texture;
    return SUCCEEDED(device->CreateTexture2D(&t,levels,&texture)) &&
           SUCCEEDED(device->CreateShaderResourceView(texture.Get(),nullptr,&view));
}

constexpr char shader[]=R"hlsl(
cbuffer Camera:register(b0){
    float3 eye;float mx;float3 right;float my;float3 up;float bx;float3 forward;float by;
}
cbuffer Wrist:register(b1){
    float4 X,Y,Z,origin;
}
struct Varying {
    float4 p:SV_Position;
    float2 uv:TEXCOORD0;
    float2 local:TEXCOORD1;
    float4 tint:COLOR0;
};
Varying vs(float3 p:POSITION,float2 uv:TEXCOORD0,float2 local:TEXCOORD1,float4 tint:COLOR0){
    float3 q=origin.xyz-eye+X.xyz*p.x+Y.xyz*p.y+Z.xyz*p.z;
    float d=dot(q,forward);
    Varying o;
    o.p=float4(mx*dot(q,right)+d*bx,my*dot(q,up)+d*by,d-.03,d);
    o.uv=uv;o.local=local;o.tint=tint;
    return o;
}
Texture2D atlas:register(t0);
SamplerState detail:register(s0);
float4 ps(Varying i):SV_Target {
    float4 t=atlas.Sample(detail,i.uv);
    clip(float4(i.local,1-i.local));
    // The port tints an RGBA8 atlas in display space, then adds SRC_ALPHA.
    // Convert that contribution once when XR uses an sRGB render target.
    float3 rgb=t.rgb*i.tint.rgb;
    if(i.tint.a>=0) rgb*=saturate(t.a*i.tint.a);
    if(origin.w>.5) rgb=pow(max(rgb,0),2.2);
    return float4(rgb,1);
}
)hlsl";
bool compile(const char* entry,const char* profile,ComPtr<ID3DBlob>& code) {
    ComPtr<ID3DBlob> error;
    HRESULT result=D3DCompile(shader,sizeof(shader)-1,"WristHud",nullptr,nullptr,entry,profile,
                              D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&error);
    if(FAILED(result)&&error) vrLog("WristHud: %s",static_cast<const char*>(error->GetBufferPointer()));
    return SUCCEEDED(result);
}
} // namespace

struct WristHud::State {
    Panels panels;
    Vec center;
    UINT count=0;
    ComPtr<ID3D11ShaderResourceView> body,atlas;
    ComPtr<ID3D11Buffer> mesh,index,display,transform;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11SamplerState> filter;
    ComPtr<ID3D11BlendState> add;
    ComPtr<ID3D11DepthStencilState> noDepth;
};
WristHud::WristHud()=default;
WristHud::~WristHud()=default;
bool WristHud::init(ID3D11Device* device,const char* dir) {
    state_.reset();
    if(!device||!dir) return false;
    auto s=std::make_unique<State>();
    HudData model;
    if(!model.loadHud(dir)) {vrLog("WristHud: %s",model.error.c_str());return false;}
    if(!s->panels.init(model) || !upload(device,model.dds[0],s->body) ||
       !upload(device,model.atlas,s->atlas)) return false;
    // The retail item's idle track is unavailable to the port's HKT loader.
    // In this case Game draws its bind pose, with the dial attached to main.
    std::vector<Vertex> mesh;
    mesh.reserve(model.vertices.size());
    float lo[3]={100,100,100},hi[3]={-100,-100,-100};
    for(auto& v:model.vertices) {
        for(int i=0;i<3;++i) {
            lo[i]=std::min(lo[i],v.p[i]);hi[i]=std::max(hi[i],v.p[i]);
        }
        mesh.push_back({xyz(v.p),{v.uv[0],v.uv[1]},{.5f,.5f},{1,1,1,-1}});
    }
    s->center=(xyz(lo)+xyz(hi))*.5f;
    s->count=UINT(model.indices.size());
    auto buffer=[&](UINT size,UINT flags,const void* ptr,ID3D11Buffer** out) {
        D3D11_BUFFER_DESC b{}; b.ByteWidth=size; b.BindFlags=flags;
        b.Usage=ptr?D3D11_USAGE_IMMUTABLE:D3D11_USAGE_DEFAULT;
        if(!ptr&&flags==D3D11_BIND_VERTEX_BUFFER) {
            b.Usage=D3D11_USAGE_DYNAMIC;b.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
        }
        D3D11_SUBRESOURCE_DATA data{}; data.pSysMem=ptr;
        return SUCCEEDED(device->CreateBuffer(&b,ptr?&data:nullptr,out));
    };
    if(!buffer(UINT(sizeof(Vertex)*mesh.size()),D3D11_BIND_VERTEX_BUFFER,mesh.data(),&s->mesh)||
       !buffer(2*s->count,D3D11_BIND_INDEX_BUFFER,model.indices.data(),&s->index)||
       !buffer(sizeof(Vertex)*maxVertices,D3D11_BIND_VERTEX_BUFFER,nullptr,&s->display)||
       !buffer(sizeof(Basis),D3D11_BIND_CONSTANT_BUFFER,nullptr,&s->transform)) return false;
    ComPtr<ID3DBlob> vs,ps;
    if(!compile("vs","vs_4_0",vs)||!compile("ps","ps_4_0",ps)) return false;
    if(FAILED(device->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&s->vs))||
       FAILED(device->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&s->ps))) return false;
    D3D11_INPUT_ELEMENT_DESC attributes[]={
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(Vertex,p),D3D11_INPUT_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,offsetof(Vertex,uv),D3D11_INPUT_PER_VERTEX_DATA,0},
        {"TEXCOORD",1,DXGI_FORMAT_R32G32_FLOAT,0,offsetof(Vertex,local),D3D11_INPUT_PER_VERTEX_DATA,0},
        {"COLOR",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,offsetof(Vertex,color),D3D11_INPUT_PER_VERTEX_DATA,0}
    };
    if(FAILED(device->CreateInputLayout(attributes,4,vs->GetBufferPointer(),vs->GetBufferSize(),&s->layout)))return false;
    D3D11_SAMPLER_DESC samp{};
    samp.AddressU=samp.AddressV=samp.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
    samp.Filter=D3D11_FILTER_ANISOTROPIC; samp.MaxAnisotropy=8;
    samp.MaxLOD=D3D11_FLOAT32_MAX;
    samp.ComparisonFunc=D3D11_COMPARISON_NEVER;
    D3D11_BLEND_DESC blend{};
    auto& rt=blend.RenderTarget[0];
    rt.BlendEnable=true;rt.SrcBlend=D3D11_BLEND_ONE;
    rt.DestBlend=rt.DestBlendAlpha=D3D11_BLEND_ONE;
    rt.SrcBlendAlpha=D3D11_BLEND_ZERO;
    rt.BlendOp=rt.BlendOpAlpha=D3D11_BLEND_OP_ADD;
    rt.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_ALL;
    D3D11_DEPTH_STENCIL_DESC depth{};
    depth.DepthEnable=false; depth.DepthFunc=D3D11_COMPARISON_ALWAYS;
    if(FAILED(device->CreateSamplerState(&samp,&s->filter))||
       FAILED(device->CreateBlendState(&blend,&s->add))||
       FAILED(device->CreateDepthStencilState(&depth,&s->noDepth))) return false;
    vrLog("WristHud: %u triangles, %u sprites",s->count/3,unsigned(s->panels.atlas.size()));
    state_=std::move(s);
    return true;
}

void WristHud::draw(ID3D11DeviceContext* ctx,const VrFrame& f,int eye,const GloveInfo& info,bool srgb) {
    if(!state_||!ctx||unsigned(eye)>1||!f.eye[eye].ok) return;
    auto& s=*state_;
    Basis transform;
    if(!placement(transform,f,info,s.center)) return;
    transform.srgb=srgb?1.f:0.f;
    s.panels.build(info);
    auto& vertices=s.panels.vertices;
    if(vertices.empty()||vertices.size()>maxVertices) return;
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if(FAILED(ctx->Map(s.display.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped))) return;
    std::memcpy(mapped.pData,vertices.data(),vertices.size()*sizeof(Vertex));
    ctx->Unmap(s.display.Get(),0);
    ctx->UpdateSubresource(s.transform.Get(),0,nullptr,&transform,0,0);
    UINT stride=sizeof(Vertex),offset=0;
    ctx->IASetVertexBuffers(0,1,s.mesh.GetAddressOf(),&stride,&offset);
    ctx->IASetIndexBuffer(s.index.Get(),DXGI_FORMAT_R16_UINT,0);
    ctx->IASetInputLayout(s.layout.Get());
    ctx->VSSetShader(s.vs.Get(),nullptr,0);
    ctx->PSSetShader(s.ps.Get(),nullptr,0);
    ctx->VSSetConstantBuffers(1,1,s.transform.GetAddressOf());
    ctx->PSSetConstantBuffers(1,1,s.transform.GetAddressOf());
    ctx->PSSetSamplers(0,1,s.filter.GetAddressOf());
    ctx->PSSetShaderResources(0,1,s.body.GetAddressOf());
    ctx->DrawIndexed(s.count,0,0);
    ctx->OMSetBlendState(s.add.Get(),nullptr,~0u);
    ctx->OMSetDepthStencilState(s.noDepth.Get(),0);
    ctx->IASetVertexBuffers(0,1,s.display.GetAddressOf(),&stride,&offset);
    ctx->PSSetShaderResources(0,1,s.atlas.GetAddressOf());
    ctx->Draw(UINT(vertices.size()),0);
    ctx->OMSetBlendState(nullptr,nullptr,~0u);
    ctx->OMSetDepthStencilState(nullptr,0);
}
