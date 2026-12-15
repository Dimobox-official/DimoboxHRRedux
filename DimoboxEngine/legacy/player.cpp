// Dimobox Legacy: original DIMO8 maps, Win32 x86, Direct3D 8 fixed-function.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define WINVER 0x0501
#define _WIN32_WINNT 0x0501
#include <windows.h>
#include <d3d8.h>

extern "C" void* memset(void* dst,int c,size_t n) {
    auto p=(volatile unsigned char*)dst;
    while(n--) *p++=(unsigned char)c;
    return dst;
}
extern "C" void* memcpy(void* dst,const void* src,size_t n) {
    auto p=(volatile unsigned char*)dst;
    auto q=(const unsigned char*)src;
    while(n--) *p++=*q++;
    return dst;
}
static void trig(float yaw,float& s,float& c) {
    __asm__("fsincos" : "=t"(c),"=u"(s) : "0"(yaw));
}
static float clamp(float x,float low,float high) { return x<low?low:x>high?high:x; }
enum Type { Box, Model, Spawn, Goal, Exit, Light };
struct Obj {
    Type type;
    float x,y,z,w,h,d,yaw,s,c;
    bool solid,taken;
    DWORD rgb;
};
constexpr int Max=1500;
static Obj items[Max];
static int count,spawn,remaining,goals;
static float px,pz,yaw,pitch;
static bool won,demo,drag;
static HWND window;
static char bytes[512*1024+1];
static const char sample[]=
    "DIMO8\nspawn 0 0 7 1 1 1 0 0 0 0 0\n"
    "box -7 2 0 1 4 20 0 1 65 93 145\nbox 7 2 0 1 4 20 0 1 65 93 145\n"
    "box 0 2 -10 15 4 1 0 1 60 76 112\nbox 0 2 10 15 4 1 0 1 60 76 112\n"
    "box -2 1.4 2 4 2.8 1.5 25 1 73 107 163\nbox 2 1.9 -3 4 3.8 1.6 -25 1 87 81 140\n"
    "light -4 3 4 1 1 1 0 0 48 216 255\nlight 4 3 0 1 1 1 0 0 226 112 32\n"
    "goal -4 1 -3 1 1 1 0 0 255 198 66\ngoal 4 1 1 1 1 1 0 0 255 198 66\n"
    "exit 0 1 -8 2 2 1 0 0 57 241 180\n";

