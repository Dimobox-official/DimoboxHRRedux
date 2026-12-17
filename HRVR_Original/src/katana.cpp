#include "katana.hpp"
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
using Group = HeroData::Group;
using Vertex = HeroData::Vertex;
struct Transform {
    Vec x; float stop;
    Vec y; float linear;
    Vec z; float layer;
    Vec origin; float scroll;
};
static_assert(sizeof(Transform)==64);

// Five BC1 maps plus the translucent BC3 effect. Keep authored mip levels.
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
    float3 X; float stop;
    float3 Y; float linearTarget;
    float3 Z; float layer;
    float3 origin; float scroll;
}
struct Varying {
    float4 pos : SV_Position;
    float3 q : TEXCOORD0;
    float3 n : TEXCOORD1;
    float2 uv : TEXCOORD2;
    float wall : SV_ClipDistance0;
};
Varying vs(float3 p:POSITION,float3 n:NORMAL,float2 uv:TEXCOORD) {
    Varying o;
    o.q=origin-eye+X*p.x+Y*p.y+Z*p.z;
    float d=dot(o.q,forward);
    o.pos=float4(mx*dot(o.q,right)+d*bx,my*dot(o.q,up)+d*by,d-.03,d);
    o.n=X*n.x+Y*n.y+Z*n.z;
    o.uv=uv;
    o.wall=stop-p.y;
    return o;
}

Texture2D metal:register(t0),bump:register(t1),specular:register(t2);
Texture2D emission:register(t3),gradient:register(t4),electric:register(t5);
SamplerState detail:register(s0);
float4 ps(Varying i):SV_Target {
    float2 uv=i.uv;
    float3 rgb;
    if(layer<.5) {
        float3 v=normalize(-i.q),n=normalize(i.n);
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
        float3 key=normalize(float3(-.25,.84,.48));
        float3 h=normalize(v+key);
        float nv=saturate(dot(n,v)),nl=saturate(dot(n,key));
        float3 base=metal.Sample(detail,uv).rgb;
        float3 spec=specular.Sample(detail,uv).rgb;
        float3 r=reflect(-v,n);
        float glint=pow(saturate(dot(h,n)),52);
        float3 sky=lerp(float3(.04,.04,.055),float3(.27,.38,.53),smoothstep(-.4,.65,r.y));
        rgb=base*(.53+.85*nl+.48*nv);
        rgb+=spec*(sky*(.3+.7*pow(1-nv,3))+glint*1.35);
        rgb+=emission.Sample(detail,uv).rgb*2;
    } else if(layer<1.5) {
        float3 tint=float3(.145098,.505882,.686275);
        rgb=emission.Sample(detail,uv).rgb*2+tint*(.16+.42*specular.Sample(detail,uv).g);
    } else if(layer<2.5) {
        float4 spark=electric.Sample(detail,uv*3+scroll);
        rgb=spark.rgb*(8*spark.a);
    } else {
        rgb=gradient.Sample(detail,uv).rgb*1.50526;
    }
    if(linearTarget<.5) rgb=pow(max(rgb,0),1.0/2.2);
    return float4(rgb,1);
}
)hlsl";

bool compile(const char* entry,const char* profile,ComPtr<ID3DBlob>& bytes) {
    ComPtr<ID3DBlob> error;
    HRESULT result=D3DCompile(shader,sizeof(shader)-1,"Katana",nullptr,nullptr,entry,profile,
                              D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&bytes,&error);
    if(FAILED(result)&&error) vrLog("Katana: %s",static_cast<const char*>(error->GetBufferPointer()));
    return SUCCEEDED(result);
}
} // namespace

struct Katana::State {
    std::vector<Group> groups;
    ComPtr<ID3D11ShaderResourceView> maps[6];
    ComPtr<ID3D11Buffer> vertex,index,transform;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11SamplerState> filter;
    ComPtr<ID3D11BlendState> add;
    ComPtr<ID3D11DepthStencilState> readOnly;
};

Katana::Katana()=default;
Katana::~Katana()=default;

