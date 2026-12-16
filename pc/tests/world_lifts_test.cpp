// Standalone regression test. Link with world.cpp and collision.cpp, no GL context.
// The fixtures use measured level transforms and simple colliders, no game assets.
#include "world.h"
#include "level.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

extern "C" int __android_log_print(int, const char*, const char*, ...) { return 0; }
void Level::moveInstance(int, const float*) { assert(false); }
void Level::unmerge(int) { assert(false); }
void Level::playWagon(int, const std::string&) { assert(false); }
void Level::stepWagons(float) { assert(false); }

static constexpr float quarter = 1.570796327f;
static bool near(float a, float b, float eps = .002f) { return std::abs(a-b) < eps; }
static Ent object(int kind, std::string name, int parent, float x, float y, float z, float yaw=0) {
    Ent e{};
    e.kind=kind; e.name=name; e.parent=parent;
    float c=std::cos(yaw), s=std::sin(yaw);
    float m[16]={c,s,0,0,-s,c,0,0,0,0,1,0,x,y,z,1};
    std::memcpy(e.m,m,sizeof(m)); std::memcpy(e.m0,m,sizeof(m));
    return e;
}

struct Cabin { int root, mesh, door, path, button, wing; };
static Cabin addCabin(World& world, Level& level, const std::string& name, float x, float y, float z,
                       float yaw, float first, float last, float seconds, bool high=false) {
    auto add = [&](int kind, std::string label, int owner) {
        return world.add(object(kind,label,owner,x,y,z,yaw));
    };
    int lift = add(Ent::Lift,name,-1);
    world.ents[lift].liftDoor[0]="mesh.wing";
    world.ents[lift].liftPath="lift_path";
    for (auto k : {"on_activate","on_arrive","on_door_closed"}) add(Ent::Generic,k,lift);
    int mesh = add(Ent::Generic,"mesh",lift);
    float mn[3]={-1.42f,-1.55f,-.3f}, mx[3]={1.56f,1.55f,.02f};
    world.ents[mesh].box = level.col.addBox(world.ents[mesh].m,mn,mx);
    auto local = [&](int kind, std::string label, int parent, float dx, float dy, float dz, float angle=0) {
        return object(kind,label,parent,x+dx*std::cos(yaw)-dy*std::sin(yaw),
            y+dy*std::cos(yaw)+dx*std::sin(yaw),z+dz,yaw+angle);
    };
    auto button = local(Ent::Button,"button",mesh,-1.175f,0,1.19f);
    button.active=false;
    button.ev["OnActivate"]={{".","FireEvent(\"OnButtonEnable\")"}};
    button.ev["OnUse"]={{"..on_activate","Activate()"},{"mesh.blocker","Activate()"},{"mesh.blocker","Deactivate()",3}};
    button.ev["OnButtonEnable"]={{".","SetUseable(true)"}};
    button.ev["OnButtonDisable"]={{".","SetUseable(false)"}};
    int btn=world.add(button);
    world.add(local(Ent::Generic,"green",btn,-1.2f,0,1.59f));
    add(Ent::Generic,"blocker",mesh);
    // Right-hand wing in lift_hospital_01. Its static placement is the closed pose.
    auto panel = local(Ent::Generic,"door",mesh,2.984f,-.029f,0,2*quarter);
    float edgeMin[3]={1.46f,-.62f,.2f}, edgeMax[3]={1.50f,0,2.8f};
    panel.box=level.col.addBox(panel.m,edgeMin,edgeMax);
    int door=world.add(panel);
    Ent wing=object(Ent::Animpath,"wing",mesh,x,y,z,yaw);
    wing.active=false; wing.usePos=false; wing.ctrl={"door"};
    wing.T={0,2}; wing.P={2.984f,.849f,0, 2.984f,-.029f,0}; wing.Q={0,0,0,1, 0,0,0,1};
    wing.ev["OnPathCompleted"]={{".on_door_closed",""}};
    int wid=world.add(wing);
    Ent ride=object(Ent::Animpath,"lift_path",lift,x,y,z,yaw);
    ride.active=false; ride.usePos=true; ride.ctrl={high?".mesh":"mesh"};
    ride.T={0,seconds}; ride.P={0,0,first, 0,0,last}; ride.Q={1,0,0,0, 1,0,0,0};
    ride.ev["OnPathCompleted"]={{".on_arrive",""}};
    return {lift,mesh,door,world.add(ride),btn,wid};
}