static void spaces(const char*& p) { while(*p==' '||*p=='\t'||*p=='\r') ++p; }
static bool word(const char*& p,const char* s) {
    spaces(p);
    const char* t=p;
    while(*s) if(*t++!=*s++) return false;
    if(*t && *t!=' ' && *t!='\t' && *t!='\r' && *t!='\n') return false;
    p=t; return true;
}
static bool number(const char*& p,float& result) {
    spaces(p);
    bool neg=*p=='-';
    if(neg || *p=='+') ++p;
    double v=0,decimal=1;
    bool digit=false;
    while(*p>='0'&&*p<='9') { digit=true; v=v*10+(*p++-'0'); if(v>10000) return false; }
    if(*p=='.') {
        ++p;
        while(*p>='0'&&*p<='9') { digit=true; decimal*=.1; v+=(*p++-'0')*decimal; }
    }
    result=float(neg?-v:v);
    return digit && (!*p || *p==' ' || *p=='\t'||*p=='\r'||*p=='\n');
}
static bool parse(const char* p) {
    if(!word(p,"DIMO8")) return false;
    spaces(p); if(*p!='\n') return false;
    count=goals=0; spawn=-1;
    bool exitFound=false;
    while(*p) {
        spaces(p); if(*p=='\n') { ++p; continue; }
        if(!*p) break;
        if(count==Max) return false;
        Obj& o=items[count];
        if(word(p,"box")) o.type=Box;
        else if(word(p,"model")) o.type=Model;
        else if(word(p,"spawn")) { o.type=Spawn; if(spawn<0) spawn=count; }
        else if(word(p,"goal")) { o.type=Goal; ++goals; }
        else if(word(p,"light")) o.type=Light;
        else if(word(p,"exit")) { o.type=Exit; exitFound=true; }
        else return false;
        float solid,r,g,b;
        if(!number(p,o.x)||!number(p,o.y)||!number(p,o.z)||!number(p,o.w)||!number(p,o.h)||
           !number(p,o.d)||!number(p,o.yaw)||!number(p,solid)||!number(p,r)||!number(p,g)||!number(p,b)) return false;
        spaces(p); if(*p && *p!='\n') return false;
        if(o.w<=0||o.d<=0||o.h<=0||o.w>80||o.d>80||o.h>80||o.x<-40||o.x>40||
           o.z<-40||o.z>40||o.y<-40||o.y>80||(solid!=0&&solid!=1)||
           r<0||r>255||g<0||g>255||b<0||b>255) return false;
        o.rgb=(DWORD(r)<<16)|(DWORD(g)<<8)|DWORD(b);
        o.solid=(o.type==Box||o.type==Model)&&solid!=0&&o.y+o.h*.5f>0&&o.y-o.h*.5f<1.75f;
        o.yaw*=.01745329252f; trig(o.yaw,o.s,o.c); o.taken=false;
        ++count;
    }
    return spawn>=0&&exitFound;
}
static bool load() {
    wchar_t file[MAX_PATH+16];
    DWORD n=GetModuleFileNameW(nullptr,file,MAX_PATH);
    if(!n||n>=MAX_PATH) return false;
    while(n && file[n-1]!=L'\\') --n;
    lstrcpyW(file+n,L"map.dimo8");
    HANDLE f=CreateFileW(file,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(f==INVALID_HANDLE_VALUE) {
        if(GetLastError()!=ERROR_FILE_NOT_FOUND) return false;
        demo=true; return parse(sample);
    }
    DWORD size=GetFileSize(f,nullptr), actual=0;
    bool ok=size>0&&size<sizeof(bytes)&&ReadFile(f,bytes,size,&actual,nullptr)&&size==actual;
    CloseHandle(f);
    if(!ok) return false;
    for(DWORD i=0;i<size;++i) if(!bytes[i]) return false;
    bytes[size]=0; return parse(bytes);
}
static bool blocked(float x,float z) {
    if(x<-39.65f||x>39.65f||z<-39.65f||z>39.65f) return true;
    for(int i=0;i<count;++i) {
        const Obj& o=items[i]; if(!o.solid) continue;
        float u=(x-o.x)*o.c-(z-o.z)*o.s,v=(x-o.x)*o.s+(z-o.z)*o.c;
        u-=clamp(u,-o.w*.5f,o.w*.5f); v-=clamp(v,-o.d*.5f,o.d*.5f);
        if(u*u+v*v<.35f*.35f) return true;
    }
    return false;
}
static void title() {
    if(!window) return;
    wchar_t text[196];
    wsprintfW(text,L"Dimobox Legacy  /  %s  /  %d of %d  /  %s  /  R - reset",
        demo?L"Demo":L"Map",goals-remaining,goals,won?L"COMPLETE":remaining?L"Collect cores":L"Reach the exit");
    SetWindowTextW(window,text);
}
static void reset() {
    won=false; remaining=goals;
    for(int i=0;i<count;++i) items[i].taken=false;
    px=items[spawn].x; pz=items[spawn].z; yaw=items[spawn].yaw; pitch=0;
    title();
}
static int key(int k) { return (GetAsyncKeyState(k)&0x8000)!=0; }
static void advance(float dx,float dz) {
    // At most 8 cm per substep, including a stalled frame. Slide along the axes.
    while(dx!=0||dz!=0) {
        float x=clamp(dx,-.08f,.08f),z=clamp(dz,-.08f,.08f);
        if(!blocked(px+x,pz)) px+=x;
        if(!blocked(px,pz+z)) pz+=z;
        dx-=x; dz-=z;
    }
    int before=remaining; bool atExit=false;
    for(int i=0;i<count;++i) {
        Obj& o=items[i]; float x=px-o.x,z=pz-o.z;
        if(x*x+z*z>1) continue;
        if(o.type==Goal&&!o.taken) { --remaining; o.taken=true; }
        if(o.type==Exit) atExit=true;
    }
    won=atExit&&!remaining;
    if(before!=remaining||won) title();
}
static void tick(float dt) {
    if(won) return;
    yaw+=(key(VK_LEFT)-key(VK_RIGHT))*dt*2;
    int f=(key('W')||key(VK_UP))-(key('S')||key(VK_DOWN)),r=key('D')-key('A');
    float s,c; trig(yaw,s,c);
    float v=dt*(key(VK_SHIFT)?8.f:4.7f)*(f&&r?.707107f:1.f);
    advance((r*c-f*s)*v,(-r*s-f*c)*v);
}

struct Vertex { float x,y,z; DWORD color; };
static Vertex verts[36*Max+6*1600+40];
static unsigned used,fixedCount;
static DWORD tint(DWORD color,int k) {
    return 0xff000000|(((color>>16&255)*k>>8)<<16)|(((color>>8&255)*k>>8)<<8)|((color&255)*k>>8);
}
static void quad(Vertex a,Vertex b,Vertex c,Vertex d,DWORD color) {
    a.color=b.color=c.color=d.color=color;
    verts[used++]=a; verts[used++]=b; verts[used++]=c;
    verts[used++]=a; verts[used++]=c; verts[used++]=d;
}
static void cube(float x,float y,float z,float w,float h,float d,float s,float c,DWORD rgb) {
    Vertex p[8];
    for(int k=0;k<8;++k){
        float u=(k&1?.5f:-.5f)*w,v=(k&2?.5f:-.5f)*d;
        p[k]={x+u*c+v*s,y+(k&4?.5f:-.5f)*h,z-u*s+v*c,0};
    }
    quad(p[0],p[1],p[5],p[4],tint(rgb,174)); quad(p[1],p[3],p[7],p[5],tint(rgb,215));
    quad(p[3],p[2],p[6],p[7],tint(rgb,236)); quad(p[2],p[0],p[4],p[6],tint(rgb,153));
    quad(p[4],p[5],p[7],p[6],tint(rgb,256)); quad(p[0],p[1],p[3],p[2],tint(rgb,115));
}
static void buildMap() {
    used=0;
    for(int z=-40;z<40;z+=2) for(int x=-40;x<40;x+=2) {
        int base=((x+z)&2)?29:34;
        float r=base*.62f,g=base,b=base*1.35f;
        for(int i=0;i<count;++i) {
            const Obj& o=items[i]; if(o.type!=Light) continue;
            float dx=x+1-o.x,dz=z+1-o.z;
            float k=3.f/(6.f+dx*dx+dz*dz+o.y*o.y);
            r+=k*(o.rgb>>16); g+=k*(o.rgb>>8&255); b+=k*(o.rgb&255);
        }
        DWORD color=0xff000000|(DWORD(clamp(r,0,255))<<16)|(DWORD(clamp(g,0,255))<<8)|DWORD(clamp(b,0,255));
        float a=float(x),t=float(z);
        quad({a,0,t,0},{a+2,0,t,0},{a+2,0,t+2,0},{a,0,t+2,0},color);
    }
    for(int i=0;i<count;++i) {
        const Obj& o=items[i];
        if(o.type==Box||o.type==Model) cube(o.x,o.y,o.z,o.w,o.h,o.d,o.s,o.c,o.rgb);
        if(o.type==Light) cube(o.x,o.y,o.z,.25f,.25f,.25f,0,1,o.rgb);
    }
    fixedCount=used;
}
static IDirect3DDevice8* dev;
static D3DPRESENT_PARAMETERS pp;
static bool init3D(IDirect3D8* d3d) {
    D3DDISPLAYMODE mode;
    if(FAILED(d3d->GetAdapterDisplayMode(0,&mode))) return false;
    pp.Windowed=TRUE; pp.hDeviceWindow=window; pp.SwapEffect=D3DSWAPEFFECT_DISCARD;
    pp.BackBufferWidth=800; pp.BackBufferHeight=600; pp.BackBufferCount=1;
    pp.BackBufferFormat=mode.Format;
    pp.EnableAutoDepthStencil=TRUE; pp.AutoDepthStencilFormat=D3DFMT_D16;
    return SUCCEEDED(d3d->CreateDevice(0,D3DDEVTYPE_HAL,window,D3DCREATE_SOFTWARE_VERTEXPROCESSING,&pp,&dev));
}
static HRESULT frame() {
    HRESULT hr=dev->TestCooperativeLevel();
    if(hr==D3DERR_DEVICENOTRESET) hr=dev->Reset(&pp);
    if(FAILED(hr)) return hr;
    float s,c,sp,cp; trig(yaw,s,c); trig(pitch,sp,cp);
    D3DMATRIX view={},projection={};
    view._11=c; view._31=-s; view._41=-px*c+pz*s;
    view._12=s*sp; view._22=cp; view._32=c*sp; view._42=-(px*s+pz*c)*sp-1.62f*cp;
    view._13=-s*cp; view._23=sp; view._33=-c*cp; view._43=(px*s+pz*c)*cp-1.62f*sp;
    view._44=1;
    projection._11=1; projection._22=4.f/3;
    projection._33=150.f/149.9f; projection._34=1; projection._43=-.1f*projection._33;
    dev->SetTransform(D3DTS_VIEW,&view); dev->SetTransform(D3DTS_PROJECTION,&projection);
    dev->SetRenderState(D3DRS_ZENABLE,D3DZB_TRUE);
    dev->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);
    dev->SetRenderState(D3DRS_LIGHTING,FALSE);
    dev->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1);
    dev->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_DIFFUSE);
    dev->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_DISABLE);
    dev->SetVertexShader(D3DFVF_XYZ|D3DFVF_DIFFUSE);
    used=fixedCount;
    trig((GetTickCount()%6000)*.00104719755f,s,c);
    for(int i=0;i<count;++i) {
        const Obj& o=items[i];
        if(o.type==Goal&&!o.taken) cube(o.x,o.y+.35f+.1f*s,o.z,.5f,.66f,.5f,s,c,o.rgb);
        if(o.type==Exit) {
            DWORD color=remaining?0xffde674c:0xff000000|o.rgb;
            auto edge=[&](float x,float y){ return Vertex{o.x+x*o.c,y,o.z-x*o.s,0}; };
            const float sides[]={-1.f,.8f}; for(float x:sides) quad(edge(x,0),edge(x+.2f,0),edge(x+.2f,2),edge(x,2),color);
            quad(edge(-1,2),edge(1,2),edge(1,2.2f),edge(-1,2.2f),color);
        }
    }
    hr=dev->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,won?0xff124037:0xff101929,1,0);
    if(FAILED(hr)||FAILED(hr=dev->BeginScene())) return hr;
    for(unsigned i=0;i<used;i+=3072) {
        unsigned n=used-i; if(n>3072) n=3072;
        hr=dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST,n/3,verts+i,sizeof(Vertex));
        if(FAILED(hr)) break;
    }
    HRESULT end=dev->EndScene();
    if(FAILED(hr)) return hr;
    if(FAILED(end)) return end;
    return dev->Present(nullptr,nullptr,nullptr,nullptr);
}
static LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    static int lastX,lastY;
    int x=(short)LOWORD(lp),y=(short)HIWORD(lp);
    switch(msg) {
    case WM_KEYDOWN:
        if(wp==VK_ESCAPE) DestroyWindow(h);
        if(wp=='R') reset();
        return 0;
    case WM_LBUTTONDOWN: lastX=x;lastY=y;drag=true; SetCapture(h); return 0;
    case WM_MOUSEMOVE:
        if(drag) { yaw-=(x-lastX)*.006f; pitch=clamp(pitch-(y-lastY)*.006f,-1.35f,1.35f); lastX=x;lastY=y; }
        return 0;
    case WM_LBUTTONUP: ReleaseCapture(); drag=false; return 0;
    case WM_CAPTURECHANGED: drag=false; return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h,msg,wp,lp);
}
static bool logic() {
    if(!parse("DIMO8\nspawn 0 0 3 1 1 1 0 0 0 0 0\nbox 0 1 0 4 2 .01 45 1 1 1 1\n"
              "goal 0 1 2 1 1 1 0 0 255 0 0\nexit 0 0 4 1 1 1 0 0 0 255 0\n")) return false;
    reset();
    if(!blocked(1,-1)||blocked(1,1)||blocked(px,pz)) return false;
    advance(0,-1);
    advance(0,-5);
    if(pz<=0||remaining||won) return false;
    advance(0,4-pz);
    return won&&!parse("DIMO8\nspawn bad");
}
static int run(bool test) {
    if(test&&!logic()) return 1;
    if(!load()) return 2;
    reset();
    if(blocked(px,pz)) return 3;
    buildMap();
    WNDCLASSW cls={};
    cls.hInstance=GetModuleHandleW(nullptr); cls.lpfnWndProc=proc;
    cls.lpszClassName=L"DimoboxD8"; cls.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    if(!RegisterClassW(&cls)) return 4;
    DWORD style=WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
    RECT rect={0,0,800,600}; AdjustWindowRect(&rect,style,FALSE);
    window=CreateWindowExW(0,cls.lpszClassName,L"Dimobox Legacy",style,CW_USEDEFAULT,CW_USEDEFAULT,
        rect.right-rect.left,rect.bottom-rect.top,nullptr,nullptr,cls.hInstance,nullptr);
    if(!window) return 4;
    IDirect3D8* d3d=Direct3DCreate8(D3D_SDK_VERSION);
    if(!d3d||!init3D(d3d)) return 5;
    title();
    if(!test) ShowWindow(window,SW_SHOW);
    DWORD previous=GetTickCount();
    int code=0;
    for(;;) {
        MSG m;
        while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) {
            if(m.message==WM_QUIT) goto done;
            TranslateMessage(&m); DispatchMessageW(&m);
        }
        DWORD now=GetTickCount(),elapsed=now-previous;
        if(!test&&elapsed<16) { Sleep(1); continue; }
        previous=now;
        if(!test&&IsIconic(window)) { Sleep(50); continue; }
        if(!test&&GetForegroundWindow()==window) tick(clamp(elapsed*.001f,0,.06f));
        HRESULT hr=frame();
        if(FAILED(hr)&&hr==D3DERR_DEVICELOST&&!test) { Sleep(100); continue; }
        if(FAILED(hr)) { code=6; break; }
        if(test) break;
    }
done:
    dev->Release(); d3d->Release();
    return code;
}
extern "C" void start() {
    const wchar_t* args=GetCommandLineW();
    bool quote=false;
    while(*args) { if(*args=='"') quote=!quote; if(!quote&&*args==' ') break; ++args; }
    while(*args==' ') ++args;
    bool test=lstrcmpW(args,L"--test")==0;
    int code=run(test);
    if(code&&!test) MessageBoxW(nullptr,code==2?L"Invalid map.dimo8. Export a map with spawn and exit.":
        code==3?L"Blocked starting position.":L"Direct3D 8 device or rendering failed.",L"Dimobox Legacy",MB_OK|MB_ICONERROR);
    ExitProcess(code);
}
