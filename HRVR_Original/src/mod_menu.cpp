// Dimobox Mods. Composited before eye capture; no ImGui or native game patch.
#include "mod_menu.hpp"
#include <reshade_api.hpp>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <xinput.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

extern void vrLog(const char*,...);

namespace {
using Microsoft::WRL::ComPtr;
struct Area {
    float x,y,w,h;
    bool contains(float u,float v) const {return u>=x && u<x+w && v>=y && v<y+h;}
};
constexpr Area entries[]={{1090,687,300,67},{1090,765,300,67}};
constexpr Area mapCards[]={{378,285,413,285},{809,285,413,285}};
constexpr Area configureMaps{378,587,844,54};
constexpr Area buttons[]={{378,285,844,116},{378,413,844,116},
                          {378,547,413,88},{809,547,413,88},{1155,174,66,64}};
constexpr int closeId=4,tabId=5,prevPage=6,nextPage=7;
constexpr Area tabs[]={{615,178,183,63},{814,178,186,63}};
constexpr Area pages[]={{378,569,80,65},{1142,569,80,65}};
constexpr Area scriptRow(int i){return {378,277.f+72*i,844,63};}
constexpr size_t pageSize=4;
Area checkbox(Area row) {return {row.x+735,row.y+(row.h-36.f)/2,76,36};}
int scriptCount(const ModOptions& o,size_t page) {
    return int(std::min(pageSize,o.scripts.size()-page*pageSize));
}
constexpr unsigned up=1,down=2,confirm=4,back=8,shortcut=16,click=32,mapsKey=64;
struct Canvas {
    float w=1600,h=900,left=0,top=0;
    void size(float width,float height) {
        const float k=std::min(width/1600,height/900);
        w=width/k;h=height/k;
        left=(w-1600)*.5f;top=(h-900)*.5f;
    }
    int entry(float u,float v) const {
        for(int i=0;i<2;++i) if(entries[i].contains(u*w-left,v*h-top)) return i;
        return -1;
    }
};
struct Glyph {int x,y,w,h,dx,dy,advance;};
struct Font {
    std::array<Glyph,0x500> chars{};
    ComPtr<ID3D11ShaderResourceView> view;
    int w=0,h=0;
    static std::vector<uint8_t> read(const std::string& path) {
        std::vector<uint8_t> data;
        if(auto f=std::fopen(path.c_str(),"rb")) {
            std::fseek(f,0,SEEK_END);
            const long n=std::ftell(f);
            if(n>0 && n<=4194310) {
                std::rewind(f);
                data.resize(size_t(n));
                if(std::fread(data.data(),1,n,f)!=size_t(n)) data.clear();
            }
            std::fclose(f);
        }
        return data;
    }
    bool load(ID3D11Device* device,const std::string& dir) {
        const auto font=read(dir+"hr_menu.fnt"),pixels=read(dir+"hr_menu_0.a8");
        if(font.size()<4 || std::memcmp(font.data(),"BMF\3",4) ||
           pixels.size()<6 || std::memcmp(pixels.data(),"A8",2)) return false;
        auto u16=[](const uint8_t* d){return d[0]+(int(d[1])<<8);};
        auto u32=[&](const uint8_t* d){return unsigned(u16(d))+(unsigned(u16(d+2))<<16);};
        w=u16(&pixels[2]);h=u16(&pixels[4]);
        if(w<=0 || h<=0 || w>2048 || h>2048 || pixels.size()!=size_t(w*h+6)) return false;
        chars.fill({});
        for(size_t i=4;i+5<=font.size();) {
            const unsigned type=font[i],size=u32(&font[i+1]);i+=5;
            if(size>font.size()-i) return false;
            if(type==4) for(size_t j=0;j+20<=size;j+=20) {
                const auto* g=&font[i+j];
                const auto key=u32(g);
                if(key>=chars.size() || g[18]) continue;
                Glyph glyph{u16(g+4),u16(g+6),u16(g+8),u16(g+10),
                            int16_t(u16(g+12)),int16_t(u16(g+14)),int16_t(u16(g+16))};
                if(glyph.x+glyph.w<=w && glyph.y+glyph.h<=h) chars[key]=glyph;
            }
            i+=size;
        }
        if(!chars[L'М'].advance || !chars[L'M'].advance) return false;
        D3D11_TEXTURE2D_DESC d{};
        d.Width=w;d.Height=h;d.MipLevels=0;d.ArraySize=1;d.Format=DXGI_FORMAT_R8_UNORM;
        d.SampleDesc.Count=1;d.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
        d.MiscFlags=D3D11_RESOURCE_MISC_GENERATE_MIPS;
        ComPtr<ID3D11Texture2D> texture;
        if(FAILED(device->CreateTexture2D(&d,nullptr,&texture)) ||
           FAILED(device->CreateShaderResourceView(texture.Get(),nullptr,&view))) return false;
        ComPtr<ID3D11DeviceContext> ctx;
        device->GetImmediateContext(&ctx);
        ctx->UpdateSubresource(texture.Get(),0,nullptr,pixels.data()+6,w,0);
        ctx->GenerateMips(view.Get());
        return true;
    }
};
constexpr char shader[]=R"hlsl(
struct Out {float4 pos:SV_Position; float2 uv:TEXCOORD; float4 col:COLOR;};
Out vs(float2 pos:POSITION,float2 uv:TEXCOORD,float4 col:COLOR){
    Out o;o.pos=float4(pos,0,1);o.uv=uv;o.col=col;return o;
}
Texture2D<float> atlas:register(t0);
SamplerState linearClamp:register(s0);
float4 ps(Out i):SV_Target {
    float alpha=i.uv.x<0 ? 1 : atlas.Sample(linearClamp,i.uv);
    return float4(i.col.rgb,i.col.a*alpha);
}
)hlsl";
struct Vertex {float x,y,u,v;uint32_t color;};
// Input is 0xRRGGBB, output is DXGI R8G8B8A8 in display space.
constexpr uint32_t color(unsigned rgb,unsigned a=255) {
    return ((rgb&255)<<16) | (rgb&0xff00) | ((rgb>>16)&255) | ((a&255)<<24);
}
constexpr auto white=color(0xf1fbff),blue=color(0x74e5ff),soft=color(0x94b8ca),
    border=color(0x376072),orange=color(0xffaf54),dim=color(0x688190),ink=color(0x071723);
