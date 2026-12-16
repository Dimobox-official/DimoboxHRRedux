// Static HVM1 meshes and HVA1 skinning for local first-person view models.
#include "local_view.h"
#include <android/log.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace hr {
namespace {
constexpr unsigned maxBones = 128;
constexpr unsigned maxVerts = 160000;
constexpr size_t maxBytes = 64u*1024u*1024u;

bool fail(const char* code,const std::string& path){
    __android_log_print(ANDROID_LOG_ERROR,"ViewPack","%s %s",code,path.c_str());
    return false;
}

struct Reader {
    std::vector<uint8_t> bytes;
    size_t left = 0;
    Reader(const Archives& A, const std::string& path) {
        int fd=-1; uint64_t base=0, size=0;
        if(A.locate(path,fd,base,size) && size>0 && size<=maxBytes && A.read(path,bytes))
            left=bytes.size();
    }
    bool read(void* dst,size_t count){
        if(!count || count>left) return false;
        std::memcpy(dst,bytes.data()+bytes.size()-left,count);
        left-=count;
        return true;
    }
    bool magic(const char* signature){
        char b[4];
        return read(b,4) && std::memcmp(b,signature,4)==0;
    }
};

bool finite3(const float* v){
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}

const char* vs=R"(#version 300 es
layout(location=0) in vec3 point;
layout(location=1) in vec3 normal;
layout(location=2) in vec2 uv;
uniform vec4 uLens;
uniform vec4 uShift;
uniform mat3 uEyeToWorld;
out vec3 vNormal;
out vec3 vPosition;
out vec2 vUV;
void main(){
    // Source (+X forward, +Y left, +Z up) to eye space.
    vec3 p=vec3(-point.y,point.z,-point.x);
    vec3 n=vec3(-normal.y,normal.z,-normal.x);
    mat2 roll=mat2(uLens.z,uLens.w,-uLens.w,uLens.z);
    p.xy=roll*p.xy + uShift.xy + uShift.zw*(-p.z);
    n.xy=roll*n.xy;
    float depth=-p.z;
    // Near 0.6, far 256. The GPU clips any geometry passing behind the camera.
    gl_Position=vec4(p.xy*uLens.xy,1.0046985*depth-1.2028191,depth);
    // Lighting takes metres relative to the camera. hrLight adds uOrigin once.
    vNormal=uEyeToWorld*n;
    vPosition=uEyeToWorld*(p*0.0254);
    vUV=uv;
})";

std::string fragmentShader(){
    return std::string(R"(#version 300 es
precision highp float;
in vec3 vNormal;
in vec3 vPosition;
in vec2 vUV;
uniform sampler2D diffuseMap;
const float uHasN=1.0;
out vec4 color;
)") + HR_LIGHT_GLSL + R"(
void main(){
    vec4 texel=texture(diffuseMap,vUV);
    if(texel.a<0.5) discard;
    // HVM carries vertex normals and albedo, without a separate gloss map.
    gView=normalize(-vPosition);
    gSpecK=0.065;
    gSpecP=27.0;
    color=vec4(hrLight(texel.rgb,normalize(vNormal),vPosition),1.0);
})";
}
} // namespace

void LocalView::releaseMesh(){
    for(const auto& part:surfaces) if(part.texture) glDeleteTextures(1,&part.texture);
    surfaces.clear();
    verts.clear();
    bind.clear();
    clips.clear();
    pose.clear();
    previousPose.clear();
    bones=0;
    action.clear();
    elapsed=0;
}