bool Katana::init(ID3D11Device* device,const char* dir) {
    state_.reset();
    if(!device||!dir) return false;
    HeroData model;
    if(!model.loadKatana(dir)) {vrLog("Katana: %s",model.error.c_str());return false;}
    auto s=std::make_unique<State>();
    if(!upload(device,model.dds[0],true,s->maps[0]) ||
       !upload(device,model.normals[0],false,s->maps[1]) ||
       !upload(device,model.specular[0],false,s->maps[2]) ||
       !upload(device,model.emission[0],true,s->maps[3]) ||
       !upload(device,model.dds[1],true,s->maps[4]) ||
       !upload(device,model.emission[2],true,s->maps[5])) return false;
    auto buffer=[&](UINT size,UINT flags,const void* ptr,ID3D11Buffer** out) {
        D3D11_BUFFER_DESC b{}; b.ByteWidth=size; b.BindFlags=flags;
        b.Usage=ptr?D3D11_USAGE_IMMUTABLE:D3D11_USAGE_DEFAULT;
        D3D11_SUBRESOURCE_DATA data{}; data.pSysMem=ptr;
        return SUCCEEDED(device->CreateBuffer(&b,ptr?&data:nullptr,out));
    };
    if(!buffer(UINT(sizeof(Vertex)*model.vertices.size()),D3D11_BIND_VERTEX_BUFFER,model.vertices.data(),&s->vertex)||
       !buffer(UINT(2*model.indices.size()),D3D11_BIND_INDEX_BUFFER,model.indices.data(),&s->index)||
       !buffer(sizeof(Transform),D3D11_BIND_CONSTANT_BUFFER,nullptr,&s->transform)) return false;
    ComPtr<ID3DBlob> vs,ps;
    if(!compile("vs","vs_4_0",vs)||!compile("ps","ps_4_0",ps)) return false;
    if(FAILED(device->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&s->vs))||
       FAILED(device->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&s->ps))) return false;
    D3D11_INPUT_ELEMENT_DESC attributes[]={
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(Vertex,p),D3D11_INPUT_PER_VERTEX_DATA,0},
        {"NORMAL",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(Vertex,n),D3D11_INPUT_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,offsetof(Vertex,uv),D3D11_INPUT_PER_VERTEX_DATA,0}
    };
    if(FAILED(device->CreateInputLayout(attributes,3,vs->GetBufferPointer(),vs->GetBufferSize(),&s->layout)))return false;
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
    s->groups=std::move(model.groups);
    state_=std::move(s);
    vrLog("Katana: sword_energetic, four layers, six original maps");
    return true;
}

void Katana::draw(ID3D11DeviceContext* ctx,const VrFrame& f,const GloveInfo& info,bool srgb) {
    if(!state_||!ctx||info.slot!=3||unsigned(info.mainHand)>1) return;
    const auto& grip=f.hand[info.mainHand].grip;
    if(!grip.ok) return;
    Transform t{};
    t.x=tracking::rotate(grip,{1,0,0});
    t.y=tracking::rotate(grip,{0,0,-1});
    t.z=tracking::rotate(grip,{0,1,0});
    // Motion already aligned the two grips. Match xr.swordGuard's signed
    // projection so changing the leading hand never swaps the blade's ends.
    const auto& support=f.hand[1-info.mainHand].grip;
    float guard=.12f;
    if(info.twoHand && support.ok)
        guard+=.5f*std::clamp(-tracking::relativePosition(grip,support).z,-.14f,.14f);
    t.origin={grip.p[0]+t.y.x*guard,grip.p[1]+t.y.y*guard,grip.p[2]+t.y.z*guard};
    t.stop=.88f*std::clamp(info.bladeFraction,0.f,1.f);
    t.linear=srgb?1.f:0.f;
    t.scroll=float(GetTickCount64()%10000)/10000.f;
    auto& s=*state_;
    UINT stride=sizeof(Vertex),offset=0;
    ctx->IASetVertexBuffers(0,1,s.vertex.GetAddressOf(),&stride,&offset);
    ctx->IASetIndexBuffer(s.index.Get(),DXGI_FORMAT_R16_UINT,0);
    ctx->IASetInputLayout(s.layout.Get());
    ctx->VSSetShader(s.vs.Get(),nullptr,0);
    ctx->PSSetShader(s.ps.Get(),nullptr,0);
    ctx->VSSetConstantBuffers(1,1,s.transform.GetAddressOf());
    ctx->PSSetConstantBuffers(1,1,s.transform.GetAddressOf());
    ctx->PSSetSamplers(0,1,s.filter.GetAddressOf());
    ID3D11ShaderResourceView* maps[6];
    for(int i=0;i<6;++i) maps[i]=s.maps[i].Get();
    ctx->PSSetShaderResources(0,6,maps);
    for(const auto& part:s.groups) {
        if(part.surface==Group::Core) {
            ctx->OMSetBlendState(s.add.Get(),nullptr,~0u);
            ctx->OMSetDepthStencilState(s.readOnly.Get(),0);
        }
        t.layer=float(part.surface);
        ctx->UpdateSubresource(s.transform.Get(),0,nullptr,&t,0,0);
        ctx->DrawIndexed(part.count,part.first,0);
    }
    ctx->OMSetBlendState(nullptr,nullptr,~0u);
    ctx->OMSetDepthStencilState(nullptr,0);
}
