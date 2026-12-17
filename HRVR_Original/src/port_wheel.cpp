// D3D11 translation of Dimobox's vrplay.inc vrQuad(4), vrDot and vrText.
// Coordinates and order match the port. Font layout follows its font.cpp.
#include "port_wheel.hpp"
#include "gloves.hpp"
#include "tracking.hpp"
#include "achievement_names.hpp"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>
#include <vector>

extern void vrLog(const char* fmt,...);
namespace {
using Microsoft::WRL::ComPtr;
using Bytes=std::vector<uint8_t>;
// Menu::text keys weapon_name_kin_0..4 and weapon_name_el_0..4 from
// data/localisation_unicode/{ru,en}/redux.uni of the installed game.
constexpr const wchar_t* labels[2][2][5]={
    {{L"Автомат",L"Дробовик",L"Гранаты",L"РПГ",L"Мины"},
     {L"Плазм. вин.",L"Разрядник",L"Миномёт",L"Рельсотрон",L"Пуск. уст."}},
    {{L"Rifle",L"Shotgun",L"Grenade",L"RPG",L"Mines"},
     {L"Plasma",L"Blaster",L"Mortar",L"Railgun",L"Smartgun"}}
};

// Keep indices in sync with xr.hl2Profiles. The top sector restores Redux.
struct ArsenalItem {
    const wchar_t* tag[2];
    const wchar_t* title[2];
    int capacity;
};
constexpr ArsenalItem arsenalItems[]={
    {{L"REDUX",L"REDUX"}, {L"Оружие Hard Reset",L"Hard Reset weapons"},0},
    {{L"9 мм",L"9 mm"}, {L"Пистолет",L"Pistol"},18},
    {{L".357",L".357"}, {L"Револьвер .357",L".357 Magnum"},6},
    {{L"ПП",L"SMG"}, {L"Пистолет-пулемёт",L"Submachine gun"},45},
    {{L"AR2",L"AR2"}, {L"Импульсная винтовка",L"Pulse rifle"},30},
    {{L"SPAS",L"SPAS"}, {L"Дробовик",L"Shotgun"},6},
    {{L"Арбалет",L"Crossbow"}, {L"Арбалет",L"Crossbow"},1},
    {{L"РПГ",L"RPG"}, {L"Гранатомёт",L"Rocket launcher"},1},
    {{L"Граната",L"Frag"}, {L"Граната",L"Frag grenade"},1},
    {{L"Лом",L"Bar"}, {L"Монтировка",L"Crowbar"},0},
    {{L"Грави",L"Gravity"}, {L"Гравипушка",L"Gravity gun"},0},
    {{L"Феромон",L"Bait"}, {L"Феромонная капсула",L"Bugbait"},0},
    {{L"Шок",L"Stun"}, {L"Электродубинка",L"Stun baton"},0},
    {{L"SLAM",L"SLAM"}, {L"Мина SLAM",L"SLAM mine"},1},
};
constexpr int slotCount=sizeof arsenalItems/sizeof *arsenalItems;

// Small stroke pictograms keep the slot silhouettes legible at headset scale.
// Each pen stroke is one quad in the same draw as the labels.
template<class Pen> void icon(int slot,Pen p) {
    switch(slot) {
    case 0:
        for(int x:{-6,0,6}) p(x-2,-4,x+2,4,3);
        break;
    case 1:
        p(-7,2,7,2,3);p(-4,1,-6,-5,3);p(-4,-1,1,-1,1);p(0,0,0,-1,1);break;
    case 2:
        p(-6,2,9,2,2);p(-5,2,-1,2,5);p(-5,1,-8,-5,3);p(8,3,8,4,1);break;
    case 3:
        p(-9,2,7,2,3);p(-9,2,-9,-2,1);p(-3,1,-4,-4,2);
        p(1,1,3,-4,3);p(6,1,6,-2,2);p(6,2,10,2,1);break;
    case 4:
        p(-10,1,4,1,4);p(-5,1,-6,-4,2);p(-2,4,4,4,1);
        p(3,2,10,2,1);p(3,0,9,0,1);p(1,0,5,-3,2);break;
    case 5:
        p(-10,-2,-4,2,3);p(-5,2,10,2,2);p(-4,1,-5,-3,2);
        p(1,0,7,0,2);p(-1,4,6,4,1);break;
    case 6:
        p(-10,-2,-5,1,2);p(-6,1,10,1,1);p(-4,3,2,3,2);
        p(-4,1,-5,-3,2);p(8,1,3,5,1);p(8,1,3,-4,1);break;
    case 7:
        p(-9,1,8,1,3);p(-8,-2,-8,4,2);p(-2,4,3,4,2);
        p(-1,1,-2,-4,2);p(4,1,4,-3,2);p(7,1,10,1,4);break;
    case 8:
        p(-3,-1,3,-1,6);p(-2,3,2,3,2);p(1,4,6,0,1);p(-2,-4,2,-4,1);break;
    case 9:
        p(-8,-4,5,4,2);p(4,4,8,4,2);p(7,4,9,1,2);break;
    case 10:
        p(-9,0,3,0,5);p(-6,1,-7,-4,2);p(-6,4,0,4,1);p(2,0,7,0,2);
        for(int s:{-1,1}) {p(2,0,6,4*s,1);p(6,4*s,10,4*s,1);}
        break;
    case 11:
        p(-4,0,4,0,5);p(-2,3,2,3,2);p(-2,-3,2,-3,2);
        for(int s:{-1,1}) {p(s*3,0,s*7,4,1);p(s*3,0,s*7,-4,1);}
        break;
    case 12:
        p(-8,-4,-2,-1,2);p(-3,-1,8,4,3);p(-5,1,-2,-4,1);p(9,3,10,5,1);break;
    case 13:
        p(-7,-1,7,-1,6);p(-5,3,-2,3,2);p(4,4,4,2,1);p(6,5,6,2,1);break;
    }
}

Bytes readAsset(const std::string& path) {
    Bytes out;
    if(FILE* file=std::fopen(path.c_str(),"rb")) {
        std::fseek(file,0,SEEK_END);
        auto n=std::ftell(file);
        std::rewind(file);
        if(n>0 && n<=4*1024*1024+6) {
            out.resize(size_t(n));
            if(std::fread(out.data(),1,out.size(),file)!=out.size()) out.clear();
        }
        std::fclose(file);
    }
    return out;
}
uint16_t u16(const uint8_t* d) {return uint16_t(d[0]|(d[1]<<8));}
uint32_t u32(const uint8_t* d) {return u16(d)|(uint32_t(u16(d+2))<<16);}

struct Glyph { int x,y,w,h,dx,dy,advance; };
struct Atlas {
    std::array<Glyph,0x500> glyphs{};
    int width=0,height=0,lineHeight=0;
    float scale=1.6f,track=1.05f;
    Bytes alpha;