bool LocalView::loadModel(const Archives& A,const std::string& path){
    static_assert(sizeof(Vertex)==32,"HVM1 layout");
    Reader reader(A,path);
    uint32_t count=0;
    if(!reader.magic("HVM1") || !reader.read(&count,4) || count==0 || count>64)
        return fail("HVM_HEADER",path);
    // Parse the entire file before changing the current GL resources.
    struct Pixels {uint32_t width,height; std::vector<uint8_t> data; int first,count;};
    std::vector<Pixels> images;
    std::vector<Vertex> vertices;
    for(uint32_t i=0;i<count;++i){
        uint32_t h[3];
        if(!reader.read(h,sizeof(h)) || !h[0] || h[0]%3!=0 || h[0]>maxVerts-vertices.size()
            || !h[1] || !h[2] || h[1]>4096 || h[2]>4096)
            return fail("HVM_SURFACE",path);
        const size_t bytes=size_t(h[1])*h[2]*4;
        if(bytes+sizeof(Vertex)*h[0]>reader.left) return fail("HVM_TRUNCATED",path);
        Pixels part{h[1],h[2],{},int(vertices.size()),int(h[0])};
        part.data.resize(bytes);
        vertices.resize(vertices.size()+h[0]);
        if(!reader.read(part.data.data(),bytes) ||
           !reader.read(vertices.data()+part.first,h[0]*sizeof(Vertex)))
            return fail("HVM_READ",path);
        images.push_back(std::move(part));
    }
    if(reader.left) return fail("HVM_TRAILING",path);
    for(const auto& v:vertices){
        if(!finite3(v.xyz) || !finite3(v.n) || !std::isfinite(v.uv[0]) || !std::isfinite(v.uv[1]))
            return fail("HVM_VERTEX",path);
    }
    if(!program){
        program=compileProgram(vs,fragmentShader().c_str());
        GLint linked=0;
        if(program) glGetProgramiv(program,GL_LINK_STATUS,&linked);
        if(!linked){
            if(program) glDeleteProgram(program);
            program=0;
            return fail("HVM_PROGRAM",path);
        }
        uLens=glGetUniformLocation(program,"uLens");
        uShift=glGetUniformLocation(program,"uShift");
        uEyeToWorld=glGetUniformLocation(program,"uEyeToWorld");
        lights.init(program);
        // New program sampler uniforms default to texture unit zero.
    }
    if(!vao) glGenVertexArrays(1,&vao);
    if(!vbo) glGenBuffers(1,&vbo);
    if(!vao || !vbo) return fail("HVM_BUFFER",path);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER,vbo);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),nullptr);
    glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(offsetof(Vertex,n)));
    glVertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(offsetof(Vertex,uv)));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER,0);
    std::vector<Surface> uploaded;
    glActiveTexture(GL_TEXTURE0);
    for(const auto& image:images){
        GLuint texture=0;
        glGenTextures(1,&texture);
        if(!texture){
            for(const auto& surface:uploaded) glDeleteTextures(1,&surface.texture);
            return fail("HVM_TEXTURE",path);
        }
        glBindTexture(GL_TEXTURE_2D,texture);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,image.width,image.height,0,GL_RGBA,GL_UNSIGNED_BYTE,image.data.data());
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
        uploaded.push_back({texture,image.first,image.count});
    }
    glBindTexture(GL_TEXTURE_2D,0);
    releaseMesh();
    verts.swap(vertices);
    surfaces.swap(uploaded);
    return true;
}