constexpr UINT capacity=6144;

struct Painter {
    const Font& font;
    const Canvas& space;
    Vertex* vertices;
    UINT n=0;
    void vertex(float x,float y,uint32_t c,float u=-1.f,float v=-1.f) {
        if(n<capacity) vertices[n++]={(x+space.left)*2/space.w-1,1-(y+space.top)*2/space.h,u,v,c};
    }
    void box(float x,float y,float w,float h,uint32_t c) {
        vertex(x,y,c);vertex(x+w,y,c);vertex(x,y+h,c);
        vertex(x+w,y,c);vertex(x+w,y+h,c);vertex(x,y+h,c);
    }
    void outline(Area a,float t,uint32_t c) {
        box(a.x,a.y,a.w,t,c);box(a.x,a.y+a.h-t,a.w,t,c);
        box(a.x,a.y+t,t,a.h-2*t,c);box(a.x+a.w-t,a.y+t,t,a.h-2*t,c);
    }
    void line(float x,float y,float x1,float y1,float t,uint32_t c) {
        const float dx=x1-x,dy=y1-y,k=t*.5f/std::sqrt(dx*dx+dy*dy);
        const float u=dy*k,v=-dx*k;
        vertex(x-u,y-v,c);vertex(x+u,y+v,c);vertex(x1-u,y1-v,c);
        vertex(x+u,y+v,c);vertex(x1+u,y1+v,c);vertex(x1-u,y1-v,c);
    }
    void text(const wchar_t* name,float x,float mid,float height,uint32_t c,
              float align=0,float maxWidth=1600) {
        float total=0;
        for(auto p=name;*p;++p) if(*p<font.chars.size()) total+=font.chars[*p].advance+1;
        const float k=std::min(height/53.f,maxWidth/std::max(1.f,total));
        x-=total*k*align;
        for(auto p=name;*p;++p) {
            if(*p>=font.chars.size()) continue;
            const auto& g=font.chars[*p];
            if(g.w && g.h) {
                float px=x+k*g.dx,py=mid+k*(g.dy-53.5f);
                for(int i:{0,1,2,1,3,2}) {
                    float dx=(i&1)?float(g.w):0,dy=(i&2)?float(g.h):0;
                    vertex(px+k*dx,py+k*dy,c,(g.x+dx)/font.w,(g.y+dy)/font.h);
                }
            }
            x+=k*(g.advance+1);
        }
    }
    void stack(float x,float y,uint32_t c) {
        for(int i=0;i<3;++i) {
            float t=y+float(i)*9;
            line(x-19,t-8,x,t,3,c);line(x,t,x+19,t-8,3,c);
        }
        line(x-19,y-8,x,y-16,3,c);line(x,y-16,x+19,y-8,3,c);
    }
    void foldedMap(float x,float y,uint32_t c) {
        for(int i=0;i<4;++i) {
            const float a=x-21+i*14,b=y+(i%2?-4:4);
            line(a,b-14,a,b+14,3,c);
            if(i==3) break;
            for(int j:{-14,14}) line(a,b+j,a+14,b+j+(i%2?8:-8),3,c);
        }
    }
    void launch(bool hover,bool en,bool vr,bool maps) {
        const auto a=entries[maps];
        box(a.x,a.y,a.w,a.h,hover?color(0x0d465e,245):color(0x061d2a,240));
        outline(a,2,hover?white:blue);
        box(a.x,a.y,6,a.h,hover?orange:blue);
        if(maps) foldedMap(a.x+43,a.y+33,hover?orange:blue);
        else stack(a.x+43,a.y+33,hover?orange:blue);
        text(maps?(en?L"MAPS":L"КАРТЫ"):(en?L"MODS":L"МОДЫ"),a.x+143,a.y+32,31,hover?white:blue,.5f);
        outline({a.x+226,a.y+14,53,39},1.6f,hover?white:soft);
        text(maps?(vr?L"RT":L"F4"):(vr?L"X":L"F3"),a.x+252,a.y+33,20,hover?white:soft,.5f);
    }
    void toggle(int i,bool picked,bool enabled,bool available,const wchar_t* heading,
                const wchar_t* description,bool en) {
        const auto& a=buttons[i];
        const auto tint=available?(enabled?blue:soft):dim;
        box(a.x,a.y,a.w,a.h,picked?color(0x153648):color(0x0d2533));
        if(picked) {outline(a,2,blue);box(a.x,a.y,6,a.h,blue);}
        text(i?L"02":L"01",a.x+51,a.y+55,28,picked?orange:tint,.5f);
        box(a.x+91,a.y+23,2,70,picked?color(0x3e7081):border);
        text(heading,a.x+119,a.y+37,28,white,0,496);
        text(description,a.x+119,a.y+80,19,available?soft:orange,0,521);
        if(available) switcher(a,enabled,en);
        else text(en?L"MISSING":L"НЕТ ФАЙЛОВ",a.x+809,a.y+56,18,orange,1);
    }
    void panel(const ModOptions& o,int choice,bool vr,bool pad,bool scripts,size_t page,bool maps) {
        const bool en=o.english;
        box(-space.left,-space.top,space.w,space.h,color(0x010b13,180));
        const Area b{345,152,910,596};
        box(b.x,b.y,b.w,b.h,color(0x061620,252));outline(b,1.5f,border);
        box(b.x,b.y,b.w,5,blue);
        if(maps) foldedMap(405,208,blue);else stack(405,208,blue);
        text(maps?(en?L"MAPS":L"КАРТЫ"):(en?L"MODS":L"МОДЫ"),451,208,38,white);
        text(vr?L"VR":en?L"PC":L"ПК",1093,208,25,blue,.5f);
        box(1134,190,2,36,border);
        if(choice==closeId) box(1155,174,66,64,color(0x214054));
        line(1177,196,1199,218,3,choice==closeId?white:orange);
        line(1177,218,1199,196,3,choice==closeId?white:orange);
        box(378,257,844,1.5f,border);
        if(!maps && !o.scripts.empty()) {
            for(int i=0;i<2;++i) {
                bool active=i==int(scripts);
                bool focus=!active && choice==tabId;
                const auto t=tabs[i];
                auto accent=focus?orange:active?blue:soft;
                if(active||focus) box(t.x,t.y,t.w,t.h,focus?color(0x1b4051):color(0x0d2937));
                if(active||focus) box(t.x,t.y+t.h-3,t.w,3,accent);
                text(i?(en?L"SCRIPTS":L"СКРИПТЫ"):(en?L"MODS":L"МОДУЛИ"),t.x+t.w*.5f,t.y+29,20,accent,.5f);
            }
        }
        if(maps) mapList(o,choice);
        else if(scripts) scriptList(o,choice,page);
        else modules(o,choice,vr);
        box(378,662,844,1.5f,border);
        const wchar_t* keys=vr?(en?L"Stick   /   A   Select     B   Back":L"Стик   /   A   Выбрать     B   Назад"):
            pad?(en?L"D-pad   /   X   Select     Y   Back":L"Крестовина   /   X   Выбрать     Y   Назад"):
            (en?L"Enter   Select     Esc   Back":L"Enter   Выбрать     Esc   Назад");
        text(keys,379,703,19,soft,0,486);
        int count=int(o.hl2&&o.assetsHL2)+int(o.sandbox&&o.assetsMaps);
        if(maps) {
            text(L"Dimobox Engine",1221,703,19,blue,1);
        } else if(scripts) {
            text(en?L"Applied on restart":L"Вступят в силу после перезапуска",1221,703,19,orange,1,345);
        } else {
            auto active=std::wstring(en?L"ENABLED    ":L"ВКЛЮЧЕНО    ")+std::to_wstring(count)+L" / 2";
            text(active.c_str(),1221,703,19,blue,1);
        }
    }
    void mapList(const ModOptions& o,int choice) {
        const bool en=o.english,enabled=o.assetsMaps && o.sandbox;
        for(int i=0;i<2;++i) {
            const Area a=mapCards[i];
            const bool focus=enabled && choice==i+2;
            const auto c=enabled?(focus?orange:blue):dim;
            box(a.x,a.y,a.w,a.h,focus?color(0x153648):color(0x0d2533));
            const float x=a.x+a.w*.5f,y=a.y+114;
            box(a.x,a.y,a.w,170,color(0x061c29));
            // Schematic thumbnails without dependencies on the map archives.
            box(a.x,y,a.w,2,border);
            for(int k=-4;k<=4;++k) line(x+24*k,y,x+51*k,y+56,1.3f,border);
            for(int k:{8,19,36}) box(a.x,y+k,a.w,1,border);
            if(i==0) {
                for(int b=0;b<3;++b) {
                    const float w=58,h=b==1?84.f:b==0?47.f:62.f;
                    const float p=x-95+66*b;
                    box(p,y-h,w,h,ink);outline({p,y-h,w,h},2,c);
                    for(int j=0;j<3;++j) for(int r=0;r<int((h-12)/14);++r)
                        box(p+9+j*14,y-h+10+r*14,10,7,c);
                }
            } else {
                line(x-121,y,x,y-37,2,c);line(x,y-37,x+121,y,2,c);
                line(x-121,y,x,y+34,2,c);line(x,y+34,x+121,y,2,c);
                for(int k=1;k<=4;++k) {
                    line(x-121+24*k,y-7*k,x+24*k,y+34-7*k,1.4f,c);
                    line(x+121-24*k,y-7*k,x-24*k,y+34-7*k,1.4f,c);
                }
            }
            text(i?L"gm_flatgrass":L"gm_construct",a.x+24,a.y+205,29,enabled?white:dim);
            text(i?(en?L"Open field":L"Открытое поле"):(en?L"Building site":L"Стройплощадка"),
                 a.x+24,a.y+249,20,enabled?soft:dim);
            if(enabled) {
                line(x+140,y+107,x+168,y+107,3,c);
                line(x+155,y+94,x+168,y+107,3,c);line(x+168,y+107,x+155,y+120,3,c);
            } else {
                outline({x+146,y+94,16,19},2,dim);box(x+142,y+103,24,17,dim);
            }
            outline(a,focus?3.f:1.f,focus?orange:border);
        }
        if(enabled) {
            text(en?L"Choose a map to launch in Dimobox Engine":L"Выбери карту для запуска в Dimobox Engine",
                 800,614,22,blue,.5f);
        } else if(o.assetsMaps) {
            if(choice==tabId) outline(configureMaps,2,blue);
            text(en?L"Open Mods to enable Sandbox":L"Открой «Моды», чтобы включить «Песочницу»",
                 800,614,22,choice==tabId?white:blue,.5f);
        } else text(en?L"Map files not found":L"Не найдены файлы карт",800,614,22,orange,.5f);
    }
    void scriptList(const ModOptions& o,int choice,size_t page) {
        int count=scriptCount(o,page);
        for(int i=0;i<count;++i) {
            auto row=scriptRow(i);
            size_t index=page*pageSize+i;
            const auto& mod=o.scripts[index];
            bool picked=choice==i;
            box(row.x,row.y,row.w,row.h,picked?color(0x153648):color(0x0d2533));
            if(picked){outline(row,2,blue);box(row.x,row.y,6,row.h,blue);}
            auto num=std::to_wstring(index+1);
            text(num.c_str(),row.x+46,row.y+30,20,picked?orange:soft,.5f,60);
            box(row.x+87,row.y+12,1,39,border);
            auto caption=mod.first.size()<=45?mod.first:mod.first.substr(0,39)+L"...";
            for(auto& c:caption) if(c>=font.chars.size() || font.chars[c].advance<=0) c=L'?';
            text(caption.c_str(),row.x+115,row.y+29,22,white,0,510);
            switcher(row,mod.second,o.english);
        }
        size_t last=(o.scripts.size()-1)/pageSize;
        if(!last) return;
        for(int i=0;i<2;++i) {
            const auto a=pages[i];
            bool enabled=i?page<last:page>0,picked=choice==prevPage+i && enabled;
            auto col=enabled?(picked?white:blue):dim;
            if(picked) box(a.x,a.y,a.w,a.h,color(0x153648));
            outline(a,1.5f,picked?blue:border);
            float x=a.x+a.w*.5f,dx=i?6.f:-6.f;
            line(x-dx,a.y+20,x+dx,a.y+32,3,col);
            line(x+dx,a.y+32,x-dx,a.y+44,3,col);
        }
        auto number=std::to_wstring(page+1)+L" / "+std::to_wstring(last+1);
        text(number.c_str(),800,601,21,blue,.5f);
    }
    void switcher(Area row,bool enabled,bool en) {
        const auto t=checkbox(row);
        const auto tint=enabled?blue:soft;
        text(enabled?(en?L"ON":L"ВКЛ"):(en?L"OFF":L"ВЫКЛ"),t.x-17,t.y+17,19,tint,1);
        outline(t,2,tint);
        box(t.x+(enabled?39:5),t.y+5,32,26,tint);
    }
    void modules(const ModOptions& o,int choice,bool vr) {
        const bool en=o.english;
        const wchar_t* arsenal=vr?(en?L"Hold Y + right stick   /   X   Reload":L"Удерживай Y + правый стик   /   X   Перезарядка"):
                                (en?L"3-0   -   =   [   ]   \\   /   R   Reload":L"3-0   -   =   [   ]   \\   /   R   Перезарядка");
        toggle(0,choice==0,o.hl2,o.assetsHL2,en?L"Half-Life 2 weapons":L"Оружие Half-Life 2",
            o.assetsHL2?arsenal:(en?L"Weapon files not found":L"Не найдены файлы оружия"),en);
        toggle(1,choice==1,o.sandbox,o.assetsMaps,en?L"Sandbox":L"Песочница",o.assetsMaps?
            (en?L"Maps open in Dimobox Engine":L"Карты открываются в Dimobox Engine"):
            (en?L"Map files not found":L"Не найдены файлы карт"),en);
        for(int i=0;i<2;++i) {
            const auto& a=buttons[2+i];
            const bool enabled=o.assetsMaps && o.sandbox,hover=enabled && choice==i+2;
            auto col=enabled?(hover?white:blue):dim;
            box(a.x,a.y,a.w,a.h,hover?color(0x194358):color(0x0b202e));
            outline(a,hover?2.f:1.f,hover?blue:border);
            text(i?L"gm_flatgrass":L"gm_construct",a.x+31,a.y+41,25,col);
            float x=a.x+a.w-45,y=a.y+44;
            if(enabled) {
                line(x-13,y,x+13,y,3,col);
                line(x+1,y-12,x+13,y,3,col);line(x+13,y,x+1,y+12,3,col);
            } else {
                outline({x-8,y-13,16,19},2,dim);box(x-12,y-4,24,17,dim);
            }
        }
    }
    void pointer(float x,float y) {
        for(int k=0;k<2;++k) {
            auto c=k?white:ink;
            float size=k?3:6;
            line(x,y,x+1,y+22,size,c);line(x,y,x+17,y+14,size,c);
            line(x+1,y+22,x+7,y+15,size,c);line(x+7,y+15,x+17,y+14,size,c);
        }
    }
};
} // namespace