    bool load(const std::string& dir) {
        Bytes font=readAsset(dir+"hr_menu.fnt");
        if(font.size()<4 || std::memcmp(font.data(),"BMF\3",4)) return false;
        Bytes pixels=readAsset(dir+"hr_menu_0.a8");
        if(pixels.size()<6 || std::memcmp(pixels.data(),"A8",2)) return false;
        width=u16(&pixels[2]); height=u16(&pixels[4]);
        if(width<1 || height<1 || width>2048 || height>2048 ||
           pixels.size()!=6+size_t(width)*height) return false;
        glyphs.fill({}); lineHeight=0;
        for(size_t i=4;i+5<=font.size();) {
            const int type=font[i];
            const unsigned size=u32(font.data()+i+1);
            i+=5;
            if(size>font.size()-i) return false;
            const auto* data=font.data()+i;
            if(type==2) {
                if(size<10 || u16(data+4)!=width || u16(data+6)!=height || u16(data+8)!=1) return false;
                lineHeight=u16(data);
            }
            if(type==4) {
                for(unsigned j=0;j+20<=size;j+=20) {
                    const auto* g=data+j;
                    uint32_t cp=u32(g);
                    if(cp>=glyphs.size() || g[18]) continue;
                    Glyph ch{u16(g+4),u16(g+6),u16(g+8),u16(g+10),
                              int16_t(u16(g+12)),int16_t(u16(g+14)),int16_t(u16(g+16))};
                    if(ch.x+ch.w<=width && ch.y+ch.h<=height) glyphs[cp]=ch;
                }
            }
            i+=size;
        }
        if(!lineHeight || !glyphs[L'A'].advance || !glyphs[L'А'].advance) return false;
        alpha.assign(pixels.begin()+6,pixels.end());
        return true;
    }

