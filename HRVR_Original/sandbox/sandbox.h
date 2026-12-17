#pragma once
#include "dds.h"
#include "archive.h"
#include <memory>
#include <array>
#include <cmath>

struct App;
struct Sandbox {
    enum Shape {Phys, Tool, Pistol, Compact, Shot, Pulse, Bow, Rocket, Bar, Magnum,
                Gravity, Frag, Baton, Bait, Slam, Crate, Drum, Chair, Cone, Block, Car, Boat, Jeep, Count};
    static constexpr const char* names[] = {"phys","tool","pistol","smg","shotgun","pulse","crossbow","rocket","crowbar","revolver",
                                            "physcannon","grenade","stunstick","bugbait","slam",
                                            "crate","drum","chair","cone","block","car","boat","jeep"};
    struct Part { GLuint vao=0,vbo=0,tex=0; int n=0; };
    struct Mesh { std::vector<Part> parts; float lo[3]{},hi[3]{}; bool local=false; };
    struct Prop {
        int type=-1,box=-1; float p[3]{},v[3]{},yaw=0;
        bool fixed=false;
        float tilt=0,spin=0,yawRate=0,tipRate=0,sleep=0,steer=0;
        bool grounded=false;
    };
    // Count is reserved for the physics beam in the render pass.
    static constexpr int Catalog=Count+1, CatalogLimit=96, PageSize=6;
    struct Entry {std::string group,title;};
    std::vector<Entry> catalog;
    std::unique_ptr<Archives> propPack;
    int catalogPage=0;
    int pageCount()const{return std::max(1,(int(catalog.size())+PageSize-1)/PageSize);}
    static bool vehicle(int type){return type>=Car&&type<=Jeep;}
    bool loadModel(App& a,int id);
    std::array<Mesh,Catalog+CatalogLimit> models;
    std::array<Prop,64> props;
    GLuint program=0,sky=0,emptyVao=0;
    Part beamPart;
    LightUniforms lights;
    bool active=false,open=false,third=false,night=false,rain=false,hdr=true,post=true;
    bool snow=false,storm=false,moon=true,stars=true,mist=false;
    int precipitation=1;
    float moonYaw=0,boltYaw=0,stormTime=0,flash=0,flightYaw=0;
    bool orbit=false;
    bool prevFire=false,lockFire=false,wasThird=false,vrRideThird=false;
    int tab=0,cell=0,held=-1,ride=-1,item=-1,lastGun=0,oldMode[2]{},oldGun=0;
    bool oldKatana=false;
    float distance=4,turn=0,speed=0,noticeTo=0,savedXp=0,rep=0;
    float spawn[3]{},rideYaw=0,beamFrom[3]{},beamEnd[3]{};
    bool beam=false,reflect=true;
    DebugFlags quality;
    std::string notice;
    static bool isMap(const std::string& id){return id=="gm_construct"||id=="gm_flatgrass";}
    bool hl2=true, pull=false, pullWasDown=false;
    bool isTool() const {return item==Phys || item==Tool || item==Gravity;}
    float clock=0;
    int lastShot=0;
    void wakeProps(){ for(auto& p:props)p.sleep=0; }
    void simulate(App& a,const float* pos,const float* aim,float dt);
    void nudge(App& a,const float* pos,const float* aim,float force);
#ifdef HR_PC
    void testPhysics(App& a);
#endif
    static void mount(App& a);
    void init(App& a);
    void close(App& a);
    void weather(App& a);
    void changeWeather(App& a,int index);
    void advanceWeather(App& a,float dt);
    void flyAvatar(App& a,float dt);
    void choose(App& a,int id);
    void toggle(App& a);
    void action(App& a,int index);
    void drawMenu(App& a,int w,int h,bool vr=false);
    void tap(App& a,float x,float y);
    void key(App& a,int key);
    void message(App& a,const std::string& s);
    bool point(App& a,float* p,float maxDistance,float radius);
    int place(App& a,int type);
    void erase(App& a,int id);
    void grab(App& a,bool freeze);
    void interact(App& a);
    // Both eyes and the seated body share this anchor. Local +X is right,
    // +Y is the nose. Coordinates use the post-conversion mesh pivot.
    void driverSeat(const float* base,float* eye) const {
        const int type=props[ride].type;
        const float side=type==Jeep?-.39f:0.f;
        const float front=type==Jeep?-.18f:type==Boat?.08f:-.28f;
        const float height=type==Jeep?1.52f:type==Boat?1.56f:1.55f;
        const float c=std::cos(rideYaw),s=std::sin(rideYaw);
        eye[0]=base[0]+s*side+c*front;
        eye[1]=base[1]-c*side+s*front;
        eye[2]=base[2]+height;
    }
    void switchView() {
        third=!third;
        if(ride>=0)vrRideThird=third;
    }
    void drive(App& a,float* wish,float sx,float sy,float dt);
    void tick(App& a,const float* pos,const float* aim,bool fire,float dt);
    void camera(App& a,const float* fwd);
    void initRenderer(App& a);
    void drawSky(const float* vp,const float* eye,float time);
    void render(App& a,const float* vp,const float* eye,const float* fwd,const float* vrGrip=nullptr);
    void matrix(const Prop& p,float* m) const;
    void box(App& a,Prop& p);
    void drawModel(App& a,int kind,const float* m,const float* vp,const float* eye,float glow=0,const Prop* prop=nullptr);
    int activeCount() const {int n=0;for(auto& x:props)n+=x.type>=0;return n;}
};
