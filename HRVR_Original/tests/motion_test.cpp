#include "motion.hpp"
#include <cassert>
#include <sstream>
#include <string>
using namespace motion;
static VrPose pose(float x,float y,float z) { return {{x,y,z},{0,0,0,1},true}; }
static void swordTest(int main) {
    VrFrame f{};
    Motion m;
    f.head=pose(0,0,0);
    m.info.slot=3; m.info.mainHand=main;
    auto& a=f.hand[main]; auto& b=f.hand[1-main];
    auto& h=m.hands[main];
    a.grip=pose(.03f,-.2f,-.40f); b.grip=a.grip;
    // Touch aim and grip are different spaces. Aim points sideways.
    a.aim=a.grip; a.aim.q[1]=-.70710678f; a.aim.q[3]=.70710678f;
    auto step=[&](){m.update(f,.012f,true);};
    auto check=[&](float reach) {
        assert(length(m.tip-xyz(a.grip)-h.dir*reach)<.0001f);
        assert(std::abs(dot(h.dir,h.up))<.0001f && std::abs(length(h.up)-1)<.0001f);
        auto visual=f;
        m.fitToHandle(visual);
        for(int i=0;i<2;i++){
            auto& hand=visual.hand[i].grip;
            assert(length(xyz(hand)-xyz(f.hand[i].grip))<.00001f);
            if(m.info.twoHand) {
                auto facing=rotate(hand,{0,0,-1});
                assert(std::abs(dot(facing,h.dir))>.9999f);
                assert(std::abs(length(facing)-1.f)<.0001f);
            }
        }
    };
    step();step();
    assert(m.armed && h.dir.z<-.9999f);
    check(1.f);
    // The support is on the pommel side. Changing the grip must not
    // trigger a cut, even though the tip moves 7 cm in one frame.
    b.grip.p[2]+=.14f; b.squeeze=1;step();
    assert(m.info.twoHand && !m.swung && !m.armed && m.swingId==0);
    check(.93f);step();
    b.squeeze=0;step();
    assert(!m.info.twoHand && !m.swung && !m.armed);
    check(1.f);step();
    // Support nearest the guard. Use the exact grip span and roll.
    b.grip=a.grip;b.grip.p[0]+=.06f;b.grip.p[2]-=.08f;
    a.grip.q[2]=.70710678f; a.grip.q[3]=.70710678f;
    b.squeeze=1;step();
    assert(m.info.twoHand && !m.swung && m.swingId==0);
    assert(length(h.dir-Vec{.6f,0,-.8f})<.0001f && h.up.x<-.799f);
    check(1.05f);
    b.grip.ok=false;step();
    assert(!m.info.twoHand && !m.swung && !m.armed);
    check(1.f);
    // Reject too-wide and off-axis grips. Parallel controller-up needs
    // a stable perpendicular fallback to avoid an invalid rotation.
    a.grip=pose(.03f,-.2f,-.40f);
    for(Vec offset : {Vec{0,0,-.15f},Vec{.135f,0,0},Vec{0,0,-.04f}}) {
        b.grip=pose(.03f+offset.x,-.2f+offset.y,-.40f+offset.z);
        b.squeeze=0;step(); b.squeeze=1;step();
        assert(!m.info.twoHand && !m.swung);
    }
    b.grip=a.grip; b.grip.p[1]+=.10f;
    b.squeeze=0;step(); b.squeeze=1;step();
    assert(m.info.twoHand && h.dir.y>.9999f);
    check(1.05f);
    b.grip.p[2]+=.001f;step();
    assert(h.dir.y>.999f && !m.swung);
    b.squeeze=0;step();
    a.grip=a.aim;step();
    assert(h.dir.x>.9999f && h.up.y>.9999f);
    check(1.f);
    // A tilted and rolled head must not rotate a world-space hilt.
    f.head.q[0]=f.head.q[1]=f.head.q[2]=f.head.q[3]=.5f;
    b.grip=a.grip; b.grip.p[0]+=.09f; b.grip.p[1]+=.06f;
    b.squeeze=1;step();
    assert(m.info.twoHand);
    auto visual=f;m.fitToHandle(visual);
    auto shaft=unit(xyz(b.grip)-xyz(a.grip));
    for(auto& hand:visual.hand)
        assert(std::abs(dot(rotate(hand.grip,{0,0,-1}),shaft))>.9999f);
}
static void firearmTest(int side,int slot){
    Motion m; VrFrame f;
    m.info.mainHand=side;m.info.slot=slot;m.info.drawGun=true;
    f.head=pose(0,0,0);
    auto& h=f.hand[side];auto& o=f.hand[1-side];
    h.grip=h.aim=pose(.08f,-.21f,-.31f);
    o.grip=pose(.13f,-.19f,-.61f);
    auto tick=[&](){m.update(f,.012f,true);};
    tick();o.squeeze=1;tick();
    assert(m.info.twoHand && m.pulseMask==(1<<(1-side)) && !m.hands[1-side].grab);
    for(int k=0;k<3;++k){
        f.head.q[0]=f.head.q[2]=k*.2f;
        f.head.q[3]=std::sqrt(1-2*f.head.q[0]*f.head.q[0]);
        o.grip.p[0]+=.025f;tick();
        VrFrame drawn=f;
        m.fitToGun(drawn);
        auto& root=drawn.hand[side];
        auto forward=rotate(root.aim,{0,0,-1}),up=rotate(root.aim,{0,1,0});
        Vec front=xyz(drawn.hand[1-side].grip)-xyz(root.grip);
        assert(length(front-foregrip(slot,forward,up))<.00001f);
        assert(length(xyz(root.grip)-xyz(h.grip))<.00001f);
        assert(dot(unit(front),unit(xyz(o.grip)-xyz(h.grip)))>.99999f);
    }
    o.squeeze=0;tick();
    assert(!m.info.twoHand && m.info.mainHand==side && m.info.slot==slot);
    auto drawn=f;m.fitToGun(drawn);
    assert(length(xyz(drawn.hand[1-side].grip)-xyz(o.grip))<.00001f);
    o.squeeze=1;tick();assert(m.info.twoHand);
    o.grip.ok=false;tick();assert(!m.info.twoHand && m.info.slot==slot);
    o.grip.ok=true;tick();assert(!m.info.twoHand);
}
int main() {
    for(int h=0;h<2;++h)for(int slot=1;slot<=2;++slot)firearmTest(h,slot);
    swordTest(0);swordTest(1);
    VrFrame f;
    f.head=pose(0,0,0);
    VrHand& l=f.hand[0]; VrHand& r=f.hand[1];
    r.grip=r.aim=pose(.2f,-.2f,-.32f);l.grip=l.aim=pose(-.20f,-.23f,-.42f);
    Motion m;
    auto step=[&](){m.update(f,.012f,true);};
    step();
    assert(!m.triggerBlock);
    r.grip=pose(.24f,-.69f,-.02f);r.squeeze=1;r.trigger=1;step();
    assert(m.info.slot==0 && m.triggerBlock && m.selectId==1 && !m.hands[1].grab);
    step();assert(m.info.slot==0 && m.selectId==1);
    r.grip=pose(.2f,-.2f,-.32f);r.squeeze=0;step();
    r.squeeze=1;step();assert(m.hands[1].grab&&m.hands[1].fist);
    r.squeeze=r.trigger=0;step();l.grip=pose(-.24f,-.69f,-.02f);l.squeeze=1;step();
    assert(m.info.slot==2 && m.info.mainHand==0 && m.selectId==2);
    l.grip=pose(-.1f,-.2f,-.26f);l.squeeze=0;step();
    r.grip=pose(-.08f,-.17f,-.55f);r.squeeze=1;step();
    assert(m.info.twoHand && !m.hands[1].grab && m.hands[0].dir.x>.02f);
    r.squeeze=0;step();assert(!m.info.twoHand);
    r.grip=pose(.14f,-.08f,.15f);r.squeeze=1;step();
    assert(m.info.slot==3 && m.info.mainHand==1 && m.info.nearSlot[1]==3);
    r.grip=pose(.1f,-.2f,-.33f);r.squeeze=0;step();step();
    r.grip.p[0]+=.09f;step();assert(m.swung && m.swingId==1);
    r.grip.p[0]+=.09f;step();assert(!m.swung && m.swingId==1);
    r.grip.ok=false;step();
    r.grip=pose(.14f,-.08f,.15f);r.squeeze=1;step();
    assert(!m.selected&&m.info.slot==3&&!m.swung);
    f.head.p[0]=.4f;step();assert(length(m.lean)<.281f);
    m.suspend();assert(!m.hands[1].valid && !m.info.twoHand && !length(m.lean));
    assert(Wheel::sector(31,0,1)==1 && Wheel::sector(31,1,0)==2);
    assert(Wheel::sector(21,0,1)==1 && Wheel::sector(21,1,-.5f)==3 && Wheel::sector(21,-1,-.5f)==5);
    assert(!Wheel::sector(31,.30f,.30f) && !Wheel::sector(0,1,0));
    auto& w=m.wheel; auto& info=m.info;
    info.modeMask=21;info.modeCurrent=1;info.slot=1;
    auto tick=[&](){return w.step(info,f,true,.06f);};
    r.click=true;tick();r.click=false;assert(tick()&&!w.modeId&&!info.wheel);
    r.click=true;tick();tick();tick();tick();assert(info.wheel && info.modeSelected==1);
    r.sx=1;r.sy=-.5f;tick();assert(w.moved&&info.modeSelected==3);
    r.click=false;assert(!tick() && w.confirmed&&w.modeChoice==3&&w.modeId==1&&w.waitCenter);
    tick();assert(!w.confirmed && !info.wheel && w.modeId==1);
    r.sx=r.sy=0;tick();assert(!w.waitCenter);
    r.click=true;r.sx=-1;tick();assert(info.wheel && info.modeSelected==5);
    r.grip.ok=false;tick();r.click=false;assert(!tick()&&!w.confirmed&&!info.wheel&&w.modeId==1);
    r.grip.ok=true;r.click=true;r.sx=1;tick();info.slot=2;tick();r.click=false;
    assert(!tick()&&!w.confirmed&&w.modeId==1);
    Feedback feedback;
    assert(feedback.read("51 1 4 2 0 2 62 81 140 0 3 0 21 3 0 1000 1 700 80 375 12 1 6 19518898 3 0 0 0 -1 0 0 0 0 0"));
    Motion station;
    station.accept(feedback);
    assert(station.info.skillPoints==12 && station.info.terminal==1);
    assert(station.info.achievementIndex==19518898 && station.info.achievementStars==3);
    station.info.achievementAge=1.f;
    station.accept(feedback);
    assert(station.info.achievementAge==1.f);
    VrHand touch{};
    touch.grip.ok=true;
    auto& ui=station.terminal;
    ui.update(1,touch,true);assert(!ui.button);
    ui.update(1,touch,false);ui.update(1,touch,true);assert(ui.button==1);
    touch.b1=true;ui.update(2,touch,false);assert(!ui.button);
    touch.b1=false;ui.update(2,touch,false);
    touch.b1=true;ui.update(2,touch,false);assert(ui.button==2);
    touch.grip.ok=false;ui.update(2,touch,false);assert(!ui.button);
    touch.grip.ok=true;ui.update(2,touch,false);assert(!ui.button);
    touch.b1=false;ui.update(2,touch,false);
    touch.b2=true;ui.update(2,touch,false);assert(ui.button==3);
    ui.update(0,touch,false);assert(!ui.button && ui.blocked);
    assert(!feedback.read("51 1 4 2 0 2 62 81 140 0 3 0 21 3 0 1000 1 700 80 375 1 4 6 19518898 3 0 0 0 -1 0 0 0 0 0"));
    assert(!feedback.read("51 1 4 2 0 2 62 81 140 0 3 0 21 3 0 1000 1 700 80 375 1 1 6 19518898 4 0 0 0 -1 0 0 0 0 0"));
    assert(feedback.staminaFraction==375);
    assert(feedback.ammoFraction==700 && feedback.xpFraction==80);
    assert(feedback.modeCurrent==3 && feedback.shots==4 && feedback.health==62);
    assert(!feedback.read("51 1 4 2 0 2 62 81 140 0 3 0 80 3 0 1000 0 20 0 0 0 0 0 0 0 0 0 0 -1 0 0 0 0 0"));
    assert(!feedback.read("51 1 4 2 0 2 62 81 140 0 3 0 21 3 0 1001 0 0 0 0 0 0 0 0 0 0 0 0 -1 0 0 0 0 0"));
    assert(!feedback.read("51 1 4 2 0 2 62 81 140 0 3 0 21 3 0 1000 1 700 80 1001 0 0 0 0 0 0 0 0 -1 0 0 0 0 0"));
    assert(feedback.read("52 1 4 2 0 3 62 81 140 0 3 0 0 0 1 480 0 0 0 375 0 0 0 0 0 0 0 0 -1 0 0 0 0 0"));
    Motion blade;
    blade.overlay=true;
    blade.accept(feedback);
    assert(blade.info.drawBlade && std::abs(blade.info.bladeFraction-.48f)<.001f);
    assert(std::abs(blade.info.staminaFraction-.375f)<.001f);
    blade.suspend();assert(!blade.info.drawBlade && blade.info.health==-1);
    Motion punch;
    punch.info.slot=0;
    VrFrame fists;
    fists.head=pose(0,0,0);
    fists.hand[0].grip=pose(-.22f,-.2f,-.3f);
    auto action=[&](){punch.update(fists,.012f,true);};
    action();fists.hand[0].trigger=fists.hand[0].squeeze=1;
    action();action();fists.head.p[0]=.12f;fists.head.q[1]=fists.head.q[3]=.70710678f;action();
    assert(!punch.punches[0].id);
    fists.hand[0].grip.p[2]-=.05f; action();action();
    fists.hand[0].grip.p[2]-=.05f; action();
    assert(punch.punches[0].id==1 && !punch.punches[1].id);
    fists.hand[0].grip.ok=false;action();fists.hand[0].grip.ok=true;action();
    assert(punch.punches[0].id==1);
    assert(!feedback.read("51 1 4 2 0 2 62 81"));
    char data[640];int n=m.encode(data,sizeof data,42,true,0,0,false,{0,0,-1});
    assert(n>0 && n<640);
    std::istringstream read(data);std::string value;int fields=0;
    while(read>>value) ++fields;
    assert(fields==47);
    assert(arsenalSector(0,0,7)==7);
    for(int count=14;count<=20;count++)for(int id=0;id<count;id++){
        float a=id*6.28318530718f/count;
        assert(arsenalSector(sinf(a),cosf(a),0,count)==id);
    }
    FILE* file=std::fopen("build/touch-packet.txt","wb");assert(file);
    std::fwrite(data,1,n,file);std::fclose(file);
    puts("PASS Touch: holsters, fists, handedness, support, blade, loss, feedback and radial menu");
}