    bool fallback() {
        // A missing custom atlas must not make the selector unusable.
        HDC dc=CreateCompatibleDC(nullptr);
        if(!dc) return false;
        BITMAPINFO b{};
        b.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        b.bmiHeader.biWidth=width=1024;
        height=1024;
        b.bmiHeader.biHeight=-height;
        b.bmiHeader.biPlanes=1;
        b.bmiHeader.biBitCount=32;
        void* data=nullptr;
        HBITMAP image=CreateDIBSection(dc,&b,DIB_RGB_COLORS,&data,nullptr,0);
        HFONT font=CreateFontW(-40,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        if(!font||!image||!data) {
            if(image) DeleteObject(image);
            if(font) DeleteObject(font);
            DeleteDC(dc);
            return false;
        }
        auto oldImage=SelectObject(dc,image),oldFont=SelectObject(dc,font);
        std::memset(data,0,size_t(width)*height*4);
        SetTextColor(dc,RGB(255,255,255));
        SetBkMode(dc,TRANSPARENT);
        glyphs.fill({});
        scale=1.1f;track=1;lineHeight=54;
        int cell=0;
        for(wchar_t ch=32;ch<=0x451;++ch) {
            if(ch>126 && ch!=0x401 && (ch<0x410 || ch>0x44f) && ch!=0x451) continue;
            auto p=&ch;
            Glyph& g=glyphs[ch];
            SIZE ext{};
            if(!GetTextExtentPoint32W(dc,p,1,&ext)) continue;
            g={cell%16*64+2,cell/16*64+2,int(std::min(57L,ext.cx+2)),54,0,0,int(ext.cx)};
            TextOutW(dc,g.x,g.y,p,1);
            ++cell;
        }
        GdiFlush();
        alpha.resize(size_t(width)*height);
        for(size_t i=0;i<alpha.size();++i) alpha[i]=static_cast<const uint8_t*>(data)[4*i];
        SelectObject(dc,oldFont);SelectObject(dc,oldImage);
        DeleteObject(font);DeleteObject(image);DeleteDC(dc);
        return cell>0;
    }
};
struct Vertex { float x,y,u,v,r,g,b,alpha; };
struct Color {float r,g,b,a;};
constexpr UINT capacity=6*768; // Sector arcs, pictograms and text share one buffer.
constexpr char shader[]=R"hlsl(
struct Projected { float4 clip:SV_Position; float2 uv:TEXCOORD; float4 tint:COLOR; };
Projected vs(float2 pos:POSITION, float2 uv:TEXCOORD, float4 tint:COLOR) {
    Projected v;
    v.clip=float4(pos,0,1);v.uv=uv;v.tint=tint;
    return v;
}
Texture2D<float> atlas:register(t0);
SamplerState linearClamp:register(s0);
float4 ps(Projected v):SV_Target {
    if(v.uv.x<0) return v.tint;
    if(v.tint.a<0) {
        float2 q=2*v.uv-1;
        float falloff=1-dot(q,q);
        clip(falloff);
        return float4(v.tint.rgb,-v.tint.a*falloff);
    }
    return float4(v.tint.rgb,v.tint.a*atlas.Sample(linearClamp,v.uv));
}
)hlsl";
bool compile(const char* entry,const char* profile,ComPtr<ID3DBlob>& code) {
    ComPtr<ID3DBlob> error;
    HRESULT result=D3DCompile(shader,sizeof shader-1,"Dimobox mode wheel",nullptr,nullptr,
        entry,profile,D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&error);
    if(FAILED(result)&&error) vrLog("Wheel shader: %s",static_cast<const char*>(error->GetBufferPointer()));
    return SUCCEEDED(result);
}
} // namespace

struct PortWheel::State {
    Atlas atlas;
    AchievementNames names;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11Buffer> vertices;
    ComPtr<ID3D11ShaderResourceView> texture;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11BlendState> blend;
    ComPtr<ID3D11DepthStencilState> noDepth;
};
PortWheel::PortWheel()=default;
PortWheel::~PortWheel()=default;