struct ModMenu::State {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> commands,immediate;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11Buffer> vertices;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11BlendState> blend;
    ComPtr<ID3D11RasterizerState> raster;
    Font font;
    Canvas space;
    bool main=false,opened=false,pointed=false,pad=false,ready=false;
    float u=-1,v=-1,previousX=-1,previousY=-1;
    unsigned remote=0,held=0;
    int selected=0;
    bool scripts=false,maps=false;
    size_t page=0;
    HMODULE library=nullptr;
    using PadState=DWORD (WINAPI*)(DWORD,XINPUT_STATE*);
    PadState poll=nullptr;
    ULONGLONG nextPad=0;
    ~State() {if(library) FreeLibrary(library);}

    unsigned gamepad() {
        ULONGLONG now=GetTickCount64();
        if(now<nextPad) return 0;
        if(!library) {
            library=LoadLibraryExW(L"xinput1_4.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
            if(library) poll=reinterpret_cast<PadState>(GetProcAddress(library,"XInputGetState"));
        }
        XINPUT_STATE p{};
        if(!poll || poll(0,&p)!=ERROR_SUCCESS) {nextPad=now+1000;return 0;}
        auto bits=p.Gamepad.wButtons;
        // X and Y avoid invoking the highlighted game's A / B actions.
        return (bits&XINPUT_GAMEPAD_DPAD_UP?up:0) |
               (bits&XINPUT_GAMEPAD_DPAD_DOWN?down:0) |
               (bits&XINPUT_GAMEPAD_X?confirm:0) |
               (bits&XINPUT_GAMEPAD_Y?shortcut:0);
    }
    void close() {
        if(opened) vrLog("Mods panel closed");
        opened=false;selected=0;scripts=false;maps=false;page=0;
    }
    bool render(ID3D11Texture2D* target,const D3D11_TEXTURE2D_DESC& desc,
                const ModOptions& o,bool vr,int entry,float x,float y) {
        D3D11_RENDER_TARGET_VIEW_DESC rt{};
        rt.Format=desc.Format;
        if(rt.Format==DXGI_FORMAT_R8G8B8A8_TYPELESS) rt.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        if(rt.Format==DXGI_FORMAT_B8G8R8A8_TYPELESS) rt.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
        rt.ViewDimension=desc.SampleDesc.Count==1?D3D11_RTV_DIMENSION_TEXTURE2D:D3D11_RTV_DIMENSION_TEXTURE2DMS;
        ComPtr<ID3D11RenderTargetView> view;
        if(FAILED(device->CreateRenderTargetView(target,&rt,&view))) return false;
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if(FAILED(commands->Map(vertices.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped))) return false;
        Painter p{font,space,static_cast<Vertex*>(mapped.pData)};
        if(opened) p.panel(o,selected,vr,pad,scripts,page,maps);
        else for(int i=0;i<2;++i) p.launch(entry==i,o.english,vr,i!=0);
        if(!vr && !pad && (opened||entry>=0)) p.pointer(x,y);
        commands->Unmap(vertices.Get(),0);
        D3D11_VIEWPORT viewport{0,0,float(desc.Width),float(desc.Height),0,1};
        commands->OMSetRenderTargets(1,view.GetAddressOf(),nullptr);
        commands->OMSetBlendState(blend.Get(),nullptr,~0u);
        commands->RSSetState(raster.Get());
        commands->RSSetViewports(1,&viewport);
        UINT stride=sizeof(Vertex),offset=0;
        commands->IASetInputLayout(layout.Get());
        commands->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        commands->IASetVertexBuffers(0,1,vertices.GetAddressOf(),&stride,&offset);
        commands->VSSetShader(vs.Get(),nullptr,0);
        commands->PSSetShader(ps.Get(),nullptr,0);
        commands->PSSetSamplers(0,1,sampler.GetAddressOf());
        commands->PSSetShaderResources(0,1,font.view.GetAddressOf());
        commands->Draw(p.n,0);
        ComPtr<ID3D11CommandList> list;
        if(FAILED(commands->FinishCommandList(FALSE,&list))) return false;
        immediate->ExecuteCommandList(list.Get(),TRUE);
        return true;
    }
};

ModMenu::ModMenu()=default;
ModMenu::~ModMenu()=default;

bool ModMenu::init(ID3D11Device* device) {
    state_.reset();
    if(!device) return false;
    auto s=std::make_unique<State>();
    s->device=device;
    device->GetImmediateContext(&s->immediate);
    if(FAILED(device->CreateDeferredContext(0,&s->commands))) return false;
    if(!s->font.load(device,"assets/fonts/") &&
       !s->font.load(device,"../HRMOD_port/app/src/main/assets/fonts/")) {
        vrLog("Mods UI: hr_menu font unavailable");
        return false;
    }
    ComPtr<ID3DBlob> vs,ps;
    auto compile=[&](const char* entry,const char* profile,ID3DBlob** output){
        ComPtr<ID3DBlob> log;
        auto hr=D3DCompile(shader,sizeof shader-1,"Dimobox Mods",nullptr,nullptr,entry,profile,
                           D3DCOMPILE_OPTIMIZATION_LEVEL3,0,output,&log);
        if(FAILED(hr)&&log) vrLog("Mods shader: %s",static_cast<const char*>(log->GetBufferPointer()));
        return SUCCEEDED(hr);
    };
    if(!compile("vs","vs_4_0",&vs) || !compile("ps","ps_4_0",&ps)) return false;
    D3D11_INPUT_ELEMENT_DESC format[]={
        {"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,8,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"COLOR",0,DXGI_FORMAT_R8G8B8A8_UNORM,0,16,D3D11_INPUT_PER_VERTEX_DATA,0}};
    if(FAILED(device->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&s->vs))||
       FAILED(device->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&s->ps))||
       FAILED(device->CreateInputLayout(format,3,vs->GetBufferPointer(),vs->GetBufferSize(),&s->layout))) return false;
    D3D11_BUFFER_DESC b{};b.ByteWidth=capacity*sizeof(Vertex);b.Usage=D3D11_USAGE_DYNAMIC;
    b.BindFlags=D3D11_BIND_VERTEX_BUFFER;b.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
    D3D11_BLEND_DESC blend{};
    auto& rt=blend.RenderTarget[0];rt.BlendEnable=TRUE;
    rt.SrcBlend=D3D11_BLEND_SRC_ALPHA;rt.DestBlend=D3D11_BLEND_INV_SRC_ALPHA;
    rt.BlendOp=rt.BlendOpAlpha=D3D11_BLEND_OP_ADD;rt.SrcBlendAlpha=D3D11_BLEND_ONE;
    rt.DestBlendAlpha=D3D11_BLEND_INV_SRC_ALPHA;
    rt.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_RED|D3D11_COLOR_WRITE_ENABLE_GREEN|D3D11_COLOR_WRITE_ENABLE_BLUE;
    D3D11_SAMPLER_DESC samp{};
    samp.AddressU=samp.AddressV=samp.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
    samp.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;samp.MaxAnisotropy=1;
    samp.ComparisonFunc=D3D11_COMPARISON_NEVER;samp.MaxLOD=D3D11_FLOAT32_MAX;
    D3D11_RASTERIZER_DESC rs{};
    rs.CullMode=D3D11_CULL_NONE;rs.FillMode=D3D11_FILL_SOLID;rs.DepthClipEnable=TRUE;
    if(FAILED(device->CreateBuffer(&b,nullptr,&s->vertices)) ||
       FAILED(device->CreateBlendState(&blend,&s->blend)) ||
       FAILED(device->CreateRasterizerState(&rs,&s->raster)) ||
       FAILED(device->CreateSamplerState(&samp,&s->sampler))) return false;
    state_=std::move(s);
    vrLog("Mods UI ready");
    return true;
}

bool ModMenu::open() const { return state_ && state_->opened; }

bool ModMenu::point(float u,float v,bool held) {
    if(!state_) return false;
    auto& s=*state_;
    s.u=u;s.v=v;s.pointed=true;
    s.remote=(s.remote&~click)|(held?click:0);
    return s.main && (s.opened || s.space.entry(u,v)>=0);
}
void ModMenu::navigate(bool prev,bool next,bool select,bool cancel,bool toggle) {
    if(!state_) return;
    state_->remote=(state_->remote&click)|(prev?up:0)|(next?down:0)|
                   (select?confirm:0)|(cancel?back:0)|(toggle?shortcut:0);
}

bool ModMenu::draw(reshade::api::effect_runtime* runtime,ID3D11Texture2D* target,
                   bool mainMenu,bool vr,ModOptions& options) {
    if(!state_) return false;
    auto& s=*state_;
    unsigned input=s.remote;
    bool pointed=s.pointed;
    s.remote=0;s.pointed=false;
    if(!mainMenu || !target) {
        s.close();s.main=s.ready=false;s.held=0;
        return false;
    }
    D3D11_TEXTURE2D_DESC desc{};
    target->GetDesc(&desc);
    if(!desc.Width || !desc.Height) return false;
    s.space.size(float(desc.Width),float(desc.Height));
    if(!s.main) vrLog("Mods and maps buttons visible");
    s.main=true;
    float u=pointed?s.u:-1,v=pointed?s.v:-1;
    bool focused=true;
    unsigned pad=0;
    if(runtime) {
        auto hwnd=static_cast<HWND>(runtime->get_hwnd());
        focused=hwnd && GetForegroundWindow()==hwnd && !IsIconic(hwnd);
        if(focused) {
            auto key=[&](unsigned code) {return runtime->is_key_down(code) ||
                runtime->is_key_pressed(code) || (GetAsyncKeyState(code)&0x8000);};
            if(key(VK_F3)) input|=shortcut;
            if(key(VK_F4)) input|=mapsKey;
            if(key(VK_ESCAPE)) input|=back;
            if(key(VK_UP)||key(VK_LEFT)) input|=up;
            if(key(VK_DOWN)||key(VK_RIGHT)) input|=down;
            if(key(VK_RETURN)||key(VK_SPACE)) input|=confirm;
            if(!pointed) {
                POINT mouse{};RECT rc{};
                if(GetCursorPos(&mouse) && ScreenToClient(hwnd,&mouse) &&
                   GetClientRect(hwnd,&rc) && rc.right>0 && rc.bottom>0) {
                    u=float(mouse.x)/rc.right;v=float(mouse.y)/rc.bottom;
                }
                if(runtime->is_mouse_button_down(0)||runtime->is_mouse_button_pressed(0)||
                   (GetAsyncKeyState(VK_LBUTTON)&0x8000)) input|=click;
            }
            if(!vr) {pad=s.gamepad();input|=pad;}
        }
    }
    const float x=u*s.space.w-s.space.left,y=v*s.space.h-s.space.top;
    const bool moved=std::abs(s.previousX-x)>.75f || std::abs(s.previousY-y)>.75f;
    if(moved) {s.previousX=x;s.previousY=y;s.pad=false;}
    int entry=focused?s.space.entry(u,v):-1;
    unsigned pressed=s.ready && focused ? input&~s.held : 0;
    s.ready=focused;s.held=input;
    if(pressed&pad) s.pad=true;
    const bool wasOpen=s.opened;
    const bool canLaunch=options.sandbox && options.assetsMaps;
    const int requested=(pressed&mapsKey)?1:(pressed&shortcut)?0:
                        (!s.opened && (pressed&(click|confirm)))?entry:-1;
    if(s.opened && ((pressed&back) || (pressed&pad&shortcut) || requested==int(s.maps))) s.close();
    else if(requested>=0) {
        s.opened=true;s.scripts=false;s.page=0;s.maps=requested==1;
        s.selected=!s.maps?0:canLaunch?2:options.assetsMaps?tabId:closeId;
        vrLog("%s panel opened in %s",s.maps?"Maps":"Mods",vr?"VR":"PC");
    } else if(s.opened) {
        const bool tabsVisible=!s.maps && !options.scripts.empty();
        if(!tabsVisible) s.scripts=false;
        const size_t last=tabsVisible?(options.scripts.size()-1)/pageSize:0;
        s.page=std::min(s.page,last);
        const int count=s.scripts?scriptCount(options,s.page):(canLaunch?4:2);
        // Keep focus on usable actions, even when maps disappear or pages change.
        int order[8]{},total=0,hover=-1;
        auto add=[&](int id,Area a) {
            order[total++]=id;
            if(a.contains(x,y)) hover=id;
        };
        if(s.maps) {
            if(canLaunch) for(int i=0;i<2;++i) add(i+2,mapCards[i]);
            else if(options.assetsMaps) add(tabId,configureMaps);
        } else for(int i=0;i<count;++i) add(i,s.scripts?scriptRow(i):buttons[i]);
        if(s.scripts && s.page>0) add(prevPage,pages[0]);
        if(s.scripts && s.page<last) add(nextPage,pages[1]);
        if(tabsVisible) add(tabId,tabs[s.scripts?0:1]);
        add(closeId,buttons[closeId]);
        if(hover>=0 && moved) s.selected=hover;
        int idx=int(std::find(order,order+total,s.selected)-order);
        if(idx==total) idx=0;
        if(pressed&(up|down)) idx=(idx+((pressed&up)?total-1:1))%total;
        s.selected=order[idx];
        const int action=(pressed&click)?hover:((pressed&confirm)?s.selected:-1);
        if(action==tabId) {
            if(s.maps) {s.maps=false;s.selected=1;}
            else {s.scripts=!s.scripts;s.selected=0;}
        } else if(action==prevPage || action==nextPage) {
            if(action==prevPage) --s.page;else ++s.page;
            s.selected=0;
        } else if(action==closeId) s.close();
        else if(action>=0 && action<count) {
            s.selected=action;
            if(s.scripts) {
                auto i=s.page*pageSize+action;
                auto& enabled=options.scripts[i].second;
                enabled=!enabled;
                vrLog("Mods: script %u enabled=%d",unsigned(i),enabled);
            } else {
                if(action==0) {
                    if(options.assetsHL2 || options.hl2) options.hl2=!options.hl2;
                } else if(action==1) {
                    if(options.assetsMaps || options.sandbox) options.sandbox=!options.sandbox;
                } else if(canLaunch) {
                    options.map=action-1;
                    s.close();
                }
                vrLog("Mods selection row=%d HL2=%d sandbox=%d map=%d",action,options.hl2,options.sandbox,options.map);
            }
        }
    }
    if(runtime && focused && (wasOpen || s.opened || entry>=0)) runtime->block_input_next_frame();
    if(!s.render(target,desc,options,vr,entry,x,y)) {
        vrLog("Mods render failed");
        state_.reset();
        return false;
    }
    return s.opened;
}