bool LocalView::loadMotion(const Archives& A,const std::string& path){
    static_assert(sizeof(Bind)==40,"HVA1 layout");
    Reader reader(A,path);
    uint32_t h[3];
    if(!reader.magic("HVA1") || !reader.read(h,sizeof(h)) || !h[0] || h[0]>maxBones ||
       !h[1] || h[1]!=verts.size() || h[1]>maxVerts || !h[2] || h[2]>32)
        return fail("HVA_HEADER",path);
    std::vector<Bind> skin(h[1]);
    if(!reader.read(skin.data(),skin.size()*sizeof(Bind))) return fail("HVA_BIND",path);
    for(const auto& p:skin){
        float sum=0;
        for(int i=0;i<3;++i){
            if(p.bone[i]>=h[0] || !(p.weight[i]>=0 && p.weight[i]<=1.001f)) return fail("HVA_BONE",path);
            sum+=p.weight[i];
        }
        if(!finite3(p.xyz) || !finite3(p.n) || std::abs(sum-1.f)>0.001f)
            return fail("HVA_WEIGHT",path);
    }
    std::map<std::string,Clip> tracks;
    for(unsigned i=0;i<h[2];++i){
        char label[16]; uint32_t frames; float fps;
        if(!reader.read(label,16) || label[15] || !*label || !reader.read(&frames,4) ||
           !frames || frames>2048 || !reader.read(&fps,4) || !(fps>0 && fps<=240) || tracks.count(label))
            return fail("HVA_CLIP",path);
        size_t size=size_t(frames)*h[0]*12;
        if(size*sizeof(float)>reader.left) return fail("HVA_TRUNCATED",path);
        Clip clip{int(frames),fps,{}};
        clip.matrices.resize(size);
        if(!reader.read(clip.matrices.data(),size*sizeof(float))) return fail("HVA_READ",path);
        for(float t:clip.matrices) if(!(std::abs(t)<100000.f)) return fail("HVA_TRANSFORM",path);
        tracks.emplace(label,std::move(clip));
    }
    if(reader.left || !tracks.count("idle")) return fail("HVA_LAYOUT",path);
    bind.swap(skin);
    clips.swap(tracks);
    bones=h[0];
    previousPose.clear();
    pose.clear();
    play("idle");
    return true;
}

void LocalView::play(const char* next){
    previousPose=pose;
    action=next && clips.count(next) ? next : "idle";
    actionRate=1.f;
    elapsed=0.f;
}

void LocalView::animate(){
    if(!bones || bind.size()!=verts.size() || !active()) return;
    auto it=clips.find(action);
    if(it==clips.end()) return;
    const float framesPerSec=it->second.fps;
    float frame=std::max(0.f,elapsed*framesPerSec*actionRate);
    if(action!="idle" && frame>=std::max(1,it->second.frames-1)){
        play("idle");
        it=clips.find(action);
        frame=0.f;
    }
    const auto& trackClip=it->second;
    if(action=="idle") frame=std::fmod(frame,float(std::max(1,trackClip.frames-1)));
    const int first=std::min(int(frame),trackClip.frames-1);
    const int second=std::min(first+1,trackClip.frames-1);
    const float t=frame-first;
    pose.resize(bones*12);
    const float* a=trackClip.matrices.data()+pose.size()*first;
    const float* b=trackClip.matrices.data()+pose.size()*second;
    float mix=previousPose.size()==pose.size()?std::clamp(elapsed/(action=="idle"?.09f:.032f),0.f,1.f):1.f;
    mix=mix*mix*(3.f-2.f*mix);
    for(size_t j=0;j<pose.size();++j){
        const float v=a[j]+(b[j]-a[j])*t;
        pose[j]=mix>=1.f?v:previousPose[j]+(v-previousPose[j])*mix;
    }
    for(size_t i=0;i<bind.size();++i){
        const auto& src=bind[i];
        auto& dst=verts[i];
        const float* p=src.xyz;
        const float* n=src.n;
        for(int row=0;row<3;++row){
            float x=0,y=0;
            for(int j=0;j<3;++j){
                const float weight=src.weight[j];
                if(weight==0) continue;
                const float* m=pose.data()+src.bone[j]*12+4*row;
                x+=weight*(m[0]*p[0]+m[1]*p[1]+m[2]*p[2]+m[3]);
                y+=weight*(m[0]*n[0]+m[1]*n[1]+m[2]*n[2]);
            }
            dst.xyz[row]=x;
            dst.n[row]=y;
        }
    }
}

