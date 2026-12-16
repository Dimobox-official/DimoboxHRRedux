// Standalone collision regression. Link collision.cpp without a renderer or game data.
#include "collision.h"
#include <cassert>
#include <cmath>
#include <cstdio>

int main() {
    Collision c;
    float m[16]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    float floorMin[]={-12,-12,-1},floorMax[]={12,12,0};
    int floor=c.addBox(m,floorMin,floorMax);
    float mn[]={-.65f,-.5f,0},mx[]={.65f,.5f,.8f};
    CargoShape box;
    assert(!box.init("data/items/box_wall.rhm",mn,mx));
    assert(!box.init("data/items/cable_01_a.rhm",mn,mx));
    assert(box.init("data/junk/cardboard_box_02_a.rhm",mn,mx));
    m[14]=.8f;
    int top=box.addTo(c,m,mn,mx);
    m[14]=0;
    int base=box.addTo(c,m,mn,mx);
    float z,n; int support=-1;
    assert(c.groundBelow(0,0,1.8f,-.1f,z,n,top,&support) && support==base && fabsf(z-.8f)<.001f);
    assert(c.groundBelow(0,0,.9f,-.1f,z,n,base,&support) && support==floor && fabsf(z)<.001f);
    float origin[]={0,0,3},down[]={0,0,-1},t;
    assert(c.raycast(origin,down,4,t) && c.lastBox==top);
    const float stop[]={0,0}, forward[]={1,0};
    for(float dt:{1.f/30,1.f/60,1.f/90}) {
        Player p; p.pos[2]=2.2f;
        for(int i=0;i<100;i++) p.update(c,dt,stop,true,false);
        assert(p.onGround && fabsf(p.pos[2]-1.6f)<.001f);
        p.update(c,dt,stop,true,true);
        assert(!p.onGround && p.vel[2]>0);
        for(int i=0;i<90;i++) p.update(c,dt,stop,true,false);
        assert(p.onGround && fabsf(p.pos[2]-1.6f)<.001f);
        Player side;side.pos[0]=-2;side.onGround=true;
        for(int i=0;i<60;i++) side.update(c,dt,forward,true,false);
        assert(side.pos[0]<-.89f && side.pos[2]<.1f);
    }
    c.enableBox(top,false);
    Player jumper;jumper.pos[0]=-1.45f;jumper.onGround=true;
    const float approach[]={.52f,0};
    for(int i=0;i<90;i++) jumper.update(c,1.f/60,i<13?approach:stop,true,i==6);
    assert(jumper.onGround && fabsf(jumper.pos[2]-.8f)<.001f);
    unsigned version=c.boxRevision(base);
    c.enableBox(base,false);
    assert(c.boxRevision(base)!=version);
    for(int i=0;i<60;i++) jumper.update(c,1.f/60,stop,true,false);
    assert(jumper.onGround && fabsf(jumper.pos[2])<.001f);
    CargoShape drum;
    float lo[]={-.4f,-.4f,-.7f},hi[]={.4f,.4f,.7f};
    assert(drum.init("items/barrel_01_c.rhm",lo,hi) && drum.axis==2);
    m[14]=.7f;
    int id=drum.addTo(c,m,lo,hi);
    assert(c.boxShaped(id));
    assert(c.groundBelow(0,0,3,-.1f,z,n) && fabsf(z-1.4f)<.001f);
    assert(c.groundBelow(.39f,.39f,3,-.1f,z,n) && fabsf(z)<.001f);
    float tipped[16]={0,0,1,0,1,0,0,0,0,1,0,0,1,0,.4f,1};
    c.setBox(id,tipped);
    assert(c.groundBelow(1,0,3,-.1f,z,n) && fabsf(z-.8f)<.001f);
    float R[]={0,0,1,1,0,0,0,1,0},v[]={3,0,0},w[]={0,0,0};
    assert(fabsf(drum.halfHeight(R)-.4f)<.001f);
    assert(drum.roll(R,v,w,1.f/60) && v[0]>1 && w[1]>0 && fabsf(v[0]-.4f*w[1])<.001f);
    float firstSpeed=v[0];
    for(int i=0;i<60;i++) assert(drum.roll(R,v,w,1.f/60));
    assert(v[0]>0 && v[0]<firstSpeed);
    puts("cargo OK: side contact, jump on/off, stack, lost support, round end caps, roll and friction");
}