bool PortWheel::init(ID3D11Device* device,const char* archives) {
    state_.reset();
    if(!device) return false;
    auto s=std::make_unique<State>();
    s->names.load(archives);
    vrLog("Achievement names: RU=%u EN=%u",unsigned(s->names.size(false)),unsigned(s->names.size(true)));
    auto& a=s->atlas;
    if(!a.load("assets/fonts/") && !a.load("../HRMOD_port/app/src/main/assets/fonts/")) {
        vrLog("Port wheel: using system font");
        if(!a.fallback()) return false;
    } else vrLog("Port wheel: Dimobox hr_menu atlas, %dx%d",a.width,a.height);
    D3D11_TEXTURE2D_DESC t{};
    t.Width=UINT(a.width);t.Height=UINT(a.height);
    t.ArraySize=t.SampleDesc.Count=1;t.Format=DXGI_FORMAT_R8_UNORM;
    t.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
    t.MiscFlags=D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ComPtr<ID3D11Texture2D> texture;
    if(FAILED(device->CreateTexture2D(&t,nullptr,&texture)) ||
       FAILED(device->CreateShaderResourceView(texture.Get(),nullptr,&s->texture))) return false;
    ComPtr<ID3D11DeviceContext> ctx;
    device->GetImmediateContext(&ctx);
    ctx->UpdateSubresource(texture.Get(),0,nullptr,a.alpha.data(),UINT(a.width),0);
    ctx->GenerateMips(s->texture.Get());
    Bytes().swap(a.alpha);
    D3D11_SAMPLER_DESC samp{};
    samp.AddressU=samp.AddressV=samp.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
    samp.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;samp.MaxAnisotropy=1;
    samp.ComparisonFunc=D3D11_COMPARISON_NEVER;samp.MaxLOD=D3D11_FLOAT32_MAX;
    if(FAILED(device->CreateSamplerState(&samp,&s->sampler))) return false;
    ComPtr<ID3DBlob> vs,ps;
    if(!compile("vs","vs_4_0",vs)||!compile("ps","ps_4_0",ps)) return false;
    D3D11_INPUT_ELEMENT_DESC format[]={
        {"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,8,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"COLOR",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,16,D3D11_INPUT_PER_VERTEX_DATA,0}};
    if(FAILED(device->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&s->vs))||
       FAILED(device->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&s->ps))||
       FAILED(device->CreateInputLayout(format,3,vs->GetBufferPointer(),vs->GetBufferSize(),&s->layout))) return false;
    D3D11_BUFFER_DESC b{};b.ByteWidth=capacity*sizeof(Vertex);b.Usage=D3D11_USAGE_DYNAMIC;
    b.BindFlags=D3D11_BIND_VERTEX_BUFFER;b.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
    if(FAILED(device->CreateBuffer(&b,nullptr,&s->vertices))) return false;
    D3D11_BLEND_DESC blend{};
    auto& rt=blend.RenderTarget[0];rt.BlendEnable=TRUE;
    rt.SrcBlend=D3D11_BLEND_SRC_ALPHA;rt.DestBlend=D3D11_BLEND_INV_SRC_ALPHA;
    rt.BlendOp=rt.BlendOpAlpha=D3D11_BLEND_OP_ADD;rt.SrcBlendAlpha=D3D11_BLEND_ONE;
    rt.DestBlendAlpha=D3D11_BLEND_INV_SRC_ALPHA;rt.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_RED|D3D11_COLOR_WRITE_ENABLE_GREEN|D3D11_COLOR_WRITE_ENABLE_BLUE;
    D3D11_DEPTH_STENCIL_DESC depth{};
    depth.DepthEnable=FALSE;depth.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ZERO;
    depth.DepthFunc=D3D11_COMPARISON_ALWAYS;
    if(FAILED(device->CreateBlendState(&blend,&s->blend))||
       FAILED(device->CreateDepthStencilState(&depth,&s->noDepth))) return false;
    state_=std::move(s);
    return true;
}


