// Original Redux VR: articulated gauntlets in OpenXR LOCAL space, in metres.
// Controller basis and joint limits follow Dimobox vrplay.inc and game_vr.cpp.
#include "gloves.hpp"
#include "tracking.hpp"
#include "hero.hpp"
#include "katana.hpp"
#include "firearms.hpp"
#include "hl2_models.hpp"
#include "port_wheel.hpp"
#include "wrist_hud.hpp"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

extern void vrLog(const char* fmt,...);
namespace {
using Microsoft::WRL::ComPtr;
using V=tracking::Vec;
V operator+(V a,V b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
V operator-(V a,V b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
V operator*(V a,float k) { return {a.x*k,a.y*k,a.z*k}; }
float dot(V a,V b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
V unit(V a) { return a*(1.f/std::sqrt(std::max(dot(a,a),1.e-12f))); }
V pos(const VrPose& p) { return {p.p[0],p.p[1],p.p[2]}; }
float pressure(float v) { return std::isfinite(v) ? std::clamp(v,0.f,1.f) : 0.f; }
bool good(const VrPose& p) {
    if(!p.ok || !std::isfinite(dot(pos(p),pos(p)))) return false;
    float len=0;
    for(float q:p.q) len+=q*q;
    return len>.98f && len<1.02f;
}
struct Color {float r,g,b,glow=0;};
constexpr Color rubber{.016f,.023f,.034f}, joint{.034f,.048f,.063f}, dark{.066f,.094f,.126f},
    steel{.21f,.26f,.31f}, shell{.46f,.53f,.56f}, ink{.003f,.009f,.016f,1.f},
    cyan{.016f,.74f,.99f,1.f}, amber{1.f,.31f,.032f,1.f}, mint{.07f,1.f,.48f,1.f},
    violet{.68f,.18f,1.f,1.f}, red{1.f,.093f,.043f,1.f};
struct Vertex {V p,n;};
struct Solid {V center,x,y,z; Color color;};
struct Uniforms {
    V position; float mx;
    V right; float my;
    V up; float bx;
    V forward; float by;
};
static_assert(sizeof(Uniforms)==64 && sizeof(Solid)==64 && sizeof(Vertex)==24,"HLSL buffer layout");
// Includes fallback hands, a fully populated wrist display and two holster cues.
constexpr size_t maxParts=512;
using Parts=std::vector<Solid>;

// A faceted bevel catches light on the edges of each piece. All fingers,
// knuckles, inlays and display segments share this one immutable mesh.
std::vector<Vertex> bevel() {
    const V base[]={{-1.f,-.67f},{-.67f,-1.f},{.67f,-1.f},{1.f,-.67f},
                    {1.f,.67f},{.67f,1.f},{-.67f,1.f},{-1.f,.67f}};
    std::vector<Vertex> vertices;
    vertices.reserve(8*24);
    auto tri=[&](V a,V b,V c,V n) {
        vertices.push_back({a,n});vertices.push_back({b,n});vertices.push_back({c,n});
    };
    for(int k=0;k<8;++k) {
        V a=base[k], b=base[(k+1)%8];
        V n=unit({b.y-a.y,a.x-b.x,0});
        for(int s:{-1,1}) {
            V cap{0,0,float(s)};
            V a0=a*.86f+cap,b0=b*.86f+cap,a1=a+cap*.70f,b1=b+cap*.70f;
            V edge=unit(n+cap);
            tri(cap,a0,b0,cap);
            tri(a0,a1,b1,edge);tri(a0,b1,b0,edge);
        }
        V half{0,0,.70f};
        tri(a-half,b-half,b+half,n);tri(a-half,b+half,a+half,n);
    }
    return vertices;
}
void piece(Parts& p,V center,V x,V y,V z,Color color) {
    p.push_back({center,x,y,z,color});
}

void wrist(Parts& p,const VrPose& head,V center,V back,const GloveInfo& info) {
    if(!good(head)) return;
    V delta=pos(head)-center;
    if(dot(delta,delta)<.02f || dot(unit(delta),back)<.43f) return;
    // Keep digits upright for both eyes even as the arm turns around its axis.
    V up=tracking::rotate(head,{0,1,0});
    V right=unit(tracking::cross(up,back));
    up=unit(tracking::cross(back,right));
    // Plane coordinates are millimetres. Each row has an icon, gauge and digits.
    auto panel=[&](float x,float y,float z,float w,float h,float depth,Color c) {
        piece(p,center+(right*x+up*y+back*z)*.001f,right*(w*.0005f),
              up*(h*.0005f),back*(depth*.0005f),c);
    };
    panel(0,0,0,124,67,7,dark);
    panel(0,0,3.8f,119,63,2,ink);
    panel(0,29,5,71,1,.6f,cyan);
    panel(0,-29,5,37,1,.6f,steel);
    auto flat=[&](float x,float y,float w,float h,Color c) {panel(x,y,5.7f,w,h,.55f,c);};
    auto digit=[&](int d,float x,float y,Color c) {
        constexpr unsigned masks[11]={0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f,0x40};
        constexpr int offsets[][2]={{0,5},{3,2},{3,-2},{0,-5},{-3,-2},{-3,2},{0,0}};
        for(int i=0;i<7;++i) if(masks[d]&(1u<<i)) {
            const int dx=offsets[i][0],dy=offsets[i][1];
            flat(x+dx,y+dy,dx?1.55f:5.5f,dx?4.7f:1.55f,c);
        }
    };
    int values[]={info.health,info.armor,info.ammo};
    for(int row=0;row<3;++row) {
        float y=(1-row)*17.f;
        Color col=row==0?red:(row==1?cyan:amber);
        int value=values[row];
        if(row==0) {
            flat(-48,y,11,3.7f,col);flat(-48,y,3.7f,11,col);
        } else if(row==1) {
            flat(-48,y+2,11,7,col);flat(-48,y-2,8,3,col);flat(-48,y-4,4,2,col);
        } else {
            for(int i=0;i<3;++i) flat(-52.f+i*4,y,2.4f,10,col);
        }
        if(row<2) {
            for(int j=0;j<10;++j) {
                flat(-34.f+j*5.4f,y,4.4f,7,value>j*10?col:dark);
            }
        } else {
            // Ammunition is an absolute counter. Never imply a fixed capacity.
            panel(-14,y,5,46,.9f,.6f,steel);
        }
        int count=row==2?4:3;
        int n=std::min(value,row==2?9999:100);
        for(int j=0;j<count;++j) {
            digit(n<0?10:n%10,47.f-j*9.f,y,col);
            if(n>=0 && !(n/=10)) break;
        }
    }
}

void hand(Parts& p,const VrFrame& f,int h,const GloveInfo& info) {
    const auto& a=f.hand[h];
    if(!good(a.grip)) return;
    V root=pos(a.grip);
    const V F=tracking::rotate(a.grip,{0,-1,0}); // wrist to fingers
    const V S=tracking::rotate(a.grip,{0,0,1});  // index to little finger
    const V N=tracking::rotate(a.grip,{h?-1.f:1.f,0,0}); // palm normal
    const bool held=(info.heldMask&(1<<h))!=0;
    const bool main=info.slot>0 && info.mainHand==h;
    const bool support=info.slot>0 && info.twoHand && info.mainHand!=h;
    const bool clenched=(main&&info.slot==3)||support;
    Color accent=h?amber:cyan;
    if(info.nearSlot[h]) accent=info.nearSlot[h]==1?amber:(info.nearSlot[h]==2?cyan:violet);
    if(held || support) accent=mint;
    // Local dimensions in mm, matching the port's 85 mm wrist-to-knuckle span.
    auto point=[&](float along,float side,float palm) {
        return root+(F*along+S*side+N*palm)*.001f;
    };
    auto plate=[&](float along,float side,float palm,float length,float width,float depth,Color c) {
        piece(p,point(along,side,palm),S*(width*.0005f),F*(length*.0005f),N*(depth*.0005f),c);
    };
    // Floating wrist cuff, hinge, articulated dorsal armour and rubber palm.
    plate(-108,6,-16,52,74,54,rubber);
    plate(-110,6,-16,37,80,61,dark);
    plate(-126,6,-16,5,83,62,steel);
    plate(-96,6,-16,4,82,62,accent);
    plate(-82,5,-17,23,70,42,joint);
    plate(-44,2,-19,84,86,32,rubber);
    plate(-46,2,-35,66,79,16,dark);
    plate(-44,1,-42,55,67,8,steel);
    plate(-44,1,-46,48,53,4,joint);
    plate(-40,1,-48,32,38,2,dark);
    for(int j=0;j<3;++j) plate(-48+7.f*j,1,-49.4f,2.3f,22.f-j*4.f,1,accent);
    plate(-53,2,-5,39,69,11,joint);
    for(int j=0;j<3;++j) plate(-66+11.f*j,2,1,4,51,2,rubber);
    for(int side:{-1,1}) {
        plate(-43,2.f+side*37,-28,36,13,16,steel);
        plate(-43,2.f+side*39,-36,25,5,2,accent);
    }
    if(held || info.nearSlot[h]) plate(-106,6,-16,9,83,63,accent);
    const float trigger=pressure(a.trigger),grip=pressure(a.squeeze);
    float idx=std::max(trigger,a.idxTouch?.25f:0.f), group=grip;
    float thumb=a.thumbTouch?.75f:.08f;
    if(held) {idx=group=.60f;thumb=.55f;}
    else if(clenched) {idx=group=.90f;thumb=.80f;}
    else if(main) {idx=.30f+.45f*trigger;group=.92f;thumb=.75f;}
    else if(idx>.7f && group>.7f) thumb=std::max(thumb,.88f);
    constexpr float lengths[4][3]={{39,24,18},{44,26,19},{41,24,18},{33,20,16}};
    constexpr float flex[]={1.45f,1.65f,1.05f};
    constexpr float reach[]={0,4,0,-8},spread[]={-.14f,-.04f,.05f,.17f};
    for(int finger=0;finger<4;++finger) {
        const float side=(finger-1.5f)*20.5f;
        const float bend=finger?group:idx;
        const float t=spread[finger]*(1.f-bend);
        const V axis=unit(F+S*t),lateral=unit(S-F*t);
        const float size=finger==3?.88f:1.f;
        V pivot=point(reach[finger],side,-19);
        plate(reach[finger]-7,side,-30,22,18*size,16,shell);
        plate(reach[finger]-8,side,-38,3,11*size,1.7f,accent);
        float angle=0;
        for(int j=0;j<3;++j) {
            angle+=flex[j]*bend;
            float sn=std::sin(angle),cs=std::cos(angle);
            V dir=axis*cs+N*sn, dorsal=axis*sn-N*cs;
            float length=lengths[finger][j]*.001f, radius=(.0094f-.0006f*j)*size;
            V middle=pivot+dir*(length*.5f);
            piece(p,pivot,lateral*radius,axis*radius,N*radius,joint);
            piece(p,middle,lateral*radius,dir*(length*.50f),dorsal*radius,rubber);
            piece(p,middle+dorsal*(radius*.55f),lateral*(radius*.96f),
                  dir*(length*.39f),dorsal*(radius*.67f),j==0?steel:shell);
            if(j==2 || (j==0 && !finger))
                piece(p,middle+dorsal*(radius*1.23f),lateral*(radius*.56f),
                      dir*.00145f,dorsal*.0006f,accent);
            pivot=pivot+dir*length;
        }
    }
    // Thumb crosses the palm rather than sharing the four-finger hinge axis.
    V pivot=point(-67,-29,-10);
    for(int j=0;j<3;++j) {
        float across=(-.95f+.24f*j)*(1-thumb)+(-.07f+.56f*j)*thumb;
        float inward=(.25f+.04f*j)*(1-thumb)+(1.2f-.40f*j)*thumb;
        V dir=unit(F+S*across+N*inward);
        V acrossAxis=unit(tracking::cross(dir,N));
        V dorsal=unit(tracking::cross(dir,acrossAxis));
        float length=j==0?.036f:(j==1?.032f:.026f);
        V middle=pivot+dir*(length*.5f);
        piece(p,pivot,S*.012f,F*.012f,N*.012f,joint);
        piece(p,middle,acrossAxis*.011f,dir*(length*.50f),dorsal*.011f,rubber);
        piece(p,middle+dorsal*.007f,acrossAxis*.010f,dir*(length*.40f),dorsal*.006f,j==2?shell:steel);
        pivot=pivot+dir*length;
    }
}


void holster(Parts& p,const VrPose& head,int slot,float hipDrop) {
    if(slot<1 || slot>3 || !good(head)) return;
    float yaw=tracking::angles(head).yaw/tracking::deg;
    const V right{std::cos(yaw),0,std::sin(yaw)},up{0,1,0},back{-right.z,0,right.x};
    const bool shoulder=slot==3;
    V anchor=pos(head)+right*(shoulder?.14f:slot==1?.24f:-.24f)
        +up*(shoulder?-.08f:-hipDrop)+back*(shoulder?.15f:-.02f);
    Color c=slot==1?amber:(slot==2?cyan:violet);
    // Short open U with illuminated lips. Bars count out the slot number.
    V across=right*.001f, along=(shoulder?up:back)*.001f, normal=(shoulder?back*-1.f:up)*.001f;
    piece(p,anchor+along*45,across*55,along*9,normal*8,dark);
    for(int s:{-1,1}) {
        piece(p,anchor+across*(s*49.f),across*6,along*48,normal*8,steel);
        piece(p,anchor+across*(s*49.f)+normal*8,across*3,along*45,normal*1.5f,c);
    }
    for(int j=0;j<slot;++j)
        piece(p,anchor+along*45+normal*8+across*(11.f*(j-(slot-1)*.5f)),
              across*3,along*6,normal*1.5f,c);
}

constexpr char shader[]=R"hlsl(
cbuffer Camera : register(b0) {
    float3 eye; float mx;
    float3 right; float my;
    float3 up; float bx;
    float3 forward; float by;
}
struct Input {
    float3 p: POSITION;
    float3 n: NORMAL;
    float3 anchor: TEXCOORD0;
    float3 x: TEXCOORD1;
    float3 y: TEXCOORD2;
    float3 z: TEXCOORD3;
    float4 color: COLOR;
};
struct Output {
    float4 clip: SV_Position;
    float3 rgb: COLOR;
};
Output vs(Input v) {
    float3 p=v.anchor + v.x*v.p.x + v.y*v.p.y + v.z*v.p.z;
    float3 q=p-eye;
    float d=dot(q,forward);
    Output o;
    // Near=3 cm and infinite far, asymmetric frustum from the eye's XR_FOV.
    o.clip=float4(mx*dot(q,right)+d*bx,my*dot(q,up)+d*by,d-.03,d);
    float3 n=normalize(v.n.x*normalize(v.x)+v.n.y*normalize(v.y)+v.n.z*normalize(v.z));
    float3 view=normalize(-q);
    float3 sun=normalize(float3(-.25,.84,.48));
    float rim=1-saturate(dot(n,view));
    float shade=.29+.58*saturate(dot(n,sun))+.22*saturate(dot(n,view));
    float spec=pow(saturate(dot(n,normalize(sun+view))),20);
    float3 lit=v.color.rgb*shade + (rim*rim*rim*.092+spec*.18)*float3(.65,.85,1);
    o.rgb=lerp(lit,v.color.rgb,v.color.a);
    return o;
}
float4 ps(Output v) : SV_Target { return float4(v.rgb,1); }
)hlsl";
bool check(HRESULT hr,const char* stage) {
    if(SUCCEEDED(hr)) return true;
    vrLog("Gloves: %s failed (0x%08x)",stage,unsigned(hr));
    return false;
}
bool compile(const char* name,const char* profile,ComPtr<ID3DBlob>& code) {
    ComPtr<ID3DBlob> errors;
    HRESULT hr=D3DCompile(shader,sizeof shader-1,"Dimobox gloves",nullptr,nullptr,
        name,profile,D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);
    if(FAILED(hr)&&errors) vrLog("Gloves HLSL: %s",static_cast<const char*>(errors->GetBufferPointer()));
    return check(hr,name);
}
} // namespace

struct Gloves::State {
    Hero hero;
    Katana katana;
    Firearms guns;
    Hl2Models hl2;
    bool hl2Ready=false;
    WristHud hud;
    bool hudReady=false;
    bool bladeReady=false,gunReady=false;
    PortWheel wheel;
    bool heroReady=false;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> immediate,commands;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11Buffer> mesh,instances,camera;
    ComPtr<ID3D11RasterizerState> raster;
    UINT vertexCount=0;
    Parts parts;
    struct Depth {
        UINT width=0,height=0;
        ComPtr<ID3D11DepthStencilView> view;
    } depth[2];
    ID3D11DepthStencilView* depthFor(int eye,UINT width,UINT height) {
        // Most devices share one extent. A second allocation is needed only
        // for asymmetric eye sizes. The previous eye's depth is disposable.
        auto& other=depth[1-eye];
        if(other.view && other.width==width && other.height==height) return other.view.Get();
        auto& d=depth[eye];
        if(d.view && d.width==width && d.height==height) return d.view.Get();
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width=width; desc.Height=height;
        desc.ArraySize=desc.SampleDesc.Count=desc.MipLevels=1;
        desc.Format=DXGI_FORMAT_D16_UNORM;
        desc.BindFlags=D3D11_BIND_DEPTH_STENCIL;
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11DepthStencilView> view;
        if(!check(device->CreateTexture2D(&desc,nullptr,&texture),"depth texture")||
           !check(device->CreateDepthStencilView(texture.Get(),nullptr,&view),"depth view")) return nullptr;
        d.view=std::move(view); d.width=width; d.height=height;
        return d.view.Get();
    }
};

Gloves::Gloves()=default;
Gloves::~Gloves()=default;
void Gloves::shutdown(){state_.reset();}

bool Gloves::hasHero() const { return state_ && state_->heroReady; }
bool Gloves::hasKatana() const { return state_ && state_->bladeReady; }
bool Gloves::hasHl2() const { return state_ && state_->hl2Ready; }
bool Gloves::hasFirearms() const { return state_ && state_->gunReady; }
bool Gloves::init(ID3D11Device* device,const char* archives,bool flatOnly) {
    shutdown();
    if(!device) return false;
    auto s=std::make_unique<State>();
    s->device=device;
    s->parts.reserve(maxParts);
    device->GetImmediateContext(&s->immediate);
    if(!check(device->CreateDeferredContext(0,&s->commands),"deferred context")) return false;
    ComPtr<ID3DBlob> vs,ps;
    if(!compile("vs","vs_4_0",vs)||!compile("ps","ps_4_0",ps)) return false;
    if(!check(device->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&s->vs),"VS") ||
       !check(device->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&s->ps),"PS")) return false;
    constexpr auto P=D3D11_INPUT_PER_VERTEX_DATA, I=D3D11_INPUT_PER_INSTANCE_DATA;
    constexpr auto vec=DXGI_FORMAT_R32G32B32_FLOAT;
    D3D11_INPUT_ELEMENT_DESC elements[]={
        {"POSITION",0,vec,0,0,P,0},{"NORMAL",0,vec,0,12,P,0},
        {"TEXCOORD",0,vec,1,0,I,1},{"TEXCOORD",1,vec,1,12,I,1},
        {"TEXCOORD",2,vec,1,24,I,1},{"TEXCOORD",3,vec,1,36,I,1},
        {"COLOR",0,DXGI_FORMAT_R32G32B32A32_FLOAT,1,48,I,1}
    };
    if(!check(device->CreateInputLayout(elements,7,vs->GetBufferPointer(),vs->GetBufferSize(),&s->layout),"input layout")) return false;
    auto geom=bevel();
    s->vertexCount=UINT(geom.size());
    D3D11_SUBRESOURCE_DATA bytes{};
    bytes.pSysMem=geom.data();
    D3D11_BUFFER_DESC b{};
    b.Usage=D3D11_USAGE_IMMUTABLE; b.BindFlags=D3D11_BIND_VERTEX_BUFFER;
    b.ByteWidth=s->vertexCount*sizeof(Vertex);
    if(!check(device->CreateBuffer(&b,&bytes,&s->mesh),"bevel")) return false;
    b.Usage=D3D11_USAGE_DYNAMIC; b.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
    b.ByteWidth=maxParts*sizeof(Solid);
    if(!check(device->CreateBuffer(&b,nullptr,&s->instances),"instances")) return false;
    b={}; b.BindFlags=D3D11_BIND_CONSTANT_BUFFER; b.ByteWidth=sizeof(Uniforms);
    if(!check(device->CreateBuffer(&b,nullptr,&s->camera),"camera")) return false;
    D3D11_RASTERIZER_DESC rs{};
    rs.FillMode=D3D11_FILL_SOLID; rs.CullMode=D3D11_CULL_NONE;
    rs.DepthClipEnable=TRUE;
    if(!check(device->CreateRasterizerState(&rs,&s->raster),"rasterizer")) return false;
    if(!s->wheel.init(device,archives)) return false;
    s->heroReady=!flatOnly && s->hero.init(device,archives);
    s->bladeReady=s->heroReady && s->katana.init(device,archives);
    s->gunReady=s->heroReady && s->guns.init(device,archives);
    s->hl2Ready=s->hl2.init(device,archives);
    for(int id=1; id<=13 && s->hl2Ready; ++id) s->hl2Ready=s->hl2.has(id);
    s->hudReady=s->heroReady && s->hud.init(device,archives);
    vrLog("VR meshes: hero=%d katana=%d guns=%d wrist=%d",s->heroReady,s->bladeReady,s->gunReady,s->hudReady);
    if(!flatOnly && !s->heroReady) vrLog("Fletcher unavailable, fallback hands enabled");
    state_=std::move(s);
    return true;
}

