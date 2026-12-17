#include "motion.hpp"
#include <cassert>
using namespace motion;

int main() {
    for(int id=1;id<=13;++id) for(int h=0;h<2;++h) {
        const bool club=id==9||id==12;
        const bool longGun=(id>=3 && id<=7)||id==10;
        Motion m;
        m.info.mainHand=h;m.info.slot=club?3:1;
        m.info.hl2Weapon=id;m.info.drawGun=!club;m.info.drawBlade=club;
        VrFrame f{};
        f.head=basis({},{0,0,-1},{0,1,0});
        auto& main=f.hand[h];
        auto& other=f.hand[1-h];
        auto tick=[&](){m.update(f,.012f,true);};
        main.grip=main.aim=basis({.04f,-.2f,-.3f},{0,0,-1},{0,1,0});
        const auto front=frontGrip(1,id);
        assert((front.reach>0)==longGun);
        const auto delta=longGun?Vec{.035f,front.height,-front.reach}:Vec{0,0,club?-.10f:-.33f};
        other.grip=basis(xyz(main.grip)+delta,{0,0,-1},{0,1,0});
        tick();other.squeeze=1;tick();
        assert(m.info.twoHand==(longGun || id==9));
        if(club) assert(std::abs(length(m.tip-xyz(main.grip))-(id==9?.5243f:.4346f))<.0001f);
        if(longGun) {
            f.head=basis({},{.2f,.17f,-1},{.2f,1,.3f});
            tick();
            auto view=f;
            m.fitToGun(view);
            auto& trigger=view.hand[h];
            auto& support=view.hand[1-h];
            Vec forward=rotate(trigger.aim,{0,0,-1}),up=rotate(trigger.aim,{0,1,0});
            Vec span=xyz(support.grip)-xyz(trigger.grip);
            assert(length(xyz(trigger.grip)-xyz(main.grip))<.00001f);
            assert(length(span-foregrip(1,forward,up,id))<.00001f);
            assert(dot(unit(span),unit(delta))>.9999f);
            assert(dot(rotate(support.grip,{0,0,-1}),front.vertical?up:forward)>.9999f);
            other.grip.ok=false;tick();
            assert(!m.info.twoHand);
        }
        other.squeeze=0;tick();
        main.grip=basis({.24f,-.69f,-.02f},{0,0,-1},{0,1,0});
        main.squeeze=1;tick();
        assert(!m.selected && !m.info.nearSlot[h]);
    }
}
