// Original two-seater utility 4x4. Local units are metres, +Y forward, Z up.
// No DMS, game archive, image file or GPU is needed to build the mesh.
#pragma once
#include "dds.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace sb_jeep {
constexpr float tau=6.28318530718f;
struct V {
    float x,y,z;
    V operator+(V b) const {return {x+b.x,y+b.y,z+b.z};}
    V operator-(V b) const {return {x-b.x,y-b.y,z-b.z};}
    V operator*(float s) const {return {x*s,y*s,z*s};}
    float dot(V b) const {return x*b.x+y*b.y+z*b.z;}
    V cross(V b) const {return {y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x};}
    V unit() const {return *this*(1.f/sqrtf(std::max(1e-14f,dot(*this))));}
};
constexpr V X{1,0,0},Y{0,1,0},Z{0,0,1};
enum Surface {
    Paint, Ivory, Charcoal, Rubber, Steel, Alloy, Orange, Deep,
    Lens, Stop, Indicator, Glass, Mirror, Seat, Mesh, Dashboard,
    Plate, Marking, Gauge, Vent, Cargo, Canvas, Sidewall, Tread
};

// Each panel addresses one padded tile, including the lettering, gauge and lenses.
static void finish(Image& out,bool wheel) {
    constexpr uint8_t rgb[][3]={
        {42,108,111},{230,220,191},{47,53,56},{23,26,29},{92,101,104},{180,187,183},{235,133,46},{16,21,24},
        {242,235,199},{190,27,17},{248,142,36},{37,66,79},{137,180,197},{63,59,53},{21,25,26},{39,45,46},
        {230,186,77},{43,108,111},{13,26,31},{33,41,43},{118,113,80},{202,148,74},{33,36,39},{47,49,49}
    };
    constexpr uint8_t type[][7]={
        {30,17,17,17,17,17,30},{17,27,21,21,17,17,17},
        {2,6,10,18,31,2,2},{14,17,1,2,4,8,31}
    };
    const int size=wheel?16:64;
    out.w=size*8; out.h=size*4; out.hasAlpha=false;
    out.rgba.resize(out.w*out.h*4);
    uint32_t seed=1973;
    for(int y=0;y<out.h;y++)for(int x=0;x<out.w;x++){
        int id=(y/size)*8+x/size;
        if(id>Tread)id=Charcoal;
        const int px=x%size,py=y%size;
        const float u=(px+.5f)/size, v=(py+.5f)/size, dx=u-.5f, dy=v-.5f;
        const float r=sqrtf(dx*dx+dy*dy);
        seed=1664525u*seed+1013904223u;
        float value=1.f, noise=float(seed>>24)/255.f-.5f;
        switch(id) {
        case Paint: case Marking: {
            if(id==Marking) {
                float stripe=v+.15f*std::clamp(u*3.f-.85f,0.f,1.f);
                if(stripe>.51f&&stripe<.66f)id=Orange;
                if(stripe>.68f&&stripe<.711f)id=Ivory;
            }
            value=1.05f-.09f*v;
            if(v>.72f&&noise>.32f) value*=.74f;
            break;
        }
        case Lens: case Stop: case Indicator:
            value=.99f+.17f*cosf(px*1.35f)+.10f*cosf(py*2.7f)+.27f*(.36f-r);
            if(id==Lens&&r<.28f) value+=.15f;
            break;
        case Glass: case Mirror:
            value=.76f+.6f*(1.f-v)+.20f*std::clamp(1.f-fabsf(u-.48f*v-.38f)*6.f,0.f,1.f);
            break;
        case Seat: case Canvas:
            value=.97f+.06f*cosf(py*2.f)+.07f*cosf(px*1.2f);
            if(px%13==2 && py%5!=0)value*=.63f;
            break;
        case Mesh: value=((px+py)%6==0||(px-py)%6==0)?2.4f:.8f;break;
        case Vent: value=py%7<2?.45f:py%7==3?1.57f:1.f;break;
        case Gauge: {
            float angle=atan2f(dy,dx);
            if(r>.32f&&r<.366f&&cosf(32*angle)>.12f)id=Ivory;
            if(r<.295f&&dx<.01f&&fabsf(dy-.52f*dx)<.02f)id=Indicator;
            if(r<.054f)id=Alloy;
            break;
        }
        case Plate: {
            int k=(px-8)/12;
            if(px>=8&&px<56&&py>=14&&py<49&&k<4){
                int bit=(px-8)%12/2;
                if(bit<5&&(type[k][(py-14)/5]&(16>>bit)))id=Deep;
            }
            if(py==7||py==56||px==5||px==58)id=Steel;
            break;
        }
        case Tread: case Sidewall: value=.94f+.11f*cosf(28.f*v);break;
        default: break;
        }
        uint8_t* p=out.rgba.data()+4*(y*out.w+x);
        for(int i=0;i<3;i++)p[i]=uint8_t(std::clamp(rgb[id][i]*value+noise*9.f,0.f,255.f));
        p[3]=255;
    }
}

