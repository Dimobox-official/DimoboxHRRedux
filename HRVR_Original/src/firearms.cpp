#include "firearms.hpp"
#include "hero_data.hpp"
#include "tracking.hpp"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstddef>
#include <cstring>

extern void vrLog(const char*, ...);

namespace {
using Microsoft::WRL::ComPtr;
using tracking::Vec;
using Vertex = HeroData::Vertex;
struct Transform {
    Vec x; float heat;
    Vec y; float linear;
    Vec z; float layer;
    Vec origin; float scroll;
};
static_assert(sizeof(Transform)==64);

// Keep original BC1 / BC3 mip chains and distinguish colour and data maps.
bool upload(ID3D11Device* device,const std::vector<uint8_t>& data,bool srgb,
            ComPtr<ID3D11ShaderResourceView>& view) {
    auto u=[&](size_t k){UINT n;std::memcpy(&n,data.data()+k,4);return n;};
    if(data.size()<128 || std::memcmp(data.data(),"DDS ",4) || u(4)!=124) return false;
    const bool bc3=u(84)==0x35545844;
    if(!bc3 && u(84)!=0x31545844) return false;
    D3D11_TEXTURE2D_DESC t{};
    t.Width=u(16); t.Height=u(12); t.MipLevels=std::max(1u,u(28));
    if(!t.Width||!t.Height||t.Width>16384||t.Height>16384||t.MipLevels>15) return false;
    t.ArraySize=t.SampleDesc.Count=1;
    if(bc3) t.Format=srgb?DXGI_FORMAT_BC3_UNORM_SRGB:DXGI_FORMAT_BC3_UNORM;
    else t.Format=srgb?DXGI_FORMAT_BC1_UNORM_SRGB:DXGI_FORMAT_BC1_UNORM;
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
cbuffer Camera : register(b0) {
    float3 eye; float mx;
    float3 right; float my;
    float3 up; float bx;
    float3 forward; float by;
}
cbuffer Object : register(b1) {
    float3 X; float heat;
    float3 Y; float linearTarget;
    float3 Z; float layer;
    float3 origin; float scroll;
}
cbuffer Skin : register(b2) { column_major float4x4 bone[96]; }
struct Varying {
    float4 pos : SV_Position;
    float3 q : TEXCOORD0;
    float3 n : TEXCOORD1;
    float2 uv : TEXCOORD2;
};
Varying vs(float3 p:POSITION,float3 n:NORMAL,float2 uv:TEXCOORD,
           uint4 j:BLENDINDICES,float4 w:BLENDWEIGHT) {
    float4x4 M=bone[j.x]*w.x+bone[j.y]*w.y+bone[j.z]*w.z+bone[j.w]*w.w;
    float3 P=mul(M,float4(p,1)).xyz;
    float3 N=mul(M,float4(n,0)).xyz;
    Varying o;
    o.q=origin-eye+X*P.x+Y*P.y+Z*P.z;
    float d=dot(o.q,forward);
    o.pos=float4(mx*dot(o.q,right)+d*bx,my*dot(o.q,up)+d*by,d-.03,d);
    o.n=X*N.x+Y*N.y+Z*N.z;
    o.uv=uv;
    return o;
}
Texture2D metal:register(t0),bump:register(t1),specular:register(t2);
Texture2D emission:register(t3),electric:register(t4);
SamplerState detail:register(s0);
float4 ps(Varying i):SV_Target {
    // CLN receiver panels straddle V=0. Wrapping those coordinates into
    // the empty lower atlas border would leave black strips on the sides.
    float2 uv=float2(i.uv.x,layer<-.5 ? abs(i.uv.y) : i.uv.y);
    float3 v=normalize(-i.q),n=normalize(i.n),rgb;
    if(layer<.5) {
        float3 dx=ddx(i.q),dy=ddy(i.q);
        float2 du=ddx(uv),dv=ddy(uv);
        float s=sign(du.x*dv.y-du.y*dv.x);
        float3 t=(dx*dv.y-dy*du.y)*s,b=(dy*du.x-dx*dv.x)*s;
        t-=n*dot(n,t);
        float2 m=bump.Sample(detail,uv).rg*2-1;
        if(dot(t,t)>1e-22) {
            t=normalize(t);
            b=cross(n,t)*sign(dot(cross(n,t),b));
            n=normalize(n*sqrt(saturate(1-dot(m,m)))+t*m.x+b*m.y);
        }
        float3 light=normalize(float3(-.25,.84,.48));
        float nv=saturate(dot(n,v)),nl=saturate(dot(n,light));
        float3 r=reflect(-v,n);
        float gloss=pow(saturate(dot(normalize(v+light),n)),46);
        float3 sky=lerp(float3(.05,.04,.055),float3(.27,.38,.53),smoothstep(-.4,.65,r.y));
        float3 albedo=metal.Sample(detail,uv).rgb;
        // Dark moving parts still catch ambient light from the metal housing.
        rgb=max(albedo,float3(.008,.010,.014))*(.55+.86*nl+.48*nv);
        rgb+=specular.Sample(detail,uv).rgb*(sky*(.4+.6*pow(1-nv,3))+gloss*1.35);
        rgb+=emission.Sample(detail,uv).rgb*heat;
    } else {
        float rim=pow(1-saturate(abs(dot(n,v))),3);
        float3 spark=electric.Sample(detail,uv+scroll*.4).rgb;
        if(layer<1.5) rgb=float3(.012,.065,.14)+spark*2.35+rim*float3(.15,.55,1);
        else rgb=rim*float3(.012,.06,.12)+spark*.042;
    }
    if(linearTarget<.5) rgb=pow(max(rgb,0),1.0/2.2);
    return float4(rgb,1);
}
)hlsl";

bool compile(const char* entry,const char* profile,ComPtr<ID3DBlob>& bytes) {
    ComPtr<ID3DBlob> error;
    HRESULT result=D3DCompile(shader,sizeof(shader)-1,"Firearms",nullptr,nullptr,entry,profile,
                              D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&bytes,&error);
    if(FAILED(result)&&error) vrLog("Firearms: %s",static_cast<const char*>(error->GetBufferPointer()));
    return SUCCEEDED(result);
}
} // namespace