void LocalView::draw(float aspect,float fov,const Level* level,const float* eye,const float* fwd){
    if(!active() || !program || !vao || verts.empty() || !(aspect>0)) return;
    animate();
    const float sway=1.f;
    const float stride=sway*std::clamp(motion,0.f,1.f);
    const float side=std::sin(phase-.22f)*stride;
    const float bounce=std::cos(2.f*phase)*stride;
    const float roll=side*.013f+std::clamp(lagX,-.12f,.12f)*sway*.12f;
    const float bobX=side*.25f;
    const float bobY=-.16f*bounce+.034f*sway*std::sin(clock*1.95f);
    const float aimX=std::clamp(lagX,-.15f,.15f)*sway*.24f;
    const float aimY=-std::clamp(lagY,-.15f,.15f)*sway*.21f + .006f*kick;
    const float vertical=44.f+std::clamp((fov-68.f)*.11f,-3.f,4.f);
    const float tangent=std::max(std::tan(vertical*.00872664626f),.56f/aspect);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glClear(GL_DEPTH_BUFFER_BIT);
    glUseProgram(program);
    glUniform4f(uLens,1.f/(tangent*aspect),1.f/tangent,std::cos(roll),std::sin(roll));
    glUniform4f(uShift,bobX,bobY,aimX,aimY);
    // Columns are the world-space right, up and backward camera axes.
    const float horizontal=std::sqrt(fwd[0]*fwd[0]+fwd[1]*fwd[1]);
    const float rx=horizontal>1e-6f?fwd[1]/horizontal:0.f;
    const float ry=horizontal>1e-6f?-fwd[0]/horizontal:-1.f;
    const float basis[9]={rx,ry,0.f,
                          ry*fwd[2],-rx*fwd[2],rx*fwd[1]-ry*fwd[0],
                          -fwd[0],-fwd[1],-fwd[2]};
    glUniformMatrix3fv(uEyeToWorld,1,GL_FALSE,basis);
    if(level){
        const float center[3]={eye[0]+.4f*fwd[0],eye[1]+.4f*fwd[1],eye[2]+.4f*fwd[2]};
        // Keep the hands readable in low light. The port's built-in first-person
        // meshes also use a cool fill. Fade it out as ambient light increases.
        const auto* am=level->areaLight().ambient;
        const float fill=.155f*std::clamp(1.f-1.6f*std::max({am[0],am[1],am[2]}),0.f,1.f);
        level->applyArea(lights,eye,fill);
        level->applyLightsAt(lights,center,1.2f);
    }else{
        const float noLights[16]={};
        glUniform1f(lights.shOn,0.f);
        glUniform1f(lights.lit,0.f);
        glUniform4fv(lights.fl0,4,noLights);
    }
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER,vbo);
    glBufferData(GL_ARRAY_BUFFER,verts.size()*sizeof(Vertex),verts.data(),GL_STREAM_DRAW);
    glActiveTexture(GL_TEXTURE0);
    for(const auto& part:surfaces){
        glBindTexture(GL_TEXTURE_2D,part.texture);
        glDrawArrays(GL_TRIANGLES,part.first,part.count);
    }
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER,0);
    glBindTexture(GL_TEXTURE_2D,0);
    glDepthFunc(GL_LESS);
}
static bool readSound(const Archives& A,const std::string& path, Pcm& out) {
    std::vector<uint8_t> v;
    int fd=-1; uint64_t base=0, size=0;
    if (!A.locate(path,fd,base,size) || size<44 || size>8*1024*1024 ||
        !A.read(path,v) || memcmp(v.data(),"RIFF",4) ||
        memcmp(v.data()+8,"WAVE",4)) return false;
    auto word=[&](size_t p){return unsigned(v[p])+(unsigned(v[p+1])<<8);};
    auto dword=[&](size_t p){return word(p)+(word(p+2)<<16);};
    unsigned bits=0,ch=0,rate=0;
    for (size_t i=12;i+8<=v.size();) {
        size_t len=dword(i+4),start=i+8;
        if (len>v.size()-start) return false;
        if (!memcmp(v.data()+i,"fmt ",4) && len>=16) {
            if (word(start)!=1) return false;
            ch=word(start+2); rate=dword(start+4); bits=word(start+14);
        }
        if (!memcmp(v.data()+i,"data",4)) {
            if ((ch!=1&&ch!=2) || rate<8000 || rate>192000 ||
                (bits!=8&&bits!=16) || len==0 || len%(ch*bits/8)) return false;
            out.ch=ch; out.rate=rate; out.s.resize(len/(bits/8));
            if (bits==16) memcpy(out.s.data(),v.data()+start,len);
            else for (size_t j=0;j<len;++j) out.s[j]=(int(v[start+j])-128)*256;
            return true;
        }
        i=start+len+(len%2);
    }
    return false;
}

