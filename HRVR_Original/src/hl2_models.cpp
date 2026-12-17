// GPU version of HRMOD_port's local_view.inc HVM1/HVA1 path.
// Uses the player's existing view pack. No Valve assets are embedded here.
#include "hl2_models.hpp"
#include "archive.h"
#include "tracking.hpp"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

extern void vrLog(const char*, ...);

namespace {
using Microsoft::WRL::ComPtr;
using tracking::Vec;
Vec operator+(Vec a,Vec b){ return {a.x+b.x,a.y+b.y,a.z+b.z}; }
Vec operator-(Vec a,Vec b){ return {a.x-b.x,a.y-b.y,a.z-b.z}; }
Vec operator*(Vec v,float k){ return {v.x*k,v.y*k,v.z*k}; }
Vec point(const VrPose& p){return {p.p[0],p.p[1],p.p[2]};}
constexpr unsigned maxBones=128, maxVerts=160000;
constexpr int count=13;
enum { Crowbar=9, Stun=12, Slam=13 };

// HVA bind positions in the local pack's Source units. Each weapon's root
// is its rigid receiver, not the wrist bone animated by the PC camera.
struct Profile {
    const char* name;
    unsigned arms,root;
    Vec grip,tip;
    float scale;
};
constexpr Profile profile[count+1]={
    {},
    {"pistol",    0,35, {-5.70f,-24.4f,56.6f}, {-5.70f,-32.55f,59.42f},.023f},
    {"357",       0,20, {-5.62f,-22.3f,59.3f}, {-5.62f,-34.30f,63.15f},.023f},
    {"smg1",      1,24, {-8.36f,-24.5f,57.4f}, {-8.36f,-39.72f,61.78f},.022f},
    {"ar2",       1, 0, {-5.90f,-15.3f,57.1f}, {-5.90f,-38.37f,61.73f},.023f},
    {"shotgun",   1,24, {-9.84f,-33.5f,59.3f}, {-9.84f,-66.55f,62.24f},.023f},
    {"crossbow",  1,24, {-7.05f,-19.5f,58.4f}, {-7.05f,-44.68f,61.64f},.023f},
    {"rpg",       1, 0, {-16.3f,-33.f,55.8f},  {-16.9f,-51.94f,64.87f},.019f},
    {"grenade",   0,43, {-4.60f,-27.9f,55.8f}, {-4.60f,-27.9f,55.8f}, .019f},
    {"crowbar",   1, 8, {-5.74f,-51.9f,55.6f}, {-5.74f,-58.3f,76.24f},.0254f},
    {"physcannon",1, 0, {-11.f,-30.7f,51.9f},  {-11.f,-69.62f,55.40f},.018f},
    {"bugbait",   0,24, {-4.60f,-26.4f,60.9f}, {-4.60f,-26.4f,60.9f}, .023f},
    {"stunstick", 0, 8, {-5.72f,-51.9f,56.1f}, {-5.72f,-51.9f,73.21f},.0254f},
    {"slam",      1,45, {-0.20f,-21.5f,62.5f}, {-0.20f,-21.5f,62.5f}, .023f}
};
bool melee(int id){return id==Crowbar || id==Stun;}

struct Reader {
    std::vector<uint8_t> bytes;
    size_t cursor=0;
    bool open(const Archives& a,const std::string& path,const char* magic) {
        int fd=-1;
        uint64_t base=0,size=0;
        if(!a.locate(path,fd,base,size) || size<8 || size>(64u<<20) ||
           !a.read(path,bytes) || std::memcmp(bytes.data(),magic,4)) return false;
        cursor=4;
        return true;
    }
    const uint8_t* take(size_t n) {
        if(n>bytes.size()-cursor) return nullptr;
        const auto* p=bytes.data()+cursor;
        cursor+=n;
        return p;
    }
    template<class T> bool read(T& out) {
        auto* p=take(sizeof(T));
        if(!p) return false;
        std::memcpy(&out,p,sizeof(T));
        return true;
    }
    bool done() const {return cursor==bytes.size();}
};
struct Bind {
    float p[3],n[3];
    uint8_t joint[4];
    float weight[3];
};
struct Vertex {
    Bind skin;
    float uv[2];
};
static_assert(sizeof(Bind)==40 && sizeof(Vertex)==48);
struct Bone { float row[3][4]; };
static_assert(sizeof(Bone)==48);
struct Clip {
    float fps=0;
    unsigned frames=0;
    std::vector<Bone> pose;
    float duration() const {return frames>1?(frames-1)/fps:0;}
};
struct Part {
    ComPtr<ID3D11ShaderResourceView> map;
    UINT first=0,vertices=0;
};
struct Gun {
    ComPtr<ID3D11Buffer> vertices;
    std::vector<Part> parts;
    unsigned bones=0;
    Clip idle,fire,reload,draw;
};
struct Transform {
    Vec x;float linear;
    Vec y;float flat;
    Vec z;float heat;
    Vec origin;float blue;
    Vec tip;float size;
};

bool upload(ID3D11Device* device,const uint8_t* rgba,UINT w,UINT h,
            ComPtr<ID3D11ShaderResourceView>& map) {
    D3D11_TEXTURE2D_DESC t{};
    t.Width=w;t.Height=h;t.ArraySize=t.SampleDesc.Count=1;
    t.Format=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    t.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
    t.MiscFlags=D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ComPtr<ID3D11Texture2D> texture;
    if(FAILED(device->CreateTexture2D(&t,nullptr,&texture)) ||
       FAILED(device->CreateShaderResourceView(texture.Get(),nullptr,&map))) return false;
    ComPtr<ID3D11DeviceContext> ctx;
    device->GetImmediateContext(&ctx);
    ctx->UpdateSubresource(texture.Get(),0,nullptr,rgba,w*4,0);
    ctx->GenerateMips(map.Get());
    return true;
}
bool load(ID3D11Device* device,const Archives& a,Gun& gun,const Profile& spec,
          ComPtr<ID3D11ShaderResourceView>& armMap) {
    Reader in;
    std::string base=std::string("data/local/hl2/")+spec.name;
    uint32_t surfaces;
    if(!in.open(a,base+".hvm","HVM1") || !in.read(surfaces) || surfaces>64 || spec.arms>=surfaces) return false;
    std::vector<Vertex> vertices;
    size_t pixels=0;
    for(unsigned i=0;i<surfaces;++i) {
        uint32_t n,w,h;
        if(!in.read(n)||!in.read(w)||!in.read(h)||!n||n%3||n>maxVerts-vertices.size()||
           !w||!h||w>4096||h>4096||(pixels+=w*h)>4u*1024*1024) return false;
        auto* texels=in.take(size_t(w)*h*4);
        auto* model=in.take(n*32);
        if(!texels||!model) return false;
        Part part;
        part.first=UINT(vertices.size());part.vertices=n;
        vertices.resize(vertices.size()+n);
        for(unsigned j=0;j<n;++j) {
            auto& v=vertices[part.first+j];
            std::memcpy(v.uv,model+j*32+24,8);
            for(float uv:v.uv) if(!(std::abs(uv)<1.e5f)) return false;
        }
        // The pack repeats the same 512x512 arm texture in every viewmodel.
        if(i==spec.arms && armMap) part.map=armMap;
        else {
            if(!upload(device,texels,w,h,part.map)) return false;
            if(i==spec.arms) armMap=part.map;
        }
        gun.parts.push_back(std::move(part));
    }
    uint32_t n,tracks;
    if(!in.done() || !in.open(a,base+".hva","HVA1") || !in.read(gun.bones) ||
       gun.bones<=spec.root || gun.bones>maxBones || !in.read(n) || n!=vertices.size() ||
       !in.read(tracks) || !tracks || tracks>32) return false;
    for(auto& v:vertices) {
        auto& b=v.skin;
        if(!in.read(b)) return false;
        float sum=0;
        for(int j=0;j<3;++j) {
            if(b.joint[j]>=gun.bones || !(b.weight[j]>=0.f && b.weight[j]<=1.001f) ||
               !(std::abs(b.p[j])<1.e5f && std::abs(b.n[j])<1.e5f)) return false;
            sum+=b.weight[j];
        }
        if(std::abs(sum-1.f)>.001f) return false;
    }
    for(unsigned i=0;i<tracks;++i) {
        char name[16];
        uint32_t frames;
        float fps;
        if(!in.read(name)||!name[0]||name[15]||!in.read(frames)||!frames||frames>2048||
           !in.read(fps)||!(fps>0&&fps<=240)) return false;
        size_t len=size_t(frames)*gun.bones;
        auto* poses=in.take(sizeof(Bone)*len);
        if(!poses) return false;
        Clip* clip=!std::strcmp(name,"idle")?&gun.idle:!std::strcmp(name,"fire")?&gun.fire:
                   !std::strcmp(name,"reload")?&gun.reload:!std::strcmp(name,"draw")?&gun.draw:nullptr;
        if(!clip) continue;
        if(clip->frames) return false;
        clip->fps=fps;clip->frames=frames;
        clip->pose.resize(len);
        std::memcpy(clip->pose.data(),poses,len*sizeof(Bone));
        for(auto& transform:clip->pose) for(auto& row:transform.row) for(float v:row)
            if(!(std::abs(v)<1.e5f)) return false;
    }
    if(!in.done() || !gun.idle.frames || !gun.fire.frames) return false;
    D3D11_BUFFER_DESC b{};
    b.ByteWidth=UINT(sizeof(Vertex)*vertices.size());
    b.Usage=D3D11_USAGE_IMMUTABLE;b.BindFlags=D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA data{vertices.data(),0,0};
    return SUCCEEDED(device->CreateBuffer(&b,&data,&gun.vertices));
}

Bone lerp(const Bone& a,const Bone& b,float k) {
    Bone out;
    for(int r=0;r<3;++r) for(int c=0;c<4;++c)
        out.row[r][c]=a.row[r][c]+(b.row[r][c]-a.row[r][c])*k;
    return out;
}
// Remove the first-person camera's baked movement before interpolation.
// The receiver stays rigidly on the controller, but slides, shells and
// magazines retain their animation relative to the receiver in both eyes.
Bone relative(const Bone& b,const Bone& root) {
    Bone out{};
    for(int r=0;r<3;++r) for(int c=0;c<4;++c) for(int i=0;i<3;++i)
        out.row[r][c]+=root.row[i][r]*(b.row[i][c]-(c==3?root.row[i][3]:0.f));
    return out;
}
void sample(const Clip& clip,unsigned n,float frame,unsigned anchor,bool flat,Bone* out) {
    const unsigned start=std::min(unsigned(frame),clip.frames-1);
    auto* a=&clip.pose[n*start];
    auto* b=&clip.pose[n*std::min(start+1,clip.frames-1)];
    for(unsigned i=0;i<n;++i) {
        if(flat) out[i]=lerp(a[i],b[i],frame-start);
        else out[i]=lerp(relative(a[i],a[anchor]),relative(b[i],b[anchor]),frame-start);
    }
}
Vec apply(const Bone& b,Vec v) {
    auto mul=[&](int r) {
        auto* p=b.row[r];
        return p[0]*v.x+p[1]*v.y+p[2]*v.z+p[3];
    };
    return {mul(0),mul(1),mul(2)};
}

constexpr char shader[]=R"hlsl(
cbuffer Camera : register(b0) {
    float3 eye; float mx;
    float3 right; float my;
    float3 up; float bx;
    float3 forward; float by;
}
cbuffer Model : register(b1) {
    float3 X; float isLinear;
    float3 Y; float flatMode;
    float3 Z; float heat;
    float3 origin; float blue;
    float3 tip; float size;
}
cbuffer Skin : register(b2) { row_major float3x4 bone[128]; }
struct Varying {
    float4 clip : SV_Position;
    float3 normal : TEXCOORD0;
    float3 q : TEXCOORD1;
    float2 uv : TEXCOORD2;
};
float4 project(float3 q) {
    float d=dot(q,forward);
    return float4(mx*dot(q,right)+d*bx,my*dot(q,up)+d*by,d-lerp(.03,.01524,flatMode),d);
}
Varying vs(float3 vertexPos:POSITION,float3 n:NORMAL,uint4 j:BLENDINDICES,float3 weights:BLENDWEIGHT,float2 uv:TEXCOORD0) {
    float3x4 m=bone[j.x]*weights.x+bone[j.y]*weights.y+bone[j.z]*weights.z;
    float3 p=mul(m,float4(vertexPos,1));
    float3 norm=mul(m,float4(n,0));
    Varying o;
    o.q=origin-eye+X*p.x+Y*p.y+Z*p.z;
    o.clip=project(o.q);
    o.uv=uv;
    o.normal=X*norm.x+Y*norm.y+Z*norm.z;
    return o;
}
Texture2D base:register(t0);
SamplerState detail:register(s0);
float3 flashColor() {return lerp(float3(1,.44,.11),float3(.27,.75,1),blue);}
float3 encode(float3 rgb) {return isLinear>.5 ? rgb : pow(saturate(rgb),1.0/2.2);}
float4 ps(Varying i):SV_Target {
    float4 paint=base.Sample(detail,i.uv);
    clip(paint.a-.5);
    float3 n=normalize(i.normal);
    float3 view=normalize(-i.q);
    float3 light=normalize(float3(-.31,.86,.48));
    float facing=saturate(dot(view,n)), nl=saturate(dot(n,light));
    float gloss=pow(saturate(dot(n,normalize(light+view))),27);
    float3 rgb=paint.rgb*(.62+.77*nl+.43*facing)+.065*gloss+.022*pow(1-facing,3);
    float3 toFlash=tip-eye-i.q;
    rgb+=paint.rgb*flashColor()*heat*(1.9/(1+32*dot(toFlash,toFlash)));
    return float4(encode(rgb),1);
}
Varying fxVS(uint id : SV_VertexID) {
    Varying o;
    float2 uv=float2((id<<1)&2,id&2)*2-1;
    o.q=tip-eye+(right*uv.x+up*uv.y)*size;
    o.clip=project(o.q);
    o.uv=uv;
    o.normal=0;
    return o;
}
float4 fxPS(Varying i):SV_Target {
    float2 p=i.uv;
    float r=dot(p,p);
    clip(1-r);
    float rays=abs(p.x*p.y)*10;
    float a=heat*(.69*pow(1-r,4)+.47*max(0.,1-rays)*(1-r)+exp(-24*r));
    float3 color=lerp(flashColor(),float3(1,1,.93),exp(-19*r));
    return float4(encode(a*color),0);
}
)hlsl";
bool compile(const char* name,const char* profile,ComPtr<ID3DBlob>& code) {
    ComPtr<ID3DBlob> errors;
    auto hr=D3DCompile(shader,sizeof shader-1,"HVM1",nullptr,nullptr,name,profile,
                       D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);
    if(FAILED(hr)&&errors) vrLog("HVM shader: %s",static_cast<const char*>(errors->GetBufferPointer()));
    return SUCCEEDED(hr);
}
} // namespace