static void pairTest(bool b, int fps) {
    World world;
    Level level;
    auto hi = b ? addCabin(world,level,"high",-29.001f,24.290f,132.778f,0,-60,0,5,true)
                : addCabin(world,level,"high",16.8702f,68.2665f,83.957f,quarter,-55,0,12,true);
    auto lo = b ? addCabin(world,level,"low",38.565f,17.671f,70.662f,-quarter,0,60,5)
                : addCabin(world,level,"low",-28.795f,24.282f,12.795f,0,0,75,14);
    auto& es=world.ents;
    es[lo.path].ev["OnActivate"]={{"high.on_activate",""}};
    if (b) es[lo.path].ev["OnPathCompleted"].push_back({"low","DestroySelf()"});
    es[hi.root].ev["OnLiftArrive1"]={{"high.mesh.button","Deactivate()"},{"high.mesh.button","SetUseable(false)"}};
    auto area=b ? object(Ent::Trigger,"transfer",-1,38.484f,16.8759f,98.2527f)
                : object(Ent::Trigger,"transfer",-1,-29.353f,23.768f,57.6397f);
    area.poly={-1.55f,-1.44f,2.19f,-1.36f,2.16f,2.36f,-1.64f,2.46f}; area.height=4;
    area.liftFrom="low"; area.liftTo="high";
    world.add(area);
    world.build(level);
    assert(world.find(hi.path,".mesh")==hi.mesh);
    assert(world.find(lo.button,"..on_activate")==world.find(lo.root,".on_activate"));
    assert(world.find(lo.button,"mesh.blocker")==world.find(lo.root,".mesh.blocker"));
    assert(near(es[lo.door].m[12]-es[lo.mesh].m[12],b?.849f:2.984f));
    assert(near(es[lo.door].m[13]-es[lo.mesh].m[13],b?-2.984f:.849f));
    assert(!es[lo.root].liftRun && !es[hi.root].liftRun);
    Player p; p.onGround=true;
    const auto* start=&es[lo.mesh].m[12];
    p.pos[0]=start[0]+.31f; p.pos[1]=start[1]-.12f; p.pos[2]=start[2]+.02f;
    float eye[3]={p.pos[0],p.pos[1],p.pos[2]+Player::eye}, facing[3]={b?0.f:-1.f,b?1.f:0.f,0};
    assert(world.usable(eye,facing)==-1);
    world.call(lo.button,"Activate()");
    assert(world.usable(eye,facing)==lo.button);
    world.use(lo.button);
    assert(es[lo.root].liftRun && !es[hi.root].liftRun);
    float yaw=.15f, wish[2]={}, dt=1.f/fps;
    for (int i=0;i<22*fps;++i) {
        p.update(level.col,dt,wish,false,false);
        world.update(dt,p.pos,nullptr,nullptr,&yaw);
        if (i==fps*3) {
            assert(es[hi.root].liftRun);
            assert(near(es[lo.door].m[12]-es[lo.mesh].m[12],b?-.029f:2.984f));
            assert(near(es[lo.door].m[13]-es[lo.mesh].m[13],b?-2.984f:-.029f));
        }
        const int support = yaw > 1 ? hi.mesh : lo.mesh;
        assert(near(p.pos[2],es[support].m[14]+.02f,.01f));
    }
    const auto* dest=&es[hi.mesh].m[12];
    assert(near(dest[2],b?132.778f:83.957f));
    assert(near(yaw,.15f+quarter));
    assert(near(p.pos[0],dest[0]+.12f) && near(p.pos[1],dest[1]+.31f));
    assert(!es[hi.root].liftRun && !es[hi.root].liftDoorsOp);
    assert(!es[hi.button].active && es[hi.button].unusable);
    assert(es[lo.root].destroyed==b);
    assert(world.unknownFuncs==0);
    std::printf("pair %c %d fps -> %.3f %.3f %.3f yaw %.3f\n",b?'B':'A',fps,p.pos[0],p.pos[1],p.pos[2],yaw);
}

