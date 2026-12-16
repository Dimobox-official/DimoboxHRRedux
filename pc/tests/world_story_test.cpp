// Standalone CPU test. Build with world.cpp and collision.cpp, no game data or GL context.
#include "level.h"
#include "world.h"
#include <cassert>
#include <cstdio>

extern "C" int __android_log_print(int, const char*, const char*, ...) { return 0; }
void Level::moveInstance(int, const float*) { assert(false); }
void Level::unmerge(int) { assert(false); }
void Level::playWagon(int, const std::string&) { assert(false); }
void Level::stepWagons(float) { assert(false); }

int main() {
    World w;
    Level level;
    w.lvl = &level;
    float eye[3] = {}, dir[3] = {1,0,0};
    auto tick = [&]() { w.update(.125f,eye,eye,dir); };
    int messages = 0;
    w.storyCall = [&](const Ent&) { ++messages; };
    Ent msg{};
    msg.name = "ordinary";
    msg.story = true;
    msg.storyText = "text";
    msg.storyOnce = false;
    auto ordinary = w.add(msg);
    Ent checkpoint{};
    checkpoint.hintId = 12;
    int cp = w.add(checkpoint);
    w.call(cp,"SetCurrentHint()");
    assert(w.currentHint == cp && messages == 0);
    w.call(cp,"PassHint()");
    assert(w.currentHint == -1);

    // Non-repeating events on cone entry, regardless of how long the camera looks at it.
    msg.name = "target";
    msg.storyLook = true;
    msg.m[12] = 8.f;
    msg.ev["OnAppear"] = {{"ordinary","Activate()"}};
    msg.ev["OnDissappear"] = {{"ordinary","Activate()"}};
    int target = w.add(msg);
    w.lookHints.push_back({target,1.5f,10.f,.9f,.5f,false,true,false,false});
    float m[16] = {1,0,0,0,0,1,0,0,0,0,1,0,4,0,0,1};
    float mn[3] = {-.1f,-1,-1}, mx[3] = {.1f,1,1};
    int wall = level.col.addBox(m,mn,mx);
    tick();
    assert(w.currentLook == -1 && messages == 0);
    level.col.enableBox(wall,false);
    tick();
    assert(w.currentLook == target && messages == 1);
    float shown = w.lookSince;
    for (int i=0; i<128; ++i) tick();
    assert(w.lookSince == shown && messages == 1);
    dir[0] = -1;
    tick();
    assert(messages == 2);
    eye[0] = -3;
    tick();
    assert(w.currentLook == -1);
    eye[0] = 0;
    dir[0] = 1;
    w.ents[target].storyOnce = true;
    tick();
    assert(w.currentLook == target && w.lookSince > shown && messages == 3);
    eye[0] = 8;
    tick();
    assert(w.currentLook == -1 && messages == 4);
    eye[0] = 0;
    tick();
    assert(w.currentLook == -1 && messages == 4);
    w.call(ordinary,"Activate()");
    assert(messages == 5);
    w.clear();
    assert(w.currentLook == -1 && w.currentHint == -1 && w.lookHints.empty());
    std::puts("world story: checkpoint, occlusion, cone, 128 frames, re-entry and one-shot passed");
}