struct Hl2Models::State {
    Gun guns[count+1];
    ComPtr<ID3D11VertexShader> vs,flashVS;
    ComPtr<ID3D11PixelShader> ps,flashPS;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11Buffer> transform,skin;
    ComPtr<ID3D11SamplerState> filter;
    ComPtr<ID3D11DepthStencilState> readOnly;
    ComPtr<ID3D11BlendState> add;
    std::array<Bone,maxBones> pose{};
    int previousId=0;
    bool tracking=false;
    uint64_t last=0;
    float lagX=0,lagY=0,lastYaw=0,lastPitch=0,phase=0,speed=0,drawAge=0;
    void update(const GloveInfo& info,uint64_t now) {
        bool change=previousId!=info.hl2Weapon || now<last || now-last>500;
        float dt=change?0:float(now-last)*.001f;
        last=now;
        if(change) {
            // Suppress a delayed deploy animation when re-entering the game.
            drawAge=previousId && previousId!=info.hl2Weapon?0:10;
            tracking=false;
            previousId=info.hl2Weapon;
            lagX=lagY=phase=speed=0;
        }
        drawAge+=dt;
        if(info.reloadProgress>=0 || info.shotAge<.5f) drawAge=10;
        if(!info.flat) return;
        const float k=1.f-std::exp(-7.f*dt);
        speed+=(std::clamp(info.hl2Speed,0.f,1.f)-speed)*k;
        phase+=dt*(5+7*speed);
        const float yaw=info.hl2Yaw/tracking::deg,pitch=info.hl2Pitch/tracking::deg;
        if(tracking) {
            const float decay=std::exp(-9.f*dt);
            lagX=std::clamp(lagX*decay+std::remainder(yaw-lastYaw,6.2831853f),-.15f,.15f);
            lagY=std::clamp(lagY*decay+pitch-lastPitch,-.15f,.15f);
        }
        tracking=true;lastYaw=yaw;lastPitch=pitch;
    }
};
Hl2Models::Hl2Models()=default;
Hl2Models::~Hl2Models()=default;