static void externalCallTest() {
    World w; Level l;
    auto a = addCabin(w,l,"car",-30.931f,-41.37f,-14.153f,0,0,-7,5);
    w.ents[a.root].liftClose[0][0]=true;
    int counter=w.add(object(Ent::Counter,"trips",-1,0,0,0));
    w.ents[counter].need=3;
    w.ents[counter].ev["OnCounterHit"]={{"car.mesh.button","Deactivate()"},{"car.mesh.button","SetUseable(false)"}};
    w.ents[a.path].ev["OnActivate"]={{"trips",""}};
    w.build(l);
    auto& es=w.ents;
    assert(near(es[a.wing].prog,2) && !es[a.root].liftRun && !es[a.button].active);
    w.liftCmd(a.root,"on_activate");
    assert(es[counter].counter==1);
    float feet[3]={-30.931f,-41.37f,-14.133f};
    auto ride=[&]() { for(int i=0;i<300;++i) w.update(1.f/30,feet); };
    ride();
    assert(es[a.button].active && !es[a.button].unusable && !es[a.button].used);
    assert(near(feet[2],-21.133f));
    w.use(a.button);
    ride();
    assert(es[a.button].active && !es[a.button].used && near(feet[2],-14.133f));
    w.use(a.button);
    ride();
    assert(!es[a.button].active && es[a.button].unusable && near(feet[2],-21.133f));
    assert(es[counter].counter==3 && !es[a.root].liftRun && !es[a.root].liftDoorsOp);
    assert(w.unknownFuncs==0);
    std::puts("external call, rearm and third-trip lock OK");
}

static void platformAndSignals() {
    World w; Level l;
    auto platform=object(Ent::Generic,"platform",-1,3.159f,60.135f,11.943f);
    platform.chain="elevator_01_a|elevator|placeable|gameobject";
    float mn[3]={-2,-3,-.25f}, mx[3]={2,3,0};
    platform.box=l.col.addBox(platform.m,mn,mx);
    int cab=w.add(platform);
    auto ride=object(Ent::Animpath,"drop",-1,3.159f,60.135f,11.943f);
    ride.active=false; ride.usePos=true; ride.ctrl={"platform"};
    ride.T={0,2.6f}; ride.P={0,0,0, 0,0,-33.3326f}; ride.Q={1,0,0,0,1,0,0,0};
    int path=w.add(ride);
    auto tag=object(Ent::Spawn,"tagged",-1,0,0,0);
    tag.liftAgent=true;
    int tagged=w.add(tag);
    w.add(object(Ent::Spawn,"other",-1,0,0,0));
    auto signal=object(Ent::Generic,"winda_stop",-1,0,0,0);
    signal.ext="script_activate_ai_by_tag3";
    int wake=w.add(signal), calls=0;
    w.wakeCall=[&](int owner){assert(owner==tagged);++calls;};
    w.build(l);
    w.call(wake,"Activate()");
    assert(calls==1);
    float feet[3]={3.159f,60.135f,11.943f};
    w.call(path,"Activate()");
    for (int i=0;i<30;++i) w.update(.1f,feet);
    assert(near(feet[2],11.943f-33.3326f) && near(feet[2],w.ents[cab].m[14]));
    // Discontinuous jump to the beginning is not a ride.
    w.call(path,"Activate()");
    w.update(.1f,feet);
    assert(near(feet[2],11.943f-33.3326f));
    std::puts("platform rider, path restart and tagged wake OK");
}

