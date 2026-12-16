// Isolated route propagation fixtures, no GL, game data or save files.
// References in these tiny graphs are unique top-level names. The real smoke
// pass uses World::find from world.cpp, including its scope and lift semantics.
#define HR_PC
#include "campaign_progress.h"
#include "world.h"
#include <cassert>
#include <memory>
#include <utility>
#include <cstdio>

int World::find(int from,const std::string& path) const {
    if(path.empty()||path==".")return from;
    for(int i=0;i<int(ents.size());i++)if(ents[i].name==path)return i;
    return -1;
}

struct Level {
    struct {
        bool groundBelow(float,float,float,float,float&,float&) const{return true;}
        int boxUnder(float,float,float,float) const{return -1;}
    } col;
};
struct App {
    struct Spawn { int ent; };
    struct { std::vector<Spawn> spawnDefs; } game;
    struct { float pos[3]{}; } player;
    int levelIdx=0;
    std::vector<std::string> levels{"level2","low3"};
    std::unique_ptr<Level> level=std::make_unique<Level>();
    World world;
};
#define LOGI(...) do {std::printf(__VA_ARGS__);std::puts("");} while(0)
#include "campaign_audit.inc"

int main(){
    App a;
    auto& e=a.world.ents;e.resize(8);
    e[0].name="level";e[0].ev["OnLevelStarted"]={{"zone","Activate()",0}};
    e[1].name="zone";e[1].kind=Ent::Trigger;e[1].active=false;
    e[1].poly={0,0,1,0,1,1,0,1};e[1].ev["OnEnter"]={{"save","",0},{"counter","",0}};
    e[2].name="save";e[2].ext="script_save_game";e[2].ev["OnPostSave"]={{"counter","",0}};
    e[3].name="counter";e[3].kind=Ent::Counter;e[3].need=2;
    e[3].ev["OnCounterHit"]={{"finish","Activate()",0}};
    e[4].name="finish";e[4].extra="level_completed";e[4].next="low3";
    e[5].name="door";e[6].name="controller";e[6].active=false;
    e[7].name="panel";e[7].kind=Ent::Button;e[7].ev["OnUse"]={{"controller","",0}};
    World::Door d;d.owner=5;d.controller=6;d.button[0]=7;
    a.world.doors.push_back(d);
    RouteGraph g(a);g.run();
    assert(g.live(4,"activate")&&g.live(5,"OnOpen"));
    e[3].need=3;
    RouteGraph shortfall(a);shortfall.run();
    assert(!shortfall.live(4,"activate"));
    e[3].need=2;e[0].ev["OnLevelStarted"][0].func="Deactivate()";e[5].active=false;
    RouteGraph off(a);off.run();
    assert(!off.live(1,"OnEnter")&&!off.live(4,"activate")&&!off.live(5,"OnOpen"));
    e[0].ev["OnLevelStarted"][0].func="Activate()";e[1].poly.clear();
    RouteGraph invalid(a);invalid.run();
    assert(invalid.invalid==1&&!invalid.live(4,"activate"));
    e[1].poly={0,0,1,0,1,1};e[2].ev["OnPostSave"][0].obj="absent";
    RouteGraph missing(a);missing.run();
    assert(missing.unresolved.size()==1&&!missing.live(4,"activate"));
    puts("campaign graph fixtures OK");
}