bool Hl2Models::init(ID3D11Device* device,const char* dir) {
    state_.reset();
    if(!device || !dir) return false;
    Archives a;
    if(!a.mountExtra(std::string(dir)+"/pc_arch_hl2view.bin")) return false;
    auto s=std::make_unique<State>();
    ComPtr<ID3D11ShaderResourceView> armMap;
    int loaded=0;
    for(int id=1;id<=count;++id) {
        Gun data;
        if(!load(device,a,data,profile[id],armMap)) {
            vrLog("HL2: invalid or missing model %s",profile[id].name);
            continue;
        }
        ++loaded;
        s->guns[id]=std::move(data);
    }
    if(!loaded) return false;
    D3D11_BUFFER_DESC b{};b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    b.ByteWidth=sizeof(Transform);
    if(FAILED(device->CreateBuffer(&b,nullptr,&s->transform))) return false;
    b.ByteWidth=sizeof(s->pose);
    if(FAILED(device->CreateBuffer(&b,nullptr,&s->skin))) return false;
    ComPtr<ID3DBlob> vs,ps,fxVS,fxPS;
    if(!compile("vs","vs_4_0",vs)||!compile("ps","ps_4_0",ps)||
       !compile("fxVS","vs_4_0",fxVS)||!compile("fxPS","ps_4_0",fxPS)) return false;
    D3D11_INPUT_ELEMENT_DESC format[]={
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"NORMAL",0,DXGI_FORMAT_R32G32B32_FLOAT,0,12,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"BLENDINDICES",0,DXGI_FORMAT_R8G8B8A8_UINT,0,24,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"BLENDWEIGHT",0,DXGI_FORMAT_R32G32B32_FLOAT,0,28,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,40,D3D11_INPUT_PER_VERTEX_DATA,0}};
    if(FAILED(device->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&s->vs))||
       FAILED(device->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&s->ps))||
       FAILED(device->CreateVertexShader(fxVS->GetBufferPointer(),fxVS->GetBufferSize(),nullptr,&s->flashVS))||
       FAILED(device->CreatePixelShader(fxPS->GetBufferPointer(),fxPS->GetBufferSize(),nullptr,&s->flashPS))||
       FAILED(device->CreateInputLayout(format,5,vs->GetBufferPointer(),vs->GetBufferSize(),&s->layout))) return false;
    D3D11_SAMPLER_DESC samp{};
    samp.AddressU=samp.AddressV=samp.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;
    samp.Filter=D3D11_FILTER_ANISOTROPIC;samp.MaxAnisotropy=16;
    samp.MaxLOD=D3D11_FLOAT32_MAX;samp.MipLODBias=-.25f;
    samp.ComparisonFunc=D3D11_COMPARISON_NEVER;
    D3D11_BLEND_DESC blend{};
    auto& rt=blend.RenderTarget[0];
    rt.BlendEnable=true;rt.SrcBlend=rt.DestBlend=rt.DestBlendAlpha=D3D11_BLEND_ONE;
    rt.SrcBlendAlpha=D3D11_BLEND_ZERO;
    rt.BlendOp=rt.BlendOpAlpha=D3D11_BLEND_OP_ADD;
    rt.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_ALL;
    D3D11_DEPTH_STENCIL_DESC depth{};
    depth.DepthEnable=true;depth.DepthFunc=D3D11_COMPARISON_LESS_EQUAL;
    depth.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ZERO;
    if(FAILED(device->CreateSamplerState(&samp,&s->filter))||
       FAILED(device->CreateBlendState(&blend,&s->add))||
       FAILED(device->CreateDepthStencilState(&depth,&s->readOnly))) return false;
    vrLog("HL2: %d/13 local HVM1 models with HVA1 motion",loaded);
    state_=std::move(s);
    return true;
}
bool Hl2Models::has(int id) const {
    return state_ && id>=1 && id<=count && state_->guns[id].vertices;
}
float Hl2Models::muzzle(int id) {
    if(id<1||id>count) return 0.f;
    auto& p=profile[id];
    return p.scale*(melee(id)?p.tip.z-p.grip.z:p.grip.y-p.tip.y);
}

