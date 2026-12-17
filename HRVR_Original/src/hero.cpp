#include "hero.hpp"
#include "hero_data.hpp"
#include "tracking.hpp"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <array>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstddef>

extern void vrLog(const char* fmt,...);
namespace {
using namespace Microsoft::WRL;
using V=tracking::Vec;
using tracking::rotate;
V operator+(V a,V b){ return {a.x+b.x,a.y+b.y,a.z+b.z}; }
V operator-(V a,V b){ return {a.x-b.x,a.y-b.y,a.z-b.z}; }
V operator*(V a,float k){ return {a.x*k,a.y*k,a.z*k}; }
float dot(V a,V b){ return a.x*b.x+a.y*b.y+a.z*b.z; }
V unit(V a){return a*(1.f/std::sqrt(std::max(dot(a,a),1.e-12f)));}
V vec(const float* a){return {a[0],a[1],a[2]};}
using Mat=std::array<float,16>;
Mat about(V k,float a,V p) {
    float c=std::cos(a), s=std::sin(a), t=1-c, x=k.x,y=k.y,z=k.z;
    Mat m={t*x*x+c,t*x*y+s*z,t*x*z-s*y,0,
           t*x*y-s*z,t*y*y+c,t*y*z+s*x,0,
           t*x*z+s*y,t*y*z-s*x,t*z*z+c,0,0,0,0,1};
    const float q[]={p.x,p.y,p.z};
    for(int i=0;i<3;i++) m[12+i]=q[i]-(m[i]*p.x+m[4+i]*p.y+m[8+i]*p.z);
    return m;
}
Mat mul(const Mat& a,const float* b) {
    Mat m;mat4Mul(a.data(),b,m.data());return m;
}
struct Palette { Mat bones[256]; float linearTarget,hasNormal,pad[2]; };
struct Rig {
    int fingers[5][3]{},root=-1,cuff=-1;
    std::vector<int> bones;
    V fd,sd,nd,hp;
    std::array<float,4> turns[5][3]{};
    bool setup(const HeroData& model,const std::vector<Mat>& ref,int h) {
        const std::string side=h?"Right":"Left";
        root=model.bone(side+"Hand");
        if(root<0) return false;
        bones.push_back(root);
        for(auto suffix:{"HandRoll","ForeArmAuxRoll2"}) {
            int b=model.bone(side+suffix);
            if(b>=0) bones.push_back(b);
        }
        cuff=bones.back();
        const char* names[]={"Thumb","Index","Middle","Ring","Pinky"};
        for(int i=0;i<5;i++) for(int j=0;j<3;j++) {
            int b=model.bone(side+"Hand"+names[i]+std::to_string(j+1));
            if(b<0) return false;
            bones.push_back(b);
            fingers[i][j]=b;
        }
        auto pos=[&](int b){return vec(ref[b].data()+12);};
        hp=pos(root);
        fd=unit(pos(fingers[2][0])-hp);
        sd=pos(fingers[4][0])-pos(fingers[1][0]);
        sd=unit(sd-fd*dot(fd,sd));
        nd=cross(fd,sd);
        V tip=pos(fingers[0][2]);
        if(dot(nd,tip-hp)<0) nd=nd*-1;
        // The reference pose already has curved and splayed fingers. A single
        // hinge axis would leave the thumb pointing out of a closed fist.
        // Fit each phalanx to the curved grip in this hand's own bind basis.
        for(int i=0;i<5;i++){
            V target[3]={nd*.94f+fd*.34f,nd*.22f-fd*.97f,nd*-.88f-fd*.48f};
            if(!i) {
                target[0]=nd*.67f+fd*.72f-sd*.16f;
                target[1]=nd*.18f+fd*.45f+sd*.88f;
                target[2]=nd*-.16f+fd*.15f+sd*.97f;
            }
            Mat full={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
            for(int j=0;j<3;j++){
                int k=std::min(j,1);
                V from=unit(pos(fingers[i][k+1])-pos(fingers[i][k]));
                from=vec(full.data())*from.x+vec(full.data()+4)*from.y+vec(full.data()+8)*from.z;
                V to=unit(target[j]), axis=unit(cross(from,to));
                float angle=std::acos(std::clamp(dot(from,to),-1.f,1.f));
                if(dot(axis,axis)<.9f)angle=0;
                turns[i][j]={dot(axis,vec(full.data())),dot(axis,vec(full.data()+4)),
                             dot(axis,vec(full.data()+8)),angle};
                full=mul(about(axis,angle,{}),full.data());
            }
        }
        return dot(nd,nd)>.99f;
    }
    void pose(const VrHand& hand,int h,const GloveInfo& info,const std::vector<Mat>& ref,
              const std::vector<float>& invBind,Palette& out) const {
        auto pressure=[](float f){return std::isfinite(f)?std::clamp(f,0.f,1.f):0.f;};
        const float grip=pressure(hand.squeeze);
        float curl[]={hand.thumbTouch?.75f:.08f,std::max(pressure(hand.trigger),hand.idxTouch?.25f:0.f),grip,grip,grip};
        if(info.drawGun && info.mainHand==h && (info.slot==1||info.slot==2)) {
            curl[0]=.78f;curl[1]=.31f+.46f*pressure(hand.trigger);
            std::fill(curl+2,curl+5,.88f);
        } else if(info.drawGun && info.twoHand && h!=info.mainHand) {
            curl[0]=.50f;std::fill(curl+1,curl+5,.64f);
        } else if((!info.terminal && info.slot==3 && info.mainHand==h) || (info.twoHand && h!=info.mainHand)){
            curl[0]=.80f;std::fill(curl+1,curl+5,.9f);
        } else if(info.heldMask&(1<<h)){
            curl[0]=.55f;std::fill(curl+1,curl+5,.6f);
        } else if(hand.b2 && !h) {
            curl[0]=.9f;curl[1]=curl[3]=curl[4]=1;curl[2]=0;
        } else if(grip>.72f && hand.trigger>.72f) curl[0]=std::max(.8f,curl[0]);
        const VrPose& p=hand.grip;
        V F=rotate(p,{0,-1,0}),S=rotate(p,{0,0,1}),N=rotate(p,{h?-1.f:1.f,0,0});
        // Centre the controller on the hollow of the fist, between the
        // proximal joints and palm, including when a katana is equipped.
        V wrist=vec(p.p)-F*.056f-N*.023f-S*.010f;
        V x=F*fd.x+S*sd.x+N*nd.x,y=F*fd.y+S*sd.y+N*nd.y,z=F*fd.z+S*sd.z+N*nd.z;
        V t=wrist-x*hp.x-y*hp.y-z*hp.z;
        Mat world={x.x,x.y,x.z,0,y.x,y.y,y.z,0,z.x,z.y,z.z,0,t.x,t.y,t.z,1};
        // Collapse non-hand weights to the forearm, as Game::vrDraw does.
        Mat tail=mul(world,ref[cuff].data());
        std::fill(tail.begin(),tail.begin()+12,0.f);
        std::fill_n(out.bones,ref.size(),tail);
        for(int b:bones) out.bones[b]=ref[b];
        for(int i=0;i<5;i++) {
            // Apply distal rotations first so each parent transports its
            // children's curl axes along with the already posed joints.
            for(int j=2;j>=0;j--) {
                V pivot=vec(out.bones[fingers[i][j]].data()+12);
                const auto& r=turns[i][j];
                Mat turn=about(vec(r.data()),r[3]*curl[i],pivot);
                for(int k=j;k<3;k++){
                    Mat& bone=out.bones[fingers[i][k]];
                    bone=mul(turn,bone.data());
                }
            }
        }
        for(int b:bones) out.bones[b]=mul(mul(world,out.bones[b].data()),&invBind[b*16]);
    }
};
// Upload the original block-compressed mip chain. No thumbnail decode or
// intermediate resize. The gloves use Fletcher's own DXT1 maps.
bool dds(ID3D11Device* device,const std::vector<uint8_t>& bytes,bool srgb,
         ComPtr<ID3D11ShaderResourceView>& out) {
    if(bytes.size()<128 || std::memcmp(bytes.data(),"DDS ",4)) return false;
    auto u=[&](int i){UINT n;std::memcpy(&n,bytes.data()+i,4);return n;};
    UINT width=u(16),height=u(12),levels=std::max(1u,u(28));
    if(!width||!height||width>16384||height>16384||levels>15||u(4)!=124) return false;
    const UINT fourcc=u(84);
    DXGI_FORMAT fmt;
    if(fourcc==0x31545844) fmt=srgb?DXGI_FORMAT_BC1_UNORM_SRGB:DXGI_FORMAT_BC1_UNORM;
    else if(fourcc==0x35545844) fmt=srgb?DXGI_FORMAT_BC3_UNORM_SRGB:DXGI_FORMAT_BC3_UNORM;
    else return false;
    D3D11_SUBRESOURCE_DATA mips[15]{};
    size_t off=128;
    for(UINT i=0;i<levels;i++) {
        UINT pitch=std::max(1u,((width>>i)+3)/4)*(fourcc==0x31545844?8:16);
        UINT n=pitch*std::max(1u,((height>>i)+3)/4);
        if(n>bytes.size()-off) return false;
        mips[i]={bytes.data()+off,pitch,n};
        off+=n;
    }
    D3D11_TEXTURE2D_DESC t{};
    t.Width=width;t.Height=height;t.MipLevels=levels;t.ArraySize=t.SampleDesc.Count=1;
    t.Format=fmt;t.Usage=D3D11_USAGE_IMMUTABLE;t.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> texture;
    return SUCCEEDED(device->CreateTexture2D(&t,mips,&texture)) &&
        SUCCEEDED(device->CreateShaderResourceView(texture.Get(),nullptr,&out));
}
constexpr char code[]=R"hlsl(
cbuffer Camera:register(b0){
    float3 eye; float mx;
    float3 right; float my;
    float3 up; float bx;
    float3 forward; float by;
}
cbuffer Skin:register(b1){
    column_major float4x4 bone[256];
    float linearTarget,hasNormal;float2 pad;
}
struct Mesh {
    float3 p:POSITION;float3 n:NORMAL;float2 uv:TEXCOORD;
    float4 w:BLENDWEIGHT;uint4 j:BLENDINDICES;
};
struct Output {
    float4 pos:SV_Position;float3 n:NORMAL;float2 uv:TEXCOORD0;float3 q:TEXCOORD1;
};
Output vs(Mesh v){
    float4x4 m=bone[v.j.x]*v.w.x+bone[v.j.y]*v.w.y+bone[v.j.z]*v.w.z+bone[v.j.w]*v.w.w;
    float3 q=mul(m,float4(v.p,1)).xyz-eye;
    float d=dot(q,forward);
    Output o;o.pos=float4(mx*dot(q,right)+d*bx,my*dot(q,up)+d*by,d-.03,d);
    o.uv=v.uv;o.q=q;o.n=mul((float3x3)m,v.n);
    return o;
}
Texture2D diffuse:register(t0),normalMap:register(t1),specMap:register(t2),glow:register(t3);
SamplerState detail:register(s0);
float4 ps(Output v):SV_Target {
    float2 uv=v.uv;
    float3 q=v.q;
    float3 dx=ddx(q),dy=ddy(q);
    float2 du=ddx(uv),dv=ddy(uv);
    float det=du.x*dv.y-du.y*dv.x;
    float3 n=normalize(v.n);
    float3 t=(dx*dv.y-dy*du.y)*sign(det);
    float3 b=(dy*du.x-dx*dv.x)*sign(det);
    t-=n*dot(t,n);
    float2 bump=normalMap.Sample(detail,uv).rg*2-1;
    if(hasNormal>0 && dot(t,t)>1e-22) {
        t=normalize(t);
        b=cross(n,t)*sign(dot(cross(n,t),b));
        n=normalize(n*sqrt(saturate(1-dot(bump,bump)))+t*bump.x+b*bump.y);
    }
    float3 view=normalize(-q);
    float3 light=normalize(float3(-.25,.84,.48));
    float spec=dot(specMap.Sample(detail,uv).rgb,float3(.3,.59,.11));
    float highlight=pow(saturate(dot(n,normalize(light+view))),34);
    float edge=pow(1-saturate(dot(view,n)),3);
    float4 col=diffuse.Sample(detail,uv);
    clip(col.a-.3);
    // Small local contrast boost on the glove only, using the next mip
    // of the same art. No scene-space filter or low-resolution hand pass.
    float3 broad=diffuse.SampleLevel(detail,uv,1).rgb;
    float zoom=saturate(1.7-max(length(du),length(dv))*2048);
    float3 base=max(col.rgb*.75,col.rgb+.42*zoom*(col.rgb-broad));
    float3 rgb=base*(.53+.85*saturate(dot(n,light))+.48*saturate(dot(n,view)));
    rgb+=(.07+spec)*float3(.74,.87,1)*(.61*highlight+.36*edge);
    rgb+=glow.Sample(detail,uv).rgb*1.65;
    if(linearTarget<.5) rgb=pow(max(rgb,0),1.0/2.2);
    return float4(rgb,1);
}
)hlsl";
bool compile(const char* entry,const char* profile,ComPtr<ID3DBlob>& compiled){
    ComPtr<ID3DBlob> error;
    HRESULT hr=D3DCompile(code,sizeof(code)-1,"Fletcher",nullptr,nullptr,entry,profile,
        D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&compiled,&error);
    if(FAILED(hr)&&error)vrLog("Fletcher: %s",static_cast<const char*>(error->GetBufferPointer()));
    return SUCCEEDED(hr);
}
} // namespace

