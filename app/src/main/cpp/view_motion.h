// Dimobox. Walking, stair compensation and a continuous damped landing spring.
// Distances in metres, angles in radians. No renderer or wall clock dependency.
#pragma once
#include <algorithm>
#include <cmath>

struct ViewMotion {
    float phase = 0, amp = 0, roll = 0, stairs = 0, drop = 0, velocity = 0;
    float side = 0, height = 0, pitch = 0, clock = 0;
    float lastSpeed = 0, inertia = 0;
    static float clamp(float x, float lo, float hi) { return std::max(lo, std::min(hi, x)); }
    static float follow(float from, float to, float hz, float dt) {
        return from + (to - from) * (1.f - std::exp(-hz * dt));
    }
    void land(float force, bool clip) {
        // The full-body landing clip already drives the head on large drops.
        if (!clip) velocity = std::min(velocity, -0.75f - 3.2f*clamp(force,0,1));
    }
    bool advance(float dt, float distance, float dz, float strafe, bool ground, bool airBefore, bool dash) {
        if (dt <= 0) return false;
        constexpr float pi = 3.14159265f;
        clock = std::fmod(clock + dt, 6.2831853f);
        const bool moving = ground && !airBefore && !dash && distance <= 14*dt;
        const float speed = moving ? distance / dt : 0;
        // Two contacts per cycle. Swept distance prevents footsteps against a wall.
        const float stride = clamp(1.32f + 0.077f * speed, 1.32f, 2.26f);
        const float old = phase;
        phase += speed < 0.5f ? 0.f : distance * pi / stride;
        const bool step = int(phase/pi) != int(old/pi);
        phase = std::fmod(phase, 2*pi);
        const float target = clamp((speed-0.42f)/9.65f,0,1);
        amp = follow(amp,target,target>amp ? 10.f : 14.f,dt);
        const float lean = moving && speed > 0.5f ? clamp(-strafe/7.f,-1.f,1.f)*0.024f : 0.f;
        roll = follow(roll,lean,9.f,dt);
        // Keep contact with the stairs visually continuous without moving the collision capsule.
        if (ground && !airBefore && std::abs(dz) <= .57f) stairs -= dz;
        stairs = clamp(stairs*std::exp(-14.f*dt),-.29f,.075f);
        // Exact solution of x'' + 20 x' + 200 x = 0, stable even on a slow frame.
        const float u = velocity + 10.f*drop, c = std::cos(10.f*dt), s = std::sin(10.f*dt);
        const float decay = std::exp(-10.f*dt);
        velocity = (velocity*c - (u+10.f*drop)*s)*decay;
        drop = (drop*c + u*.1f*s)*decay;
        inertia = clamp((inertia + (lastSpeed-speed)*.00065f)*std::exp(-9.f*dt),-.009f,.009f);
        lastSpeed = speed;
        const float vertical = -std::cos(phase*2.f) - .16f*std::sin(phase*4.f);
        height = .019f * amp * vertical + stairs + drop;
        side = std::sin(phase-.28f) * .014f * amp;
        pitch = .0019f*amp*std::sin(phase*2.f) + .065f*drop + inertia;
        return step;
    }
};
