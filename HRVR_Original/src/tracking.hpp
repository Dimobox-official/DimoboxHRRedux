#pragma once
#include "vr.h"
#include <cmath>
#include <algorithm>
namespace tracking {
constexpr float deg=57.29577951308232f;
struct Vec { float x=0,y=0,z=0; };
inline Vec cross(Vec a, Vec b) {
    return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
// vrplay.inc vrQRot, using the original port's OpenXR coordinate convention.
inline Vec rotate(const VrPose& p, Vec v, bool inverse=false) {
    Vec q{p.q[0],p.q[1],p.q[2]};
    Vec t=cross(q,v), u=cross(q,t);
    float w=inverse?-p.q[3]:p.q[3];
    return {v.x+2*(t.x*w+u.x),v.y+2*(t.y*w+u.y),v.z+2*(t.z*w+u.z)};
}
struct Angles { float yaw,pitch,roll; };
inline Angles angles(const VrPose& p) {
    const Vec forward=rotate(p,{0,0,-1});
    const Vec right=rotate(p,{1,0,0}), up=rotate(p,{0,1,0});
    return {std::atan2(forward.x,-forward.z)*deg,
            std::asin(std::clamp(forward.y,-1.f,1.f))*deg,std::atan2(right.y,up.y)};
}
inline Vec unroll(Vec ray,float roll) {
    const float s=std::sin(roll),c=std::cos(roll);
    return {c*ray.x-s*ray.y,s*ray.x+c*ray.y,ray.z};
}
inline Vec relativePosition(const VrPose& from,const VrPose& to) {
    return rotate(from,{to.p[0]-from.p[0],to.p[1]-from.p[1],to.p[2]-from.p[2]},true);
}
constexpr float menuDistance=1.6f;
inline float menuHalfWidth(float aspect) { return std::min(.80f,.72f*aspect); }

// For each eye the shader transforms (tanX,tanY,1) into a ray in the
// menu's reference frame. The fourth components hold the eye offset as
// a fraction of the viewing distance. The near side of the panel is +Z.
struct MenuEye {
    float basis[3][4]{};
    bool active=false;
};
struct MenuPlane {
    VrPose anchor{};
    void update(bool visible,bool recenter,const VrPose& head) {
        if(!visible || !head.ok) anchor={};
        else if(!anchor.ok || recenter) anchor=head;
    }
    MenuEye forEye(const VrPose& eye) const {
        if(!anchor.ok || !eye.ok) return {};
        auto axis=[&](Vec v){ return rotate(anchor,rotate(eye,v),true); };
        const Vec x=axis({1,0,0}),y=axis({0,1,0}),forward=axis({0,0,-1});
        const Vec offset=relativePosition(anchor,eye);
        return {{{x.x,x.y,x.z,offset.x/menuDistance},
                 {y.x,y.y,y.z,offset.y/menuDistance},
                 {forward.x,forward.y,forward.z,offset.z/menuDistance}},true};
    }
};
// Intersect the Touch ray, including its tracked origin, with the same
// plane sampled by each eye. Gameplay still uses the current camera frame.
inline Vec pointerRay(const VrPose& reference,const VrPose& aim,bool menu,float roll) {
    Vec ray=rotate(reference,rotate(aim,{0,0,-1}),true);
    if(!menu) return unroll(ray,roll);
    if(ray.z>=-.001f) return {};
    Vec origin=relativePosition(reference,aim);
    const float t=(-menuDistance-origin.z)/ray.z;
    if(t<=0) return {};
    return {origin.x+t*ray.x,origin.y+t*ray.y,-menuDistance};
}
inline void marker(const VrPose& eye,const VrHand& hand,float out[4]) {
    out[0]=out[1]=out[2]=out[3]=0;
    if(!eye.ok || !hand.grip.ok) return;
    Vec pos=relativePosition(eye,hand.grip);
    if(pos.z>-.10f) return;
    out[0]=pos.x/-pos.z; out[1]=pos.y/-pos.z;
    out[2]=std::clamp(.015f/-pos.z,.010f,.050f);
    out[3]=std::clamp(std::max(hand.squeeze,hand.trigger),0.f,1.f);
}
inline bool project(Vec ray, float aspect,float vfov,bool menu,float &x,float &y) {
    if(ray.z>=-.001f || aspect<=0) return false;
    const float hx=menu?menuHalfWidth(aspect):aspect*std::tan(vfov/(2*deg));
    float u=.5f-.5f*ray.x/(hx*ray.z),v=.5f+.5f*ray.y*aspect/(hx*ray.z);
    if(!(u>=0&&u<=1&&v>=0&&v<=1)) return false;
    x=u;y=v;
    return true;
}
inline float separation(const VrFrame& f) {
    float sq=0;
    for(int k=0;k<3;++k) {
        float d=f.eye[0].p[k]-f.eye[1].p[k];
        sq+=d*d;
    }
    const float dist=std::sqrt(sq);
    return dist>=.04f && dist<=.09f ? dist/.064f : 1.f;
}
struct Turn {
    float lastYaw=0, yaw=0;
    bool latched=false;
    void reset(float rawYaw) { lastYaw=rawYaw; yaw=0; latched=false; }
    float advance(float rawYaw,float stick,bool smooth,float dt,float snap) {
        float delta=std::remainder(rawYaw-lastYaw,360.f);
        lastYaw=rawYaw;
        if(std::abs(stick)<.35f) latched=false;
        if(smooth) {
            float strength=std::clamp((std::abs(stick)-.2f)/.8f,0.f,1.f);
            delta+=std::copysign(strength*120.f*std::clamp(dt,0.f,.05f),stick);
        } else if(!latched && std::abs(stick)>.7f) {
            latched=true;
            delta+=std::copysign(snap,stick);
        }
        yaw=std::remainder(yaw+delta,360.f);
        return delta;
    }
};
inline bool button(float value,bool held) { return value>(held?.35f:.60f); }
} // namespace tracking
