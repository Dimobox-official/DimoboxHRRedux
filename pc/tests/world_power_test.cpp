// Standalone CPU regression. Link world.cpp + collision.cpp. No assets, device or GL required.
#include "level.h"
#include "world.h"
#include <cassert>
#include <cstdio>

#ifdef NDEBUG
#error Enable assertions for this test
#endif

extern "C" int __android_log_print(int, const char*, const char*, ...) { return 0; }
void Level::moveInstance(int, const float*) { assert(false); }
void Level::unmerge(int) { assert(false); }
void Level::playWagon(int, const std::string&) { assert(false); }
void Level::stepWagons(float) { assert(false); }

static Ent make(int kind, std::string name, int parent = -1) {
    Ent e{};
    e.kind=kind; e.parent=parent; e.name=name;
    for (int i=0;i<16;++i) e.m[i]=e.m0[i]=(i%5==0)?1.f:0.f;
    return e;
}

static int bank(World& world, float x, bool scripted) {
    auto t=make(Ent::Trigger,scripted?"proximity":"direct");
    t.chain="barrier_trigger|trigger|gameobject"; t.m[12]=t.m0[12]=x;
    t.poly={-1,-1,1,-1,1,1,-1,1};
    int id=world.add(t);
    if(scripted) {
        auto controller=make(Ent::Generic,"fx",id);
        controller.ext="script_barrier_fx"; controller.active=false;
        world.add(controller);
        world.ents[id].ev["OnEnter"].push_back({"fx","Activate()"});
        world.ents[id].ev["OnLeave"].push_back({"fx","Deactivate()"});
    }
    for (int i=0;i<6;++i) {
        auto ray=make(Ent::Generic,"ray"+std::to_string(i),id);
        ray.bpts={0,-1,0,0,1,0}; ray.btex="beam barrier";
        ray.active=false; ray.m[12]=ray.m0[12]=x+.75f;
        ray.m[14]=ray.m0[14]=i*.45f;
        world.add(ray);
        if (!scripted) {
            world.ents[id].ev["OnEnter"].push_back({ray.name,"Activate()"});
            world.ents[id].ev["OnLeave"].push_back({ray.name,"Deactivate()",.4f});
        }
    }
    return id;
}

static void checkPress() {
    World w; Level l;
    auto press=make(Ent::Generic,"machine");
    press.ext="press_01_a_working"; press.active=false;
    press.ev["OnActivate"]={{"animpath_000",""},{"a_animpath_000",""},{"trigger_killer_instant_000","",.2f}};
    press.ev["OnDeactivate"]={{"animpath_000","DestroySelf()"},{"a_animpath_000","DestroySelf()"}};
    int owner=w.add(press),jaws[2]={};
    for (int i=0;i<2;++i) {
        std::string prefix=i?"a_":"";
        const float side=i?-1.f:1.f;
        auto plate=make(Ent::Generic,prefix+"plate",owner);
        plate.m[13]=plate.m0[13]=-2*side;
        jaws[i]=w.add(plate);
        auto path=make(Ent::Animpath,prefix+"animpath_000",owner);
        path.active=false; path.usePos=false; path.ctrl.push_back(plate.name);
        // A rotated installation. Both plates must converge on world Y.
        path.m[0]=path.m[5]=0; path.m[1]=-1; path.m[4]=1;
        memcpy(path.m0,path.m,sizeof path.m);
        path.T={0,.4f,.5f,.9f,1};
        for (float x:{2.f,2.f,.75f,.75f,2.f}) {
            path.P.insert(path.P.end(),{x*side,0,0});
            path.Q.insert(path.Q.end(),{1,0,0,0});
        }
        path.ev["OnPathCompleted"]={{"trigger_killer_instant_000","Deactivate()"}};
        w.add(path);
    }
    auto zone=make(Ent::Trigger,"trigger_killer_instant_000",owner);
    zone.poly={-2,-2,2,-2,2,2,-2,2}; zone.height=4; zone.active=false;
    int trigger=w.add(zone);
    w.build(l); assert(w.presses.size()==1);
    auto& p=w.presses.front();
    float inside[3]={},outside[3]={0,2.1f,0},above[3]={0,0,5};
    assert(p.contains(w.ents[trigger],inside) && !p.contains(w.ents[trigger],outside) && !p.contains(w.ents[trigger],above));
    auto advance=[&](int n){while(n--)w.update(.05f,nullptr);};
    w.call(owner,"Activate()"); advance(2);
    assert(!p.live && !l.col.boxOn(p.gap));
    advance(10);
    assert(p.live && l.col.boxOn(p.gap));
    assert(fabsf(w.ents[jaws[0]].m[13]+.75f)<.001f && fabsf(w.ents[jaws[1]].m[13]-.75f)<.001f);
    advance(10);
    assert(!p.live && !l.col.boxOn(p.gap));
    w.call(owner,"Activate()"); advance(12);
    assert(p.live && l.col.boxOn(p.gap));
    w.call(owner,"Deactivate()"); advance(1);
    assert(!p.live && !l.col.boxOn(p.gap) && w.ents[jaws[0]].m[13]==-2.f);
    std::puts("press OK: opposite travel, rotated frame, hold, release, mid-cycle stop");
}

int main() {
    checkPress();
    World w; Level l;
    int a=bank(w,0,true), b=bank(w,10,false);
    auto gen=make(Ent::Phys,"supply");
    gen.ev["OnBreak"]={{"proximity","Deactivate()",.25f}};
    int power=w.add(gen);
    auto panel=make(Ent::Button,"button");
    panel.chain="button_panel|machine"; panel.ev["OnUse"]={{"direct","Deactivate()"}};
    int button=w.add(panel);
    auto counter=make(Ent::Counter,"four");
    counter.need=4; counter.ev["OnCounterHit"]={{"direct","DestroySelf()"}};
    int count=w.add(counter);
    w.build(l);
    auto check=[&](int owner,bool on) {
        int n=0;
        for (int id:w.ents[owner].kids) {
            Ent& e=w.ents[id];
            if (!e.fieldRay()) continue;
            assert(e.active==on && e.box>=0 && l.col.boxOn(e.box)==on);
            ++n;
        }
        assert(n==6);
    };
    float feet[3]={};
    auto step=[&](float x,float dt) { feet[0]=x; w.update(dt,feet); };
    for(int id:{a,b}) {
        int other=id==a?b:a;
        float x=w.ents[id].m[12];
        step(x,.01f); check(id,true); check(other,false);
        step(5,.01f); step(5,.25f); check(id,true);
        step(x,.01f); step(x,.25f); check(id,true);
        step(5,.01f); step(5,.41f); check(id,false);
    }
    step(0,.01f);
    w.fire(power,"OnBreak");
    step(0,.2f); check(a,true);
    step(0,.06f); check(a,false);
    w.call(a,"Activate()");
    for(int child:w.ents[a].kids) w.call(child,"Activate()");
    check(a,false);
    step(10,.01f); check(b,true);
    w.use(button); check(b,false); assert(w.ents[button].used);
    w.call(button,"Activate()"); assert(!w.ents[button].used);
    w.call(b,"Activate()"); step(10,.01f); check(b,true);
    w.call(b,"Deactivate()"); check(b,false);
    w.ents[b].fieldChildren=true;
    w.call(b,"Activate()"); check(b,true);
    for(int i=1;i<=4;++i) {
        w.call(count,"Activate()"); check(b,i<4);
        assert(w.ents[b].destroyed==(i==4));
    }
    std::puts("power OK: proximity/direct, re-entry, delay, power cut, panel reset, dependent rays, four feeds");
}