void PortWheel::draw(ID3D11DeviceContext* ctx,const VrFrame& f,int eye,const GloveInfo& info) {
    if(!ctx || !state_ || info.mainHand<0 || info.mainHand>1 ||
       eye<0 || eye>1 || !f.head.ok || !f.eye[eye].ok) return;
    auto& s=*state_;
    const auto& hand=f.hand[info.mainHand];
    const bool arsenal=info.wheel && info.arsenal && !info.terminal;
    const bool custom=info.hl2Weapon>0 && info.hl2Weapon<slotCount && !info.terminal;
    const bool notice=!arsenal && info.achievementIndex && info.achievementAge>=0 && info.achievementAge<3.f;
    const bool wheel=info.wheel && !info.terminal && !arsenal && !custom &&
                     info.slot>=1 && info.slot<=2 && hand.grip.ok;
    if(!wheel && !info.terminal && !notice && !custom && !arsenal) return;
    int modes[5],count=0;
    for(int k=0;k<5;++k) if(info.modeMask&(1<<k)) modes[count++]=k+1;
    // vrplay.inc: centre 10 cm along the aim ray, 2 cm ahead of the head
    // direction, raised 8 cm along world up. Each eye faces its own billboard.
    const auto& aim=hand.aim.ok?hand.aim:hand.grip;
    auto pointing=tracking::rotate(aim,{0,0,-1});
    auto forward=tracking::rotate(f.head,{0,0,-1});
    VrPose center=aim;
    center.p[0]+=.10f*pointing.x+.02f*forward.x;
    center.p[1]+=.10f*pointing.y+.02f*forward.y+.08f;
    center.p[2]+=.10f*pointing.z+.02f*forward.z;
    auto& a=f.fov[eye];
    float l=std::tan(a[0]),r=std::tan(a[1]),u=std::tan(a[2]),d=std::tan(a[3]);
    if(!(r>l&&u>d)) return;
    float sx=0,sy=0,x0=0,y0=0;
    auto place=[&](VrPose origin) {
        auto c=tracking::relativePosition(f.eye[eye],origin);
        if(!(c.z<-.03f)) return false;
        sx=2/(-c.z*(r-l));sy=2/(-c.z*(u-d));
        x0=c.x*sx-(r+l)/(r-l);y0=c.y*sy-(u+d)/(u-d);
        return std::isfinite(x0) && std::isfinite(y0);
    };

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if(FAILED(ctx->Map(s.vertices.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped))) return;
    auto* out=static_cast<Vertex*>(mapped.pData);
    UINT n=0;
    auto quad=[&](float x,float y,float x1,float y1,Color col,float u0,float v0,float u1,float v1) {
        if(n+6>capacity) return;
        for(int k:{0,1,2,1,3,2}) {
            out[n++]={x0+sx*(k&1?x1:x),y0+sy*(k&2?y1:y),k&1?u1:u0,k&2?v1:v0,col.r,col.g,col.b,col.a};
        }
    };
    auto dot=[&](float x,float y,float radius,Color col) {
        col.a=-col.a; // Negative marks the port's uMode 4 radial alpha pass.
        quad(x-radius,y+radius,x+radius,y-radius,col,0,0,1,1);
    };
    auto label=[&](const wchar_t* name,float x,float y,Color color,float size=.016f,float maxWidth=10.f) {
        const auto& font=s.atlas;
        auto glyph=[&](wchar_t ch)->const Glyph& {
            if(ch==0x2013||ch==0x2014) ch=L'-';
            if(ch==0x2019) ch=L'\'';
            if(ch>=font.glyphs.size() || !font.glyphs[ch].advance) ch=L'?';
            return font.glyphs[ch];
        };
        float width=0;
        for(auto p=name;*p;++p) width+=glyph(*p).advance*font.track;
        const float k=std::min(size*font.scale/font.lineHeight,maxWidth/std::max(width,1.f));
        y+=(k*font.lineHeight-size)*.5f;
        x-=width*k*.5f;
        for(auto p=name;*p;++p) {
            const auto& g=glyph(*p);
            float left=x+g.dx*k,top=y-g.dy*k;
            if(g.w && g.h) quad(left,top,left+g.w*k,top-g.h*k,color,
                float(g.x)/font.width,float(g.y)/font.height,
                float(g.x+g.w)/font.width,float(g.y+g.h)/font.height);
            x+=g.advance*k*font.track;
        }
    };
    if(wheel && count && place(center)) {
        dot(0,0,.11f,{.02f,.06f,.08f,.85f});
        const bool nrg=info.slot==2;
        for(int i=0;i<count;++i) {
            int id=modes[i];
            float theta=6.28318530718f*i/count;
            float x=.07f*std::sin(theta),y=.07f*std::cos(theta);
            bool sel=info.modeSelected==id,cur=info.modeCurrent==id;
            dot(x,y,sel?.028f:.02f,{nrg?.3f:1.f,nrg?.9f:.45f,nrg?1.f:.15f,sel?.95f:cur?.6f:.35f});
            label(labels[info.english][nrg][id-1],x,y-.008f,{1,1,1,sel?1.f:.65f});
        }
    }
    // Both eyes converge on the same virtual surface, 1.6 m in front.
    VrPose panel=f.head;
    panel.p[0]+=forward.x*1.6f;panel.p[1]+=forward.y*1.6f;panel.p[2]+=forward.z*1.6f;
    if((notice || info.terminal || arsenal || custom) && place(panel)) {
        const bool en=info.english;
        auto rect=[&](float x,float y,float w,float h,Color col) {
            quad(x,y,x+w,y-h,col,-1,0,-1,0);
        };
        const Color ice{.16f,.87f,1,1},white{.93f,.98f,1,1},gold{1,.59f,.14f,1};
        const Color dark{.006f,.029f,.05f,.95f};
        if(arsenal) {
            struct Point {float x,y;};
            auto fill=[&](Point a,Point b,Point c,Point d,Color col) {
                if(n+6>capacity) return;
                for(auto p:{a,b,c,b,d,c})
                    out[n++]={x0+sx*p.x,y0+sy*p.y,-1,0,col.r,col.g,col.b,col.a};
            };
            const int count=info.catalog?info.catalog->count():slotCount;
            const float tau=6.28318530718f,step=tau/count;
            auto radial=[](float angle,float radius)->Point {
                return {radius*std::sin(angle),radius*std::cos(angle)};
            };
            auto arc=[&](float mid,float span,float inner,float outer,Color color,int steps=6) {
                float start=mid-.5f*span;
                Point a=radial(start,outer),b=radial(start,inner);
                for(int k=1;k<=steps;++k) {
                    float angle=start+span*k/steps;
                    Point c=radial(angle,outer),d=radial(angle,inner);
                    fill(a,c,b,d,color);
                    a=c;b=d;
                }
            };
            const int focus=std::clamp(info.highlighted,0,count-1);
            dot(0,0,.65f,{.02f,.21f,.31f,.42f});
            arc(0,tau,0,.305f,dark,84);
            for(int i=0;i<count;++i) {
                const auto* extra=info.catalog?info.catalog->get(i):nullptr;
                const bool sel=i==focus,held=i==(info.selectedId?info.selectedId:info.hl2Weapon);
                const float angle=step*i;
                const Color dim{.12f,.48f,.61f,.9f},ink{.04f,.07f,.08f,1};
                arc(angle,step-.012f,.326f,.566f,sel?gold:held?Color{.02f,.20f,.28f,.97f}:dark);
                arc(angle,step-.012f,.566f,sel?.582f:.573f,sel?gold:held?ice:dim);
                arc(angle,step-.012f,sel?.292f:.306f,.314f,sel?gold:held?ice:dim);
                const Point pos=radial(angle,.451f);
                icon(extra?extra->model:i,[&](float x,float y,float tx,float ty,float width) {
                    constexpr float k=.0067f;
                    float dx=tx-x,dy=ty-y,t=.5f*width/std::sqrt(dx*dx+dy*dy);
                    auto point=[&](float h,float v,float s)->Point {
                        return {pos.x+(h-s*dy*t)*k,pos.y+.027f+(v+s*dx*t)*k};
                    };
                    fill(point(x,y,1),point(tx,ty,1),point(x,y,-1),point(tx,ty,-1),sel?ink:ice);
                });
                label(extra?extra->tag.c_str():arsenalItems[i].tag[en],pos.x,pos.y-.015f,sel?ink:white,.045f,2.25f/count);
            }
            label(en?L"ARSENAL":L"АРСЕНАЛ",0,.190f,ice,.041f);
            rect(-.063f,.128f,.126f,.004f,ice);
            const auto* selected=info.catalog?info.catalog->get(focus):nullptr;
            label(selected?selected->title.c_str():arsenalItems[focus].title[en],0,.083f,white,.069f,.524f);
            label(en?L"Select with right stick":L"Выбери правым стиком",0,-.045f,ice,.037f,.449f);
            const bool thumb=!f.hand[0].b2 && f.hand[1].click;
            label(thumb?(en?L"Release R3 to equip":L"Отпусти R3, чтобы взять"):
                        (en?L"Release Y to equip":L"Отпусти Y, чтобы взять"),0,-.119f,gold,.041f,.437f);
        }
        if(notice) {
            float fade=std::clamp(std::min(info.achievementAge/.12f,(3.f-info.achievementAge)/.35f),0.f,1.f);
            Color gold={1,.45f,.045f,fade};
            rect(-.355f,.546f,.71f,.148f,{.004f,.016f,.026f,.94f*fade});
            rect(-.355f,.546f,.008f,.148f,gold);
            rect(-.347f,.402f,.702f*(1-info.achievementAge/3),.004f,gold);
            label(en?L"ACHIEVEMENT UNLOCKED":L"ДОСТИЖЕНИЕ ПОЛУЧЕНО",0,.530f,gold,.030f,.62f);
            label(s.names.get(en,info.achievementIndex),0,.480f,{1,1,1,fade},.046f,.64f);
            for(int i=0;i<info.achievementStars;++i)
                rect((i-(info.achievementStars-1)*.5f)*.037f-.014f,.419f,.028f,.006f,gold);
        }
        if(info.terminal) {
            bool confirm=info.terminal==2,away=info.terminal==3;
            const wchar_t* instructions=confirm?(en?L"A   Confirm       B   Cancel":L"A   Подтвердить       B   Отмена"):
                away?(en?L"Look at the terminal screen":L"Посмотри на экран терминала"):
                (en?L"Aim with your head     RT / A   Select":L"Наведи взгляд     Курок / A   Выбрать");
            auto points=std::wstring(en?L"POINTS   ":L"ОЧКИ   ")+std::to_wstring(info.skillPoints);
            rect(-.508f,-.412f,1.016f,.089f,{.004f,.015f,.026f,.94f});
            rect(-.508f,-.412f,.008f,.089f,{.05f,.85f,1,1});
            label(instructions,-.099f,-.435f,{1,1,1,1},.037f,.756f);
            rect(.297f,-.43f,.003f,.052f,{.18f,.46f,.55f,.9f});
            label(points.c_str(),.40f,-.435f,{.10f,.88f,1,1},.037f,.175f);
        }
        if(custom && !arsenal) {
            auto item=arsenalItems[info.hl2Weapon];
            if(const auto* extra=info.catalog?info.catalog->get(info.selectedId):nullptr){
                item.title[en]=extra->title.c_str(); item.capacity=extra->capacity;
            }
            // Same panel in logical pixels on PC and metres per eye in VR.
            // Keep the anchor shared in head space for binocular convergence.
            if(info.flat) {
                x0=.951f;y0=-.906f;
                sy=2.f/900.f;sx=sy*(u-d)/(r-l);
            } else {
                x0+=.67f*sx;y0-=.535f*sy;
                sx*=.00185f;sy*=.00185f;
            }
            const bool reload=info.reloadProgress>=0 && item.capacity;
            const bool empty=info.ammo==0 && item.capacity;
            const Color accent=reload||empty?gold:ice;
            const float height=item.capacity?94:42;
            rect(-242,height,242,height,dark);
            rect(-242,height,4,height,accent);
            label(item.title[en],-119,height-9,white,23,214);
            if(item.capacity) {
                wchar_t mag[16]{},reserve[16]{};
                std::swprintf(mag,16,L"%d",std::max(0,info.ammo));
                std::swprintf(reserve,16,L"%d",std::max(0,info.reserve));
                label(mag,-187,62,empty?gold:white,48,70);
                label(L"/",-146,52,ice,32);
                label(reserve,-90,52,ice,32,87);
                rect(-43,50,28,28,accent);
                rect(-41,48,24,24,dark);
                label(info.flat?L"R":L"X",-29,48,reload?gold:white,23);
                rect(-224,10,208,5,{.12f,.29f,.33f,1});
                float progress=reload?info.reloadProgress:float(info.ammo)/item.capacity;
                rect(-224,10,208*std::clamp(progress,0.f,1.f),5,accent);
                if(reload) {
                    rect(-242,height+31,242,31,gold);
                    label(en?L"RELOADING":L"ПЕРЕЗАРЯДКА",-121,height+26,dark,21,220);
                }
            }
        }
    }
    ctx->Unmap(s.vertices.Get(),0);
    if(!n) return;
    ctx->OMSetDepthStencilState(s.noDepth.Get(),0);
    ctx->OMSetBlendState(s.blend.Get(),nullptr,~0u);
    UINT stride=sizeof(Vertex),offset=0;
    ctx->IASetInputLayout(s.layout.Get());
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->IASetVertexBuffers(0,1,s.vertices.GetAddressOf(),&stride,&offset);
    ctx->VSSetShader(s.vs.Get(),nullptr,0);
    ctx->PSSetShader(s.ps.Get(),nullptr,0);
    ctx->PSSetSamplers(0,1,s.sampler.GetAddressOf());
    ctx->PSSetShaderResources(0,1,s.texture.GetAddressOf());
    ctx->Draw(n,0);
}