struct Hero::State {
    struct Maps {ComPtr<ID3D11ShaderResourceView> base,bump,spec,glow;};
    std::vector<Maps> maps;
    std::vector<HeroData::Group> groups;
    std::vector<float> invBind;
    std::vector<Mat> ref;
    Rig rigs[2];
    Palette skin{};
    ComPtr<ID3D11Buffer> vertex,index,palette;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11SamplerState> filter;
};
Hero::Hero()=default;
Hero::~Hero()=default;
bool Hero::init(ID3D11Device* device,const char* dir){
    state_.reset();
    auto s=std::make_unique<State>();
    HeroData model;
    if(!model.load(dir)) {vrLog("Fletcher: %s",model.error.c_str());return false;}
    size_t n=model.sk.names.size();
    if(!n||n>256||model.sk.invBind.size()!=16*n||model.groups.empty()) return false;
    std::vector<float> ref,pal;
    skinPalette(model.sk,model.sk.ref,ref,pal);
    s->ref.resize(n);
    std::memcpy(s->ref.data(),ref.data(),n*sizeof(Mat));
    for(int h=0;h<2;h++) if(!s->rigs[h].setup(model,s->ref,h))return false;
    s->invBind=std::move(model.sk.invBind);
    s->groups=std::move(model.groups);
    s->maps.resize(model.dds.size());
    for(size_t i=0;i<model.dds.size();i++){
        auto& m=s->maps[i];
        if(!dds(device,model.dds[i],true,m.base))return false;
        dds(device,model.normals[i],false,m.bump);
        dds(device,model.specular[i],false,m.spec);
        dds(device,model.emission[i],true,m.glow);
        UINT w,h;std::memcpy(&w,&model.dds[i][16],4);std::memcpy(&h,&model.dds[i][12],4);
        vrLog("Fletcher material %u: %ux%u normal=%d specular=%d emission=%d",unsigned(i),w,h,!!m.bump,!!m.spec,!!m.glow);
    }
    auto buffer=[&](UINT size,UINT flags,const void* ptr,ID3D11Buffer** out){
        D3D11_BUFFER_DESC b{};b.ByteWidth=size;b.BindFlags=flags;
        b.Usage=ptr?D3D11_USAGE_IMMUTABLE:D3D11_USAGE_DEFAULT;
        D3D11_SUBRESOURCE_DATA bytes{};bytes.pSysMem=ptr;
        return SUCCEEDED(device->CreateBuffer(&b,ptr?&bytes:nullptr,out));
    };
    using Vertex=HeroData::Vertex;
    if(!buffer(UINT(sizeof(Vertex)*model.vertices.size()),D3D11_BIND_VERTEX_BUFFER,model.vertices.data(),&s->vertex)||
       !buffer(UINT(sizeof(uint16_t)*model.indices.size()),D3D11_BIND_INDEX_BUFFER,model.indices.data(),&s->index)||
       !buffer(sizeof(Palette),D3D11_BIND_CONSTANT_BUFFER,nullptr,&s->palette))return false;
    ComPtr<ID3DBlob> vs,ps;
    if(!compile("vs","vs_4_0",vs)||!compile("ps","ps_4_0",ps)) return false;
    if(FAILED(device->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&s->vs))||
       FAILED(device->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&s->ps))) return false;
    D3D11_INPUT_ELEMENT_DESC attributes[]={
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(Vertex,p),D3D11_INPUT_PER_VERTEX_DATA,0},
        {"NORMAL",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(Vertex,n),D3D11_INPUT_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,offsetof(Vertex,uv),D3D11_INPUT_PER_VERTEX_DATA,0},
        {"BLENDWEIGHT",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,offsetof(Vertex,w),D3D11_INPUT_PER_VERTEX_DATA,0},
        {"BLENDINDICES",0,DXGI_FORMAT_R8G8B8A8_UINT,0,offsetof(Vertex,j),D3D11_INPUT_PER_VERTEX_DATA,0}
    };
    if(FAILED(device->CreateInputLayout(attributes,5,vs->GetBufferPointer(),vs->GetBufferSize(),&s->layout)))return false;
    D3D11_SAMPLER_DESC samp{};
    samp.AddressU=samp.AddressV=samp.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;
    samp.Filter=D3D11_FILTER_ANISOTROPIC;samp.MaxAnisotropy=16;
    samp.MaxLOD=D3D11_FLOAT32_MAX;samp.MipLODBias=-.45f;
    samp.ComparisonFunc=D3D11_COMPARISON_NEVER;
    if(FAILED(device->CreateSamplerState(&samp,&s->filter)))return false;
    vrLog("Fletcher gloves: %u bones, %u triangles, anisotropy 16x",unsigned(n),unsigned(model.indices.size()/3));
    state_=std::move(s);
    return true;
}
void Hero::draw(ID3D11DeviceContext* ctx,const VrFrame& f,int side,const GloveInfo& info,bool srgb) {
    auto& s=*state_;
    s.rigs[side].pose(f.hand[side],side,info,s.ref,s.invBind,s.skin);
    s.skin.linearTarget=srgb?1.f:0.f;
    UINT stride=sizeof(HeroData::Vertex),offset=0;
    ctx->IASetVertexBuffers(0,1,s.vertex.GetAddressOf(),&stride,&offset);
    ctx->IASetIndexBuffer(s.index.Get(),DXGI_FORMAT_R16_UINT,0);
    ctx->IASetInputLayout(s.layout.Get());
    ctx->VSSetShader(s.vs.Get(),nullptr,0);
    ctx->PSSetShader(s.ps.Get(),nullptr,0);
    ctx->VSSetConstantBuffers(1,1,s.palette.GetAddressOf());
    ctx->PSSetConstantBuffers(1,1,s.palette.GetAddressOf());
    ctx->PSSetSamplers(0,1,s.filter.GetAddressOf());
    for(const auto& g:s.groups) if(g.side==side) {
        auto& m=s.maps[g.texture];
        s.skin.hasNormal=m.bump?1.f:0.f;
        ctx->UpdateSubresource(s.palette.Get(),0,nullptr,&s.skin,0,0);
        ID3D11ShaderResourceView* maps[]={m.base.Get(),m.bump.Get(),m.spec.Get(),m.glow.Get()};
        ctx->PSSetShaderResources(0,4,maps);
        ctx->DrawIndexed(g.count,g.first,0);
    }
}