bool Gloves::draw(ID3D11Texture2D* dest,DXGI_FORMAT fmt,const VrFrame& f,int eye,const GloveInfo& info) {
    if(!state_||!dest||eye<0||eye>1||!good(f.eye[eye])) return false;
    auto& s=*state_;
    s.parts.clear();
    bool visible[2]{};
    const bool gun=info.slot==1||info.slot==2;
    const int display=gun && info.mainHand==0?1:0;
    for(int h=0;h<2;++h) {
        if(!good(f.hand[h].grip)) continue;
        // A stock weapon may already include the gun hand. When the local
        // model is active both hands are drawn against its actual depth.
        visible[h]=info.terminal||!gun||h!=info.mainHand||info.hl2Weapon||(info.drawGun && s.gunReady);
        if(visible[h] && !s.heroReady) hand(s.parts,f,h,info);
        if(!s.hudReady && visible[h] && h==display && info.health>=0) {
            const auto& g=f.hand[h].grip;
            V back=tracking::rotate(g,{h?1.f:-1.f,0,0});
            V offset=s.heroReady?V{0,.098f,-.010f}:V{0,.101f,.006f};
            wrist(s.parts,f.head,pos(g)+tracking::rotate(g,offset)+back*.057f,back,info);
        }
        if(h==0||info.nearSlot[1]!=info.nearSlot[0]||!good(f.hand[0].grip))
            holster(s.parts,f.head,info.nearSlot[h],info.hipDrop);
    }
    if(s.parts.empty() && !visible[0] && !visible[1] && !info.wheel && !info.terminal &&
       !info.achievementIndex && !info.hl2Weapon && !info.arsenal) return true;
    if(s.parts.size()>maxParts) return false;
    const auto& pose=f.eye[eye];
    const auto& a=f.fov[eye];
    const float l=std::tan(a[0]),r=std::tan(a[1]),u=std::tan(a[2]),d=std::tan(a[3]);
    if(!(r>l&&u>d)||!std::isfinite(r-l)||!std::isfinite(u-d)) return false;
    const Uniforms camera{pos(pose),2.f/(r-l),tracking::rotate(pose,{1,0,0}),2.f/(u-d),
        tracking::rotate(pose,{0,1,0}),-(r+l)/(r-l),tracking::rotate(pose,{0,0,-1}),-(u+d)/(u-d)};
    D3D11_TEXTURE2D_DESC desc{};
    dest->GetDesc(&desc);
    if(desc.ArraySize!=1||desc.SampleDesc.Count!=1||!(desc.BindFlags&D3D11_BIND_RENDER_TARGET)) return false;
    auto depth=s.depthFor(eye,desc.Width,desc.Height);
    if(!depth) return false;
    D3D11_RENDER_TARGET_VIEW_DESC v{};
    v.Format=fmt;v.ViewDimension=D3D11_RTV_DIMENSION_TEXTURE2D;
    ComPtr<ID3D11RenderTargetView> target;
    if(!check(s.device->CreateRenderTargetView(dest,&v,&target),"eye target")) return false;
    auto* ctx=s.commands.Get();
    if(!s.parts.empty()) {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if(!check(ctx->Map(s.instances.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped),"map instances")) return false;
        std::memcpy(mapped.pData,s.parts.data(),s.parts.size()*sizeof(Solid));
        ctx->Unmap(s.instances.Get(),0);
    }
    ctx->UpdateSubresource(s.camera.Get(),0,nullptr,&camera,0,0);
    ctx->OMSetRenderTargets(1,target.GetAddressOf(),depth);
    ctx->ClearDepthStencilView(depth,D3D11_CLEAR_DEPTH,1.f,0);
    D3D11_VIEWPORT viewport{0,0,float(desc.Width),float(desc.Height),0,1};
    ctx->RSSetViewports(1,&viewport); ctx->RSSetState(s.raster.Get());
    UINT strides[]={sizeof(Vertex),sizeof(Solid)},offsets[]={0,0};
    ID3D11Buffer* buffers[]={s.mesh.Get(),s.instances.Get()};
    ctx->IASetVertexBuffers(0,2,buffers,strides,offsets);
    ctx->IASetInputLayout(s.layout.Get());
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(s.vs.Get(),nullptr,0);
    ctx->VSSetConstantBuffers(0,1,s.camera.GetAddressOf());
    ctx->PSSetShader(s.ps.Get(),nullptr,0);
    if(!s.parts.empty()) ctx->DrawInstanced(s.vertexCount,UINT(s.parts.size()),0,0);
    const bool srgb=fmt==DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || fmt==DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    if(s.heroReady) for(int h=0;h<2;++h) if(visible[h]) s.hero.draw(ctx,f,h,info,srgb);
    if(info.hl2Weapon && s.hl2Ready) s.hl2.draw(ctx,f,info,srgb);
    if(!info.hl2Weapon && s.bladeReady && info.drawBlade && info.slot==3) s.katana.draw(ctx,f,info,srgb);
    if(!info.hl2Weapon && s.gunReady && info.drawGun && gun) s.guns.draw(ctx,f,info,srgb);
    if(!info.flat && s.hudReady && info.health>=0) s.hud.draw(ctx,f,eye,info,srgb);
    s.wheel.draw(ctx,f,eye,info);
    ComPtr<ID3D11CommandList> list;
    if(!check(ctx->FinishCommandList(FALSE,&list),"finish draw")) return false;
    s.immediate->ExecuteCommandList(list.Get(),TRUE);
    return true;
}