void LocalView::cue(Mixer* mixer, const Pcm& sample) {
    if (!mixer || !sample.frames()) return;
    if (voices[ring]>0) mixer->stopVoice(voices[ring],0.f);
    voices[ring] = mixer->play(&sample,.72f);
    ring=(ring+1)%8;
}
void LocalView::trigger(Mixer* mixer) {
    if (!active()) return;
    kick=1;
    play("fire");
    cue(mixer,fireSound);
}
float LocalView::reloadLength() const {
    const auto it=clips.find("reload");
    return it!=clips.end()?(it->second.frames-1)/it->second.fps:0.f;
}
void LocalView::reload(Mixer* mixer,float seconds) {
    if (!active()) return;
    const float duration=reloadLength();
    play(duration>0?"reload":"draw");
    if(duration>0 && seconds>.01f)actionRate=duration/seconds;
    cue(mixer,reloadSound);
}
void LocalView::cancelReload(Mixer* mixer) {
    if(action!="reload")return;
    play("idle");silence(mixer);
}
void LocalView::silence(Mixer* mixer) {
    // Voice pointers are borrowed by the mixer. Stop them synchronously before
    // freeing PCM buffers even when switching directly from one item to another.
    for (auto& v:voices) { if (v>0 && mixer) mixer->stopVoice(v,0.f); v=0; }
}
void LocalView::deselect(Mixer* mixer) {
    silence(mixer);
    ring=0; selected.clear(); fireSound={}; reloadSound={};
    releaseMesh();
    track=false; motion=phase=kick=clock=lagX=lagY=0;
}
void LocalView::close(Mixer* mixer) {
    deselect(mixer);
    if (vao) glDeleteVertexArrays(1,&vao);
    if (vbo) glDeleteBuffers(1,&vbo);
    if (program) glDeleteProgram(program);
    program=vao=vbo=0;
}
void LocalView::select(const Archives& A,const std::string& id,Mixer* mixer) {
    // Keep shader and streaming buffer across selections to avoid recompiling
    // the lighting program during an in-game switch.
    deselect(mixer);
    selected=id;
    if (id.empty() || id.size()>32 || id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_")!=std::string::npos) return;
    const auto base="data/local/hl2/"+id;
    if (!A.has(base+".hvm") || !loadModel(A,base+".hvm")) return;
    const bool animated=A.has(base+".hva") && loadMotion(A,base+".hva");
    if (animated) play("draw");
    readSound(A,base+"_fire.wav",fireSound);
    readSound(A,base+"_reload.wav",reloadSound);
    __android_log_print(ANDROID_LOG_INFO,"HRMobile","avatar: %s vertices=%zu bones=%u motion=%d cues=%d/%d",
        id.c_str(),verts.size(),bones,int(animated),int(fireSound.frames()>0),int(reloadSound.frames()>0));
}
void LocalView::tick(const Archives& A,const std::string& id,Mixer* mixer,float dt,const float* fwd,float velocity) {
    if (id!=selected) select(A,id,mixer);
    if (!active()) return;
    clock+=dt; elapsed+=dt;
    kick=std::max(0.f,kick-dt*6);
    float yaw=atan2f(fwd[1],fwd[0]),pitch=asinf(std::clamp(fwd[2],-1.f,1.f));
    if (track) {
        float decay=expf(-dt*9.f);
        lagX=std::clamp(lagX*decay+std::remainder(yaw-previousYaw,6.2831853f),-.22f,.22f);
        lagY=std::clamp(lagY*decay+pitch-previousPitch,-.22f,.22f);
    }
    track=true; previousYaw=yaw; previousPitch=pitch;
    motion+=(std::min(velocity/6.f,1.f)-motion)*(1.f-expf(-dt*7));
    phase+=dt*(5+7*motion);
}
} // namespace hr