struct Firearms::State {
    struct Gun {
        Skeleton sk;
        FirearmData::Mode modes[5];
        UINT glassFirst=0,glassCount=0;
        ComPtr<ID3D11ShaderResourceView> maps[5];
        ComPtr<ID3D11Buffer> vertex,index;
    } gun[2];
    std::vector<Xform> pose;
    std::vector<float> world,palette;
    ComPtr<ID3D11Buffer> transform,skin;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11SamplerState> filter;
    ComPtr<ID3D11BlendState> add;
    ComPtr<ID3D11DepthStencilState> readOnly;
};

Firearms::Firearms()=default;
Firearms::~Firearms()=default;

bool Firearms::init(ID3D11Device* device,const char* dir) {
    state_.reset();
    if(!device||!dir) return false;
    auto s=std::make_unique<State>();
    auto buffer=[&](UINT size,UINT flags,const void* ptr,ID3D11Buffer** out) {
        D3D11_BUFFER_DESC b{}; b.ByteWidth=size; b.BindFlags=flags;
        b.Usage=ptr?D3D11_USAGE_IMMUTABLE:D3D11_USAGE_DEFAULT;
        D3D11_SUBRESOURCE_DATA data{}; data.pSysMem=ptr;
        return SUCCEEDED(device->CreateBuffer(&b,ptr?&data:nullptr,out));
    };
    for(int g=0;g<2;++g) {
        auto& gun=s->gun[g];
        FirearmData model;
        if(!model.loadFirearm(dir,g+1)) {
            vrLog("Firearms: %s",model.error.c_str());
            return false;
        }
        if(!upload(device,model.dds[0],true,gun.maps[0]) ||
           !upload(device,model.normals[0],false,gun.maps[1]) ||
           !upload(device,model.specular[0],false,gun.maps[2]) ||
           !upload(device,model.emission[0],true,gun.maps[3]) ||
           (g && !upload(device,model.emission[1],true,gun.maps[4]))) return false;
        if(!buffer(UINT(sizeof(Vertex)*model.vertices.size()),D3D11_BIND_VERTEX_BUFFER,model.vertices.data(),&gun.vertex) ||
           !buffer(UINT(2*model.indices.size()),D3D11_BIND_INDEX_BUFFER,model.indices.data(),&gun.index)) return false;
        gun.sk=std::move(model.sk);
        for(int m=0;m<5;++m) gun.modes[m]=std::move(model.mode[m]);
        gun.glassFirst=model.glassFirst; gun.glassCount=model.glassCount;
    }
    if(!buffer(sizeof(Transform),D3D11_BIND_CONSTANT_BUFFER,nullptr,&s->transform) ||
       !buffer(96*64,D3D11_BIND_CONSTANT_BUFFER,nullptr,&s->skin)) return false;
    ComPtr<ID3DBlob> vs,ps;
    if(!compile("vs","vs_4_0",vs)||!compile("ps","ps_4_0",ps)) return false;
    if(FAILED(device->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&s->vs))||
       FAILED(device->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&s->ps))) return false;
    D3D11_INPUT_ELEMENT_DESC attributes[]={
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(Vertex,p),D3D11_INPUT_PER_VERTEX_DATA,0},
        {"NORMAL",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(Vertex,n),D3D11_INPUT_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,offsetof(Vertex,uv),D3D11_INPUT_PER_VERTEX_DATA,0},
        {"BLENDINDICES",0,DXGI_FORMAT_R8G8B8A8_UINT,0,offsetof(Vertex,j),D3D11_INPUT_PER_VERTEX_DATA,0},
        {"BLENDWEIGHT",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,offsetof(Vertex,w),D3D11_INPUT_PER_VERTEX_DATA,0}
    };
    if(FAILED(device->CreateInputLayout(attributes,5,vs->GetBufferPointer(),vs->GetBufferSize(),&s->layout)))return false;
    D3D11_SAMPLER_DESC samp{};
    samp.AddressU=samp.AddressV=samp.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;
    samp.Filter=D3D11_FILTER_ANISOTROPIC; samp.MaxAnisotropy=16;
    samp.MaxLOD=D3D11_FLOAT32_MAX; samp.MipLODBias=-.45f;
    samp.ComparisonFunc=D3D11_COMPARISON_NEVER;
    D3D11_BLEND_DESC blend{};
    auto& rt=blend.RenderTarget[0];
    rt.BlendEnable=true; rt.SrcBlend=rt.DestBlend=rt.DestBlendAlpha=D3D11_BLEND_ONE;
    rt.SrcBlendAlpha=D3D11_BLEND_ZERO;
    rt.BlendOp=rt.BlendOpAlpha=D3D11_BLEND_OP_ADD;
    rt.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_ALL;
    D3D11_DEPTH_STENCIL_DESC depth{};
    depth.DepthEnable=true; depth.DepthFunc=D3D11_COMPARISON_LESS_EQUAL;
    depth.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ZERO;
    if(FAILED(device->CreateSamplerState(&samp,&s->filter))||
       FAILED(device->CreateBlendState(&blend,&s->add))||
       FAILED(device->CreateDepthStencilState(&depth,&s->readOnly))) return false;
    state_=std::move(s);
    vrLog("Firearms: CLN and NRG meshes, five modes each, Havok motion");
    return true;
}