void Hl2Models::draw(ID3D11DeviceContext* ctx,const VrFrame& f,const GloveInfo& info,bool srgb) {
    const int id=info.hl2Weapon;
    if(!ctx || !has(id) || info.terminal || unsigned(info.mainHand)>1) return;
    const auto& hand=f.hand[info.mainHand];
    if(!info.flat && !hand.grip.ok) return;
    auto& s=*state_;
    auto& gun=s.guns[id];
    auto& spec=profile[id];
    uint64_t now=info.hudTimeMs?info.hudTimeMs:GetTickCount64();
    s.update(info,now);
    float clock=float(now%1000000)*.001f;
    float age=std::max(0.f,info.shotAge);
    auto* action=&gun.idle;
    float frame=std::fmod(clock*action->fps,float(std::max(1u,action->frames-1)));
    if(info.reloadProgress>=0 && gun.reload.frames) {
        action=&gun.reload;
        frame=std::clamp(info.reloadProgress,0.f,1.f)*(action->frames-1);
    } else if(age<gun.fire.duration()) {
        action=&gun.fire;
        frame=age*action->fps;
    } else if(info.flat && s.drawAge<gun.draw.duration()) {
        action=&gun.draw;
        frame=s.drawAge*action->fps;
    }
    sample(*action,gun.bones,frame,spec.root,info.flat,s.pose.data());
    // The PC animation parks the remote in a second, off-screen hand.
    // Its rigid triangles all use bone 44. Collapse them in VR so the
    // remote does not float beside the player's independently tracked hand.
    if(!info.flat && id==Slam) s.pose[44]={};
    ctx->UpdateSubresource(s.skin.Get(),0,nullptr,s.pose.data(),0,0);

    Transform t{};
    t.linear=srgb?1.f:0.f;
    t.blue=id==4?1.f:0.f;
    t.heat=(id<=5||id==7)&&action==&gun.fire?std::max(0.f,1.f-age/.069f):0.f;
    t.size=id==5||id==7?.126f:.081f;
    const auto tip=apply(s.pose[spec.root],spec.tip);
    if(info.flat) {
        // Source (+X forward, +Y left, +Z up) to the flat eye. Match the
        // port's sway and gait without injecting that motion into OpenXR.
        const float side=std::sin(s.phase-.22f)*s.speed;
        const float bob=-.16f*std::cos(2.f*s.phase)*s.speed+.034f*std::sin(clock*1.95f);
        const float roll=side*.013f+std::clamp(s.lagX,-.12f,.12f)*.12f;
        const float c=std::cos(roll),r=std::sin(roll);
        Vec right=tracking::rotate(f.head,{1,0,0}),up=tracking::rotate(f.head,{0,1,0});
        Vec forward=tracking::rotate(f.head,{0,0,-1});
        float pitch=-s.lagY*.21f+.006f*std::max(0.f,1.f-age*6);
        t.flat=1.f;
        t.x=(forward+right*(s.lagX*.24f)+up*pitch)*.0254f;
        t.y=(right*(-c)+up*(-r))*.0254f;
        t.z=(right*(-r)+up*c)*.0254f;
        t.origin=point(f.head)+(right*(side*.25f)+up*bob)*.0254f;
    } else {
        const auto& aim=melee(id)||!hand.aim.ok?hand.grip:hand.aim;
        Vec right=tracking::rotate(aim,{1,0,0});
        Vec forward=tracking::rotate(aim,{0,0,-1});
        Vec up=tracking::rotate(aim,{0,1,0});
        // Bind-space +X left, -Y barrel, +Z top. Crowbar and baton handles
        // instead run along +Z and sit inside the same fist as the katana.
        t.x=right*(-spec.scale);
        t.y=(melee(id)?up:forward*(-1.f))*spec.scale;
        t.z=(melee(id)?forward:up)*spec.scale;
        float kick=melee(id)?0.f:std::max(0.f,1.f-age*7.f)*(id==2||id==5?.019f:.010f);
        t.origin=point(hand.grip)-t.x*spec.grip.x-t.y*spec.grip.y-t.z*spec.grip.z-forward*kick;
    }
    t.tip=t.origin+t.x*tip.x+t.y*tip.y+t.z*tip.z;
    ctx->UpdateSubresource(s.transform.Get(),0,nullptr,&t,0,0);
    UINT stride=sizeof(Vertex),offset=0;
    ctx->IASetVertexBuffers(0,1,gun.vertices.GetAddressOf(),&stride,&offset);
    ctx->IASetInputLayout(s.layout.Get());
    ctx->VSSetShader(s.vs.Get(),nullptr,0);
    ctx->PSSetShader(s.ps.Get(),nullptr,0);
    ctx->VSSetConstantBuffers(1,1,s.transform.GetAddressOf());
    ctx->VSSetConstantBuffers(2,1,s.skin.GetAddressOf());
    ctx->PSSetConstantBuffers(1,1,s.transform.GetAddressOf());
    ctx->PSSetSamplers(0,1,s.filter.GetAddressOf());
    for(unsigned i=0;i<gun.parts.size();++i) {
        if(!info.flat && i==spec.arms) continue;
        // The shotgun shell is parked below the flat camera when not loading.
        if(!info.flat && id==5 && i==0 && action!=&gun.reload) continue;
        auto& surface=gun.parts[i];
        ctx->PSSetShaderResources(0,1,surface.map.GetAddressOf());
        ctx->Draw(surface.vertices,surface.first);
    }
    if(t.heat>0.f) {
        ctx->IASetInputLayout(nullptr);
        ctx->VSSetShader(s.flashVS.Get(),nullptr,0);
        ctx->PSSetShader(s.flashPS.Get(),nullptr,0);
        ctx->OMSetBlendState(s.add.Get(),nullptr,~0u);
        ctx->OMSetDepthStencilState(s.readOnly.Get(),0);
        ctx->Draw(3,0);
        ctx->OMSetBlendState(nullptr,nullptr,~0u);
        ctx->OMSetDepthStencilState(nullptr,0);
    }
}

