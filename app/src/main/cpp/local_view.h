// Optional local HVM1/HVA1 view models. Ported from the OneShot viewpack.
#pragma once
#include "audio.h"
#include "level.h"
#include <GLES3/gl32.h>
#include <map>
#include <string>
#include <vector>

namespace hr {
class LocalView {
    struct Vertex { float xyz[3], n[3], uv[2]; };
    struct Bind { float xyz[3], n[3]; uint8_t bone[4]; float weight[3]; };
    struct Clip { int frames; float fps; std::vector<float> matrices; };
    struct Surface { GLuint texture; int first, count; };
    std::vector<Surface> surfaces;
    std::vector<Vertex> verts;
    std::vector<Bind> bind;
    std::map<std::string,Clip> clips;
    std::vector<float> pose, previousPose;
    std::string action;
    GLuint program=0, vao=0, vbo=0;
    GLint uLens=-1, uShift=-1, uEyeToWorld=-1;
    LightUniforms lights;
    unsigned bones=0;
    float clock=0, elapsed=0, previousYaw=0, previousPitch=0, lagX=0,lagY=0;
    float motion=0,phase=0,kick=0,actionRate=1;
    bool track=false;
    void releaseMesh();
    bool loadModel(const Archives&,const std::string&);
    bool loadMotion(const Archives&,const std::string&);
    void animate();
    void play(const char* next);
    std::string selected;
    Pcm fireSound, reloadSound;
    int voices[8]{}, ring=0;
    void cue(Mixer* mixer, const Pcm& sample);
    void select(const Archives& A,const std::string& id,Mixer* mixer);
public:
    bool active() const { return !surfaces.empty(); }
    bool soundReady() const { return fireSound.frames()>0; }
    void deselect(Mixer*);
    void close(Mixer*);
    void trigger(Mixer*);
    float reloadLength() const;
    void reload(Mixer*,float seconds);
    void cancelReload(Mixer*);
    void silence(Mixer*);
    void tick(const Archives& A,const std::string& id,Mixer* mixer,float dt,const float* fwd,float velocity);
    void draw(float aspect,float fov,const Level* level,const float* eye,const float* fwd);
};
}