struct Builder {
    std::vector<float>& v;
    void put(V p,V n,int mat,float u,float t){
        const float a[]={p.x,p.y,p.z,n.x,n.y,n.z,((mat%8)+.065f+.87f*u)/8.f,((mat/8)+.065f+.87f*t)/4.f};
        v.insert(v.end(),a,a+8);
    }
    void face(V a,V b,V c,V d,int mat,V hint){
        V n=(b-a).cross(c-a).unit();
        if(n.dot(hint)<0) {
            n=n*(-1);put(a,n,mat,0,1);put(c,n,mat,1,0);put(b,n,mat,1,1);
            put(a,n,mat,0,1);put(d,n,mat,0,0);put(c,n,mat,1,0);
        } else {
            put(a,n,mat,0,1);put(b,n,mat,1,1);put(c,n,mat,1,0);
            put(a,n,mat,0,1);put(c,n,mat,1,0);put(d,n,mat,0,0);
        }
    }
    void panel(V p,V w,V h,int mat,V hint){
        w=w*.5f;h=h*.5f;
        face(p-w-h,p+w-h,p+w+h,p-w+h,mat,hint);
    }
    void beam(V p,V w,V d,V h,int mat){
        for(float s:{-1.f,1.f}) {
            panel(p+w*(.5f*s),d,h,mat,w*s);
            panel(p+d*(.5f*s),w,h,mat,d*s);
            panel(p+h*(.5f*s),w,d,mat,h*s);
        }
    }
    void box(float x,float y,float z,float w,float d,float h,int mat){
        beam({x,y,z},X*w,Y*d,Z*h,mat);
    }
    void strut(V a,V b,V cross,float thickness,int mat){
        beam((a+b)*.5f,cross,b-a,(b-a).cross(cross).unit()*thickness,mat);
    }
    // A flared barrel joining two arbitrary planes. Capped ends have planar UVs.
    void drum(V a,V b,float r,float q,int mat,int steps=12,bool caps=true){
        const V axis=(b-a).unit();
        const V right=(fabsf(axis.z)>.94f?Y:Z).cross(axis).unit(),up=axis.cross(right);
        V ex=right; float u=1,t=.5f;
        for(int j=1;j<=steps;j++){
            float cs=cosf(tau*j/steps),sn=sinf(tau*j/steps);
            V next=right*cs+up*sn;
            face(a+ex*r,a+next*r,b+next*q,b+ex*q,mat,ex+next);
            float nx=.5f+.5f*cs,ny=.5f-.5f*sn;
            if(caps) {
                V back=axis*(-1);
                put(a,back,mat,.5f,.5f);put(a+next*r,back,mat,nx,ny);put(a+ex*r,back,mat,u,t);
                put(b,axis,mat,.5f,.5f);put(b+ex*q,axis,mat,u,t);put(b+next*q,axis,mat,nx,ny);
            }
            ex=next;u=nx;t=ny;
        }
    }
    void rod(V a,V b,float r,int mat,int steps=8){drum(a,b,r,r,mat,steps);}
    // In the local wheel frame, +X points outboard. Section radii leave
    // clearance for the chevron tread while retaining a .425 m rolling radius.
    void wheel(V c,V axis,float scale=1.f){
        const V f=Z.cross(axis);
        auto at=[&](float x){return c+axis*(x*scale);};
        auto rim=[&](float x,float a,float y,float b,int m,bool caps=false){
            drum(at(x),at(y),a*scale,b*scale,m,24,caps);
        };
        rim(-.142f,.332f,-.113f,.393f,Sidewall,true);
        rim(-.113f,.393f,.112f,.393f,Rubber);
        rim(.112f,.393f,.156f,.351f,Tread);
        rim(.156f,.351f,.17f,.308f,Sidewall);
        rim(.17f,.308f,.151f,.239f,Rubber);
        rim(.151f,.239f,.162f,.225f,Alloy);
        rim(.162f,.225f,.138f,.211f,Steel);
        rim(.119f,.212f,.128f,.212f,Deep,true);
        for(int i=0;i<24;i++) {
            for(float s:{-1.f,1.f}){
                float angle=tau*(i+.1f*s)/24.f;
                const V radial=f*cosf(angle)+Z*sinf(angle),tangent=axis.cross(radial);
                const V offset=axis*.135f+tangent*(.035f*s);
                const V across=tangent*.068f-axis*(.018f*s);
                beam(at(s*.065f)+radial*(.407f*scale),offset*scale,across*scale,radial*(.029f*scale),Tread);
            }
        }
        for(int i=0;i<8;i++){
            const float a=tau*i/8.f;
            const V radial=f*cosf(a)+Z*sinf(a), tangent=axis.cross(radial);
            face(at(.16f)+(radial*.06f-tangent*.019f)*scale,
                 at(.16f)+(radial*.06f+tangent*.019f)*scale,
                 at(.146f)+(radial*.219f+tangent*.042f)*scale,
                 at(.146f)+(radial*.219f-tangent*.016f)*scale,Steel,axis);
            V lug=radial*(.071f*scale);
            rod(at(.18f)+lug,at(.193f)+lug,.011f*scale,Alloy,5);
        }
        drum(at(.132f),at(.181f),.095f*scale,.086f*scale,Steel,12);
        drum(at(.181f),at(.205f),.051f*scale,.046f*scale,Charcoal,10);
    }
    // The flares follow the actual cut-outs in the body. The chassis stops
    // short of the tyres, so both wheel wells stay open from below.
    void arch(float s,float y){
        const V out=X*s;
        const V curve[]={{0,-.52f,.48f},{0,-.5f,.69f},{0,-.368f,.843f},{0,-.255f,.91f},
                         {0,.255f,.91f},{0,.368f,.843f},{0,.50f,.69f},{0,.52f,.48f}};
        const V center={.822f*s,y,0};
        auto lip=[&](V v){return center+v+V{.238f*s,v.y*.11f,(v.z-.38f)*.1f};};
        for(int i=1;i<8;i++){
            const V a=center+curve[i-1],b=center+curve[i];
            const V c=lip(curve[i-1]),d=lip(curve[i]);
            const V up={0,curve[i].y+curve[i-1].y,curve[i].z+curve[i-1].z-.9f};
            face(a,b,b+Z*(1.105f-b.z),a+Z*(1.105f-a.z),Paint,out);
            face(a,b,d,c,Charcoal,up);
            face(c,d,d-Z*.055f,c-Z*.055f,Charcoal,out);
            face(a,b,b-out*.206f,a-out*.206f,Deep,up*(-1));
            face(a-Z*.054f,b-Z*.054f,d-Z*.054f,c-Z*.054f,Deep,up*(-1));
        }
        box(.896f*s,y-.532f,.379f,.271f,.035f,.258f,Rubber);
    }
    void side(float s){
        const V out=X*s;
        arch(s,-1.34f); arch(s,1.34f);
        box(.785f*s,0,.775f,.074f,1.642f,.66f,Deep);
        box(.785f*s,1.923f,.774f,.074f,.126f,.662f,Paint);
        box(.78f*s,0,1.143f,.09f,3.825f,.098f,Paint);
        // Framed door, exposed hinges, latch and step.
        box(.817f*s,-.034f,.841f,.039f,1.476f,.65f,Paint);
        panel({.838f*s,-.034f,.847f},Y*(1.458f*s),Z*.632f,Marking,out);
        for(float h:{.606f,1.037f})box(.844f*s,.703f,h,.036f,.128f,.054f,Steel);
        box(.848f*s,-.544f,1.045f,.043f,.196f,.054f,Charcoal);
        box(.871f*s,-.545f,1.051f,.026f,.142f,.018f,Alloy);
        box(.854f*s,-.032f,.477f,.123f,1.56f,.071f,Charcoal);
        box(.943f*s,-.032f,.347f,.163f,1.446f,.072f,Steel);
        panel({.951f*s,-.032f,.384f},X*.125f,Y*1.393f,Mesh,Z);
        for(float y:{-.55f,.52f})box(.765f*s,y,.335f,.36f,.076f,.068f,Charcoal);
        // The front window stays open. Glass in the cargo bay is darkened.
        box(.791f*s,-1.314f,1.52f,.066f,1.077f,.653f,Ivory);
        const V sill={.825f*s,-1.305f,1.534f};
        panel(sill,Y*.945f,Z*.514f,Rubber,out);
        panel(sill+out*.005f,Y*.89f,Z*.464f,Glass,out);
        box(.794f*s,-.769f,1.52f,.068f,.093f,.714f,Charcoal);
        box(.809f*s,-.707f,1.521f,.044f,.032f,.705f,Ivory);
        box(.809f*s,-.075f,1.199f,.073f,1.352f,.036f,Charcoal);
        strut({.792f*s,.687f,1.172f},{.752f*s,.372f,1.856f},X*.075f,.079f,Paint);
        strut({.789f*s,.56f,1.193f},{1.025f*s,.526f,1.303f},Y*.035f,.037f,Charcoal);
        box(1.032f*s,.523f,1.367f,.162f,.088f,.211f,Charcoal);
        panel({1.032f*s,.477f,1.366f},X*.137f,Z*.177f,Mirror,Y*(-1));
        // Seats and padded backrests.
        const float x=.392f*s;
        box(x,-.275f,.684f,.43f,.397f,.294f,Charcoal);
        box(x,-.193f,.859f,.524f,.55f,.126f,Seat);
        strut({x,-.416f,.834f},{x,-.555f,1.347f},X*.501f,.14f,Seat);
        for(float j:{-1.f,1.f}){
            strut({x+.225f*j,-.375f,.886f},{x+.225f*j,-.497f,1.298f},X*.078f,.152f,Charcoal);
            box(x+.22f*j,-.165f,.923f,.084f,.479f,.067f,Charcoal);
            rod({x+j*.077f,-.557f,1.341f},{x+j*.077f,-.557f,1.461f},.012f,Alloy,6);
        }
        box(x,-.562f,1.477f,.307f,.118f,.169f,Seat);
    }
    void cockpit(){
        box(0,.539f,1.01f,1.515f,.237f,.285f,Dashboard);
        box(0,.522f,1.164f,1.523f,.325f,.053f,Charcoal);
        box(-.39f,.409f,1.169f,.482f,.161f,.149f,Deep);
        for(float x:{-.514f,-.371f,-.267f}){
            float r=x<-.3f?.06f:.034f;
            rod({x,.331f,1.166f},{x,.32f,1.166f},r,Alloy,16);
            rod({x,.32f,1.166f},{x,.312f,1.166f},r-.008f,Gauge,16);
        }
        for(float x:{-.661f,.232f,.658f})box(x,.413f,1.079f,.13f,.043f,.072f,Vent);
        box(.025f,.396f,1.032f,.261f,.083f,.18f,Steel);
        panel({.025f,.351f,1.068f},X*.216f,Z*.072f,Glass,Y*(-1));
        for(int i=0;i<5;i++)box(.025f+(i-2)*.044f,.342f,.986f,.028f,.018f,.027f,i==0?Orange:Charcoal);
        box(.438f,.41f,.968f,.422f,.044f,.153f,Charcoal);
        box(.438f,.38f,.999f,.118f,.028f,.026f,Alloy);
        const V c={-.39f,.211f,1.126f};
        rod({-.39f,.427f,1.026f},c,.047f,Deep);
        rod(c+Y*.018f,c-Y*.025f,.067f,Charcoal,12);
        V vertical={0,.42f,.908f};
        for(int i=0;i<20;i++){
            auto rim=[&](float a){return c+(X*cosf(a)+vertical*sinf(a))*.182f;};
            V p=rim(tau*i/20.f), q=rim(tau*(i+1)/20.f);
            drum(p,q,.017f,.017f,Rubber,6,false);
            if(i==0||i==10||i==15)strut(c,p,Y*.022f,.033f,Steel);
        }
        box(0,-.111f,.716f,.169f,.867f,.287f,Dashboard);
        rod({0,.089f,.852f},{0,.046f,1.025f},.013f,Steel);
        rod({0,.046f,1.012f},{0,.046f,1.069f},.039f,Charcoal);
        box(0,.405f,1.782f,.024f,.024f,.151f,Charcoal);
        box(0,.398f,1.719f,.213f,.043f,.055f,Charcoal);
        panel({0,.375f,1.719f},X*.192f,Z*.042f,Mirror,Y*(-1));
    }
    void body(){
        // Ladder frame, driveshaft, transaxles and skid plate.
        box(0,.014f,.534f,1.259f,3.634f,.2f,Charcoal);
        for(float s:{-1.f,1.f}){
            box(.459f*s,.052f,.373f,.096f,3.884f,.114f,Deep);
            rod({-.814f,s*1.34f,.425f},{.814f,s*1.34f,.425f},.071f,Steel);
            rod({-.158f,s*1.34f,.411f},{.158f,s*1.34f,.411f},.165f,Charcoal);
            for(float b:{-1.f,1.f}){
                V p={s*.7f,1.34f*b,.414f};
                rod(p,p+V{-.122f*s,.04f,.32f},.058f,Orange);
                rod(p,p+V{-.178f*s,.049f,.456f},.03f,Alloy);
            }
            side(s);
        }
        rod({0,-1.34f,.425f},{0,1.34f,.425f},.049f,Deep);
        box(0,-1.269f,.921f,1.48f,1.15f,.551f,Paint);
        box(0,1.292f,.903f,1.521f,1.341f,.518f,Paint);
        box(0,1.276f,1.202f,1.452f,1.201f,.064f,Paint);
        for(float s:{-1.f,1.f}){
            strut({.738f*s,.685f,1.156f},{.739f*s,1.92f,1.156f},X*.078f,.065f,Charcoal);
            box(.552f*s,1.19f,1.237f,.168f,.367f,.011f,Vent);
            box(.75f*s,1.736f,1.176f,.055f,.065f,.093f,Charcoal);
            strut({.62f*s,.707f,1.226f},{.156f*s,.649f,1.262f},X*.022f,.017f,Rubber);
        }
        // Recessed radiator, round lamps and a full-width bumper.
        box(0,1.925f,.897f,1.668f,.151f,.516f,Paint);
        panel({0,2.003f,.913f},X*.968f,Z*.323f,Mesh,Y);
        for(int k=-4;k<=4;k++)box(.103f*k,2.013f,.913f,.037f,.041f,.341f,Charcoal);
        box(0,2.094f,.534f,1.907f,.212f,.232f,Charcoal);
        beam({0,1.941f,.376f},X*.894f,V{0,.261f,.161f},V{0,-.02f,.032f},Steel);
        for(float s:{-1.f,1.f}){
            float x=.657f*s;
            rod({x,1.995f,.955f},{x,2.029f,.955f},.152f,Deep,20);
            rod({x,2.029f,.955f},{x,2.048f,.955f},.128f,Alloy,20);
            drum({x,2.047f,.955f},{x,2.07f,.955f},.113f,.1f,Lens,20);
            box(x,2.016f,.729f,.206f,.046f,.06f,Indicator);
            box(.745f*s,2.17f,.538f,.264f,.078f,.161f,Steel);
            box(.745f*s,2.213f,.539f,.16f,.027f,.078f,Lens);
            box(.449f*s,2.18f,.455f,.094f,.076f,.162f,Orange);
        }
        panel({0,2.204f,.535f},X*(-.401f),Z*.152f,Plate,Y);
        // Tailgate, stop lights, rear wiper and external spare.
        box(0,-1.838f,.908f,1.639f,.097f,.561f,Paint);
        box(0,-1.819f,1.532f,1.581f,.073f,.681f,Ivory);
        panel({0,-1.86f,1.54f},X*1.435f,Z*.47f,Rubber,Y*(-1));
        panel({0,-1.864f,1.54f},X*1.38f,Z*.421f,Glass,Y*(-1));
        strut({-.622f,-1.885f,1.351f},{-.109f,-1.885f,1.426f},Y*.015f,.023f,Charcoal);
        box(0,-1.946f,.548f,1.911f,.19f,.193f,Charcoal);
        box(0,-1.923f,1.089f,.327f,.216f,.321f,Steel);
        for(float s:{-1.f,1.f}){
            float x=.68f*s;
            box(x,-1.91f,.924f,.178f,.11f,.361f,Charcoal);
            box(x,-1.97f,1.028f,.142f,.026f,.085f,Indicator);
            box(x,-1.97f,.914f,.142f,.026f,.123f,Stop);
            box(x,-1.97f,.805f,.142f,.026f,.05f,Lens);
            box(x,-2.047f,.56f,.197f,.024f,.052f,Stop);
        }
        panel({0,-2.051f,.554f},X*.412f,Z*.149f,Plate,Y*(-1));
        wheel({0,-2.038f,1.118f},Y*(-1),.92f);
        // Hardtop, rain gutters, longitudinal rails and luggage.
        box(0,-.738f,1.865f,1.691f,2.366f,.101f,Ivory);
        box(0,-.738f,1.81f,1.702f,2.383f,.035f,Charcoal);
        for(float s:{-1.f,1.f}){
            for(float y:{-1.602f,.162f})box(.66f*s,y,1.959f,.075f,.091f,.123f,Steel);
            rod({.66f*s,-1.729f,2.009f},{.66f*s,.27f,2.009f},.032f,Charcoal);
            rod({.66f*s,-1.729f,1.956f},{.66f*s,.27f,1.956f},.019f,Steel);
        }
        for(float y:{-1.704f,-1.224f,-.744f,-.264f,.216f})box(0,y,1.948f,1.384f,.052f,.046f,Charcoal);
        box(-.183f,-1.24f,2.047f,.856f,.691f,.151f,Cargo);
        box(-.183f,-1.24f,2.132f,.884f,.719f,.047f,Charcoal);
        for(float s:{-1.f,1.f})box(-.183f+s*.287f,-1.24f,2.161f,.047f,.712f,.014f,Orange);
        for(float x:{-.422f,.422f}){
            box(x,.247f,2.017f,.311f,.088f,.094f,Deep);
            panel({x,.295f,2.017f},X*.271f,Z*.06f,Lens,Y);
        }
        cockpit();
    }
};
} // namespace sb_jeep

static void sbJeepMesh(std::vector<std::vector<float>>& data,std::vector<Image>& images){
    // Body, front left/right, rear left/right. The spare stays on the body.
    // Symmetric bumper extents preserve the wheel centres after recentering.
    data.resize(5); images.resize(5);
    for(int i=0;i<5;i++){
        auto& vertices=data[i];
        vertices.clear(); vertices.reserve(i?24000:96000);
        sb_jeep::Builder b{vertices};
        sb_jeep::finish(images[i],i!=0);
        if(!i) b.body();
        else {
            float s=(i%2)?-1.f:1.f;
            b.wheel({s*.885f,i<=2?1.34f:-1.34f,.425f},sb_jeep::X*s);
        }
    }
}
