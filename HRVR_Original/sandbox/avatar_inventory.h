#pragma once
#include <algorithm>
#include <array>
#include <string>
#include <string_view>

namespace hr {
// Independent of the renderer: missing HVA/HVM files must not change the
// input semantics or make sandbox items consume the campaign's EP1 or EP2.
class AvatarInventory {
public:
    enum Slot { Pistol, Magnum, Smg, Pulse, Shotgun, Bow, Rocket, Bar, Frag, Baton, Bait, Slam, Count };
    struct Profile {
        std::string_view id;
        int capacity, spare;
        float interval, reload, damage;
        bool repeat;
    };
    // Local HL2 scripts/weapon_*.txt (clip_size), cfg/skill.cfg (reserve
    // limits and damage), OneShot viewpack timings. RPG has one visible
    // round and two spare slots to respect the original three-round pool.
    static constexpr std::array<Profile,Count> profiles{{
        {"pistol",18,150,.17f,1.43333f,5,false},
        {"357",6,12,.70f,3.66667f,40,false},
        {"smg1",45,225,.078f,1.5f,4,true},
        {"ar2",30,60,.10f,1.56667f,8,true},
        {"shotgun",6,30,.75f,.55f,8,false},
        {"crossbow",1,10,.65f,1.83333f,100,false},
        {"rpg",1,2,.75f,1.66667f,100,false},
        {"crowbar",0,0,.4f,0,10,true},
        {"grenade",1,5,1.0f,.9f,98,false},
        {"stunstick",0,0,.52f,0,24,true},
        {"bugbait",0,0,.8f,0,0,false},
        {"slam",1,5,.8f,.8f,90,false}
    }};
    enum class Event { None, Fire, Reload, Empty };
    AvatarInventory(){refill();}
    bool active() const { return slot<Count; }
    Slot current() const { return slot; }
    int clip() const { return active()?state[slot].rounds:0; }
    int reserve() const { return active()?state[slot].spare:0; }
    int capacity() const { return active()?profiles[slot].capacity:0; }
    bool reloading() const { return remaining>0; }
    float duration() const { return length; }
    float progress() const {
        return reloading()?std::clamp(1.f-remaining/length,0.f,1.f):1.f;
    }
    void refill(){
        for(int i=0;i<Count;++i)state[i]={profiles[i].capacity,profiles[i].spare,0.f};
        remaining=0;requested=false;
    }
    bool collect(float amount) {
        if(!active() || !capacity() || !(amount>0))return false;
        auto& m=state[slot];
        const int room=profiles[slot].spare-m.spare;
        if(room<=0)return false;
        m.spare+=std::clamp(int(std::min(amount,200.f)),1,room);
        return true;
    }
    bool select(std::string_view id) {
        if((active()&&profiles[slot].id==id)||(!active()&&id.empty()))return false;
        Slot next=Count;
        for(int i=0;i<Count;++i)if(profiles[i].id==id){next=Slot(i);break;}
        if(next==slot)return false;
        slot=next;
        // Switching cancels only the unfinished reload. Already loaded rounds
        // stay in their own slot. Hold state spans switches until release.
        requested=false;remaining=length=0;
        return true;
    }
    void requestReload(){
        if(active()&&!reloading()&&clip()<capacity()&&reserve()>0)requested=true;
    }
    Event tick(float dt,bool down,bool allow,bool infinite,float clipLength){
        if(!(dt>0.f))return Event::None;
        const bool pressed=down&&!held;
        held=down;
        for(auto& m:state)m.wait=std::max(0.f,m.wait-dt);
        if(!active())return Event::None;
        auto& m=state[slot];
        const auto& spec=profiles[slot];
        if(infinite){remaining=0;requested=false;}
        if(remaining>0){
            remaining=std::max(0.f,remaining-dt);
            if(remaining>0)return Event::None;
            const int n=std::min({spec.capacity-m.rounds,m.spare,slot==Shotgun?1:spec.capacity});
            m.rounds+=n;m.spare-=n;
            if(slot==Shotgun&&m.spare>0&&m.rounds<spec.capacity){
                remaining=length;
                return Event::Reload;
            }
        }
        if(!allow||m.wait>0)return Event::None;
        if(!infinite && m.spare>0 && m.rounds<spec.capacity && (requested||m.rounds==0)){
            requested=false;
            length=slot!=Shotgun&&clipLength>.1f&&clipLength<10.f ? clipLength : spec.reload;
            remaining=length;
            return Event::Reload;
        }
        if(!down||(!pressed&&!spec.repeat))return Event::None;
        if(!infinite&&spec.capacity){
            if(!m.rounds)return pressed?Event::Empty:Event::None;
            --m.rounds;
        }
        m.wait=spec.interval;
        return Event::Fire;
    }
private:
    struct Magazine {int rounds=0,spare=0;float wait=0;};
    std::array<Magazine,Count> state{};
    Slot slot=Count;
    float remaining=0,length=0;
    bool held=false,requested=false;
};
}