static void slidingDoor() {
    World w; Level l;
    auto entity=object(Ent::Generic,"door",-1,0,0,0);
    entity.chain="door_hospital_openable|door|dummy|gameobject";
    World::Door d;
    d.owner=w.add(entity);
    auto controller=object(Ent::Generic,"controller",d.owner,0,0,0);
    controller.active=false;
    d.controller=w.add(controller);
    auto trigger=object(Ent::Trigger,"door_trigger",d.owner,0,0,0);
    trigger.poly={-2,-2,2,-2,2,2,-2,2};
    d.area=w.add(trigger);
    auto panel=object(Ent::Generic,"l",d.owner,1.327f,0,0);
    float mn[3]={-1.34f,-.17f,0}, mx[3]={0,.17f,2.65f};
    panel.box=l.col.addBox(panel.m,mn,mx);
    int leaf=w.add(panel);
    auto button=object(Ent::Button,"button",leaf,0,0,1.5f);
    button.active=false;
    button.ev["OnUse"]={{".controller",""}};
    d.button[0]=w.add(button);
    auto track=object(Ent::Animpath,"open",d.owner,0,0,0);
    track.active=false; track.usePos=false; track.ctrl={"l"};
    track.T={0,1}; track.P={1.327f,0,0, 2.4f,0,0}; track.Q={1,0,0,0,1,0,0,0};
    d.openPath[0]=w.add(track);
    track.name="close"; track.P={2.4f,0,0, 1.327f,0,0};
    d.closePath[0]=w.add(track); d.duration=1.3f;
    w.doors.push_back(d);
    w.build(l);
    auto& es=w.ents;
    float pl[3]={.3f,-1,0}, origin[3]={.3f,-1,1.5f}, ray[3]={0,1,0}, t;
    auto blocked=[&]() { return l.col.raycast(origin,ray,2,t); };
    auto tick=[&](int n) { while(n-- > 0) w.update(.05f,pl); };
    assert(es[d.button[0]].active && blocked());
    es[d.button[0]].locked=true;
    tick(35);
    assert(blocked());
    es[d.button[0]].locked=false;
    tick(35);
    assert(!blocked() && near(es[leaf].m[12],2.4f));
    tick(125); // staying in the trigger keeps the passage open
    assert(!blocked());
    pl[1]=-3;
    tick(35);
    assert(blocked() && near(es[leaf].m[12],1.327f));
    w.use(d.button[0]);
    tick(35);
    assert(!blocked());
    tick(110);
    assert(blocked() && es[d.button[0]].active && !es[d.button[0]].used);
    w.call(d.owner,"Deactivate()");
    pl[1]=-1;
    tick(40);
    assert(blocked() && !es[d.button[0]].active);
    assert(w.unknownFuncs==0);
    std::puts("door safety, trigger hold, timed use, return and script disable OK");
}

static void virtualRefs() {
    World w;
    int id=w.add(object(Ent::Lift,"isolated",-1,0,0,0));
    int child=w.add(object(Ent::Generic,"relay",id,0,0,0));
    w.ents[id].liftStage=1;
    int count=0;
    w.ents[id].ev["OnLiftArrive1"]={{"relay","Activate()"}};
    w.ents[child].story=true;
    w.storyCall=[&](const Ent&) { ++count; };
    w.ents[child].ev["OnEnter"]={{".on_arrive","Activate()",.5f}};
    w.fire(child,"OnEnter");
    w.update(.2f,nullptr);
    assert(count==0);
    w.update(.31f,nullptr);
    assert(count==1);
    w.ents[id].liftRun=true;
    w.ents[child].ev["OnEnter"]={{"missing.on_arrive",""}};
    w.fire(child,"OnEnter");
    assert(w.unknownFuncs==1 && w.ents[id].liftRun);
    std::puts("delayed virtual refs and missing lift isolation OK");
}

int main() {
#ifdef NDEBUG
#error Build this test without NDEBUG
#endif
    for (int fps : {10,15,30,60,144}) { pairTest(false,fps); pairTest(true,fps); }
    externalCallTest();
    platformAndSignals();
    slidingDoor();
    virtualRefs();
}