void Firearms::draw(ID3D11DeviceContext* ctx,const VrFrame& f,const GloveInfo& info,bool srgb) {
    if(!state_||!ctx||info.slot<1||info.slot>2||unsigned(info.mainHand)>1) return;
    const auto& hand=f.hand[info.mainHand];
    if(!hand.grip.ok) return;
    const auto& aim=hand.aim.ok?hand.aim:hand.grip;
    auto& s=*state_;
    auto& gun=s.gun[info.slot-1];
    const auto& mode=gun.modes[std::clamp(info.modeCurrent,1,5)-1];
    const float age=std::max(0.f,info.shotAge);
    const float clock=float(GetTickCount64()%1000000)*.001f;
    if(age<mode.fire.duration)
        mode.fire.sample(age,false,gun.sk,s.pose);
    else if(age<mode.fire.duration+mode.recovery.duration)
        mode.recovery.sample(age-mode.fire.duration,false,gun.sk,s.pose);
    else mode.idle.sample(clock,true,gun.sk,s.pose);
    skinPalette(gun.sk,s.pose,s.world,s.palette);
    s.palette.resize(96*16);
    ctx->UpdateSubresource(s.skin.Get(),0,nullptr,s.palette.data(),0,0);
    Transform t{};
    t.x=tracking::rotate(aim,{1,0,0});
    t.y=tracking::rotate(aim,{0,0,-1});
    t.z=tracking::rotate(aim,{0,1,0});
    // Keep kGunGrip's longitudinal placement. Fletcher's closed hand
    // needs to sit below the solid housing, on the lower handle.
    float y=info.slot==1?.13f:.16f,z=info.slot==1?.015f:.04f;
    t.origin={hand.grip.p[0]-t.y.x*y-t.z.x*z,hand.grip.p[1]-t.y.y*y-t.z.y*z,
              hand.grip.p[2]-t.y.z*y-t.z.z*z};
    t.linear=srgb?1.f:0.f;
    t.heat=info.slot==1?std::max(0.f,1.f-age*3.f):1.f;
    t.scroll=clock;
    UINT stride=sizeof(Vertex),offset=0;
    ctx->IASetVertexBuffers(0,1,gun.vertex.GetAddressOf(),&stride,&offset);
    ctx->IASetIndexBuffer(gun.index.Get(),DXGI_FORMAT_R16_UINT,0);
    ctx->IASetInputLayout(s.layout.Get());
    ctx->VSSetShader(s.vs.Get(),nullptr,0);
    ctx->PSSetShader(s.ps.Get(),nullptr,0);
    ctx->VSSetConstantBuffers(1,1,s.transform.GetAddressOf());
    ctx->VSSetConstantBuffers(2,1,s.skin.GetAddressOf());
    ctx->PSSetConstantBuffers(1,1,s.transform.GetAddressOf());
    ctx->PSSetSamplers(0,1,s.filter.GetAddressOf());
    ID3D11ShaderResourceView* maps[5];
    for(int i=0;i<5;++i) maps[i]=gun.maps[i].Get();
    ctx->PSSetShaderResources(0,5,maps);
    auto drawPart=[&](UINT count,UINT first,float layer) {
        t.layer=layer;
        ctx->UpdateSubresource(s.transform.Get(),0,nullptr,&t,0,0);
        ctx->DrawIndexed(count,first,0);
    };
    drawPart(mode.count,mode.first,info.slot==1?-1.f:0.f);
    if(mode.effectCount) drawPart(mode.effectCount,mode.effectFirst,1);
    if(gun.glassCount) {
        ctx->OMSetBlendState(s.add.Get(),nullptr,~0u);
        ctx->OMSetDepthStencilState(s.readOnly.Get(),0);
        drawPart(gun.glassCount,gun.glassFirst,2);
        ctx->OMSetBlendState(nullptr,nullptr,~0u);
        ctx->OMSetDepthStencilState(nullptr,0);
    }
}
