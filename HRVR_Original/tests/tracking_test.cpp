#include "tracking.hpp"
#include <cassert>
#include <cstdio>
using namespace tracking;
bool near(float a,float b) {return std::abs(a-b)<.0001f;}
int main() {
    VrFrame f;
    f.head.ok=true;
    f.head.p[1]=1.7f;
    VrPose aim=f.head;
    aim.p[0]=.32f;aim.p[2]=-.3f;
    float x=0,y=0;
    assert(project(pointerRay(f.head,aim,true,0),1.6f,95,true,x,y));
    assert(near(x,.625f) && near(y,.5f));
    assert(project(pointerRay(f.head,aim,false,0),1.6f,95,false,x,y));
    assert(near(x,.5f) && near(y,.5f));
    MenuPlane menu;
    menu.update(true,false,f.head);
    VrPose turned=f.head;
    turned.q[1]=-std::sqrt(.5f);
    turned.q[3]=std::sqrt(.5f);
    turned.p[0]+=.16f;
    menu.update(true,false,turned);
    const auto moved=menu.forEye(turned);
    assert(moved.active && near(moved.basis[2][0],1) && near(moved.basis[2][2],0));
    assert(near(moved.basis[0][3],.1f));
    // Looking ninety degrees to the right does not move the panel or
    // change the hit point of a controller held still in the room.
    assert(project(pointerRay(menu.anchor,aim,true,0),1.6f,95,true,x,y));
    assert(near(x,.625f) && near(y,.5f));
    assert(!project(pointerRay(menu.anchor,turned,true,0),1.6f,95,true,x,y));
    menu.update(true,true,turned);
    assert(project(pointerRay(menu.anchor,turned,true,0),1.6f,95,true,x,y));
    assert(near(x,.5f) && near(y,.5f));
    assert(near(menu.forEye(turned).basis[2][2],-1));
    menu.update(false,false,turned);
    assert(!menu.forEye(turned).active);
    menu.update(true,false,f.head);
    assert(near(menu.forEye(f.head).basis[2][2],-1));
    menu.update(true,false,VrPose{});
    assert(!menu.anchor.ok);
    menu.update(true,false,turned);
    assert(!menu.forEye(VrPose{}).active);
    assert(near(menu.forEye(turned).basis[2][2],-1));
    f.head.q[1]=aim.q[1]=-std::sqrt(.5f);
    f.head.q[3]=aim.q[3]=std::sqrt(.5f);
    assert(near(angles(f.head).yaw,90));
    auto same=pointerRay(f.head,aim,false,0);
    assert(near(same.z,-1) && near(same.x,0));
    assert(!project({0,0,1},1.6f,95,true,x,y));
    assert(button(.7f,false)&&button(.45f,true)&&!button(.34f,true)&&!button(.55f,false));
    f.eye[0].ok=f.eye[1].ok=true;
    f.eye[0].p[0]=-.032f;f.eye[1].p[0]=.032f;
    assert(near(separation(f),1.f));
    VrHand left;left.grip.ok=true;left.grip.p[2]=-.5f;left.grip.p[0]=-.2f;
    float a[4]{},b[4]{};
    marker(f.eye[0],left,a);marker(f.eye[1],left,b);
    assert(near(a[0]-b[0],.128f)&&a[2]>0&&b[2]>0);
    left.grip.ok=false;marker(f.eye[0],left,a);assert(!a[2]);
    Turn turn;
    turn.reset(179);assert(near(turn.advance(-179,0,false,.01f,30),2));
    assert(near(turn.advance(-179,1,false,.01f,30),30));
    assert(near(turn.advance(-179,1,false,.01f,30),0));
    turn.advance(-179,0,false,.01f,30);
    assert(near(turn.advance(-179,-1,false,.01f,30),-30));
    assert(near(turn.advance(-179,1,true,1,30),6));
    puts("PASS Touch ray origin, menu anchoring, recentering, tracking loss, relative yaw, thresholds, per-eye grip, IPD and turns");
}
