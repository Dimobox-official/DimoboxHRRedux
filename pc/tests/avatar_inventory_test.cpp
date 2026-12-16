// Standalone C++17 regression. No rendering, game assets or device required.
#include "avatar_inventory.h"
#include <cassert>
#include <cstdio>

#ifdef NDEBUG
#error Enable assertions for this test
#endif

int main(){
    using Inventory=hr::AvatarInventory;
    using Event=Inventory::Event;
    Inventory items;
    assert(!items.active());
    assert(items.select("pistol"));
    auto tick=[&](bool down,float dt=.02f,bool allow=true,bool infinite=false,float length=0.f){
        return items.tick(dt,down,allow,infinite,length);
    };
    assert(items.clip()==18 && items.reserve()==150);
    assert(tick(true)==Event::Fire);
    for(int i=0;i<120;++i)assert(tick(true)==Event::None);
    assert(items.clip()==17 && items.reserve()==150);
    assert(tick(false)==Event::None);
    items.requestReload();
    assert(tick(false,.02f,true,false,1.44f)==Event::Reload);
    assert(items.reloading() && items.progress()==0);
    items.requestReload();
    assert(tick(true,.72f)==Event::None);
    assert(items.reloading() && items.progress()>.49f && items.progress()<.51f);
    assert(items.clip()==17 && items.reserve()==150);
    assert(tick(true,0.f)==Event::None);
    assert(tick(true,.73f)==Event::None);
    assert(!items.reloading() && items.clip()==18 && items.reserve()==149);
    assert(tick(true)==Event::None);
    tick(false);
    assert(tick(true)==Event::Fire);
    tick(false,.25f);
    items.requestReload();
    assert(tick(false)==Event::Reload);
    assert(items.select("smg1") && !items.reloading());
    assert(items.clip()==45 && items.reserve()==225);
    for(int i=0;i<5;++i)assert(tick(true,.1f)==Event::Fire);
    assert(items.clip()==40);
    assert(items.select("pistol"));
    assert(tick(true)==Event::None);
    assert(items.clip()==17 && items.reserve()==149);
    assert(items.collect(10) && items.reserve()==150 && !items.collect(1));
    tick(false);
    assert(tick(true,.05f,false)==Event::None);
    assert(tick(true)==Event::None);
    assert(items.clip()==17);
    tick(false);
    assert(tick(true,.02f,true,true)==Event::Fire && items.clip()==17);
    tick(false);
    assert(items.select("shotgun"));
    for(int i=0;i<2;++i){
        assert(tick(true)==Event::Fire);
        tick(false,.80f);
    }
    items.requestReload();
    assert(tick(false)==Event::Reload);
    assert(tick(false,.56f)==Event::Reload && items.clip()==5 && items.reserve()==29);
    assert(tick(false,.56f)==Event::None && items.clip()==6 && items.reserve()==28);
    assert(items.select("rpg"));
    for(int i=0;i<3;++i){
        assert(tick(true)==Event::Fire);
        assert(!items.clip());
        Event event=tick(false,.76f);
        if(i<2)assert(event==Event::Reload);
        else assert(event==Event::None);
        tick(false,1.8f);
    }
    assert(tick(true)==Event::Empty);
    assert(!items.clip()&&!items.reserve());
    tick(false);
    items.refill();
    assert(items.clip()==1 && items.reserve()==2);
    assert(items.select("crowbar"));
    assert(tick(true)==Event::Fire&&tick(true,.5f)==Event::Fire);
    assert(items.select("")&&!items.active());
    assert(tick(true,1.f)==Event::None);
    puts("PASS: held input, pause, reload lock, swap, pickup, infinite, per-round reload, empty, melee, campaign");
}
