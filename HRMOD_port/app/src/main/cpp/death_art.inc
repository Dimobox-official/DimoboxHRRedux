// HUD timeline overlays. All artwork comes from the user's mounted game files.
#pragma once
#include "level.h"
#include "hud_image.h"

bool decodeTga(const std::vector<uint8_t>&, std::vector<uint8_t>&, int&, int&);

struct DeathArt {
    // The four shared layers are owned by Game and may change between levels.
    void death(const Archives& A,int W,int H,float t,const GLuint* layers=nullptr) {
        if (W<=0 || H<=0 || t<0 || !init()) return;
        glActiveTexture(GL_TEXTURE0);
        if (!deathReady) {
            deathReady=true;
            retina[0]=load(A,"data/textures/animatix/hud/hud_retina_1.dds");
            retina[1]=load(A,"data/textures/animatix/hud/hud_retina_2.dds");
            for (int i=0;i<4;i++) if (!layers || !layers[i])
                own[i]=load(A,"data/textures/animatix/hud/hud_blood"+std::to_string(i+1)+".dds");
        }
        begin(0,t,0,0,1,1);
        bind(0,retina[0]); bind(1,retina[1]);
        for (int i=0;i<4;i++) bind(2+i,layers && layers[i] ? layers[i] : own[i]);
        end();
    }
    void save(const Archives& A,int W,int H,float t) {
        if (W<=0 || H<=0 || t<0 || t>=1.8f || !init()) return;
        glActiveTexture(GL_TEXTURE0);
        if (!saveReady) {
            saveReady=true;
            icon[0]=load(A,"data/textures/ui/misc/saving_icon_main.tga",true);
            icon[1]=load(A,"data/textures/ui/misc/saving_icon_rotor.tga",true);
        }
        float h=std::min(H,W)*0.10f, w=h*237.f/247.f;
        begin(icon[0]&&icon[1]?1:2,t,0.965f-w/W,0.955f-h/H,w/W,h/H);
        bind(0,icon[0]); bind(1,icon[1]);
        for (int i=2;i<6;i++) bind(i,0);
        end();
    }
    void destroy() {
        glDeleteTextures(2,retina); glDeleteTextures(4,own); glDeleteTextures(2,icon);
        if (blank) glDeleteTextures(1,&blank);
        if (vao) glDeleteVertexArrays(1,&vao);
        if (prog) glDeleteProgram(prog);
        *this=DeathArt{};
    }
private:
    GLuint prog=0,vao=0,blank=0,retina[2]{},own[4]{},icon[2]{};
    GLint mode=-1,time=-1,rect=-1;
    bool tried=false,deathReady=false,saveReady=false;

    static GLuint upload(int w,int h,const uint8_t* rgba) {
        GLuint tex=0;
        glGenTextures(1,&tex); glBindTexture(GL_TEXTURE_2D,tex);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,rgba);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        return tex;
    }
    static GLuint load(const Archives& A,const std::string& path,bool tga=false) {
        Image img; std::vector<uint8_t> d;
        if (!A.read(path,d)) return 0;
        if (tga) {
            if (!decodeTga(d,img.rgba,img.w,img.h)) return 0;
        } else {
            if (!decodeDDS(d,img,1024)) return 0;
            limitHudImage(img);
        }
        return upload(img.w,img.h,img.rgba.data());
    }
    bool init() {
        if (tried) return prog!=0;
        tried=true;
        const char* vs=R"(#version 300 es
uniform vec4 uRect;
out vec2 uv;
void main(){
    vec2 p=vec2(float(gl_VertexID&1),float(gl_VertexID>>1));
    uv=vec2(p.x,1.0-p.y);
    gl_Position=vec4((uRect.xy+uRect.zw*p)*2.0-1.0,0.0,1.0);
})";
        const char* fs=R"(#version 300 es
precision highp float;
uniform sampler2D s0,s1,s2,s3,s4,s5;
uniform float t;
uniform int mode;
in vec2 uv; out vec4 color;
void main(){
    vec2 p=uv-0.5;
    if (mode!=0) {
        // saving.aix: one rotation per second, opacity 0.5 -> 0.8 -> 0.5.
        float a=t*6.2831853;
        vec2 q=mat2(cos(a),sin(a),-sin(a),cos(a))*p;
        float rotor=texture(s1,q+0.5).a;
        float mask=texture(s0,uv).a;
        if (mode==2) {
            rotor=(1.0-smoothstep(0.048,0.066,abs(length(q)-0.37)))*smoothstep(-0.2,0.1,q.x);
            mask=0.25*(1.0-smoothstep(0.024,0.048,abs(length(q)-0.37)));
        }
        float fade=smoothstep(0.0,0.12,t)*(1.0-smoothstep(1.38,1.8,t));
        color=vec4(mix(vec3(0.28,1.0,0.57),vec3(0.78,1.0,0.85),rotor),
                   max(mask,rotor)*fade*(0.65-0.15*cos(a)));
        return;
    }
    // death.aix: retina over 0.5s, then four staggered 0.2s reveals.
    float eye=max(texture(s0,uv).a,texture(s1,uv).a)*smoothstep(0.0,0.5,t);
    vec4 m=vec4(texture(s2,uv).a,texture(s3,uv).a,texture(s4,uv).a,texture(s5,uv).a);
    vec4 onset=vec4(0.1,0.2,0.3,0.4);
    m*=smoothstep(onset,onset+0.2,vec4(t));
    float layer=1.0-(1.0-m.x)*(1.0-m.y)*(1.0-m.z)*(1.0-m.w);
    float edge=smoothstep(0.12,0.61,length(p));
    float beat=exp(-1.35*t)*(0.5+0.5*cos(8.7*t));
    float pulse=0.035*beat+0.004*sin(2.0944*gl_FragCoord.y);
    vec3 base=mix(vec3(0.046,0.009,0.024),vec3(0.23,0.013,0.043),edge);
    base+=vec3(0.53,0.047,0.073)*(0.72*layer+0.42*eye+pulse)*(0.15+0.85*edge);
    base*=1.0-0.58*smoothstep(0.48,0.7,length(p));
    float opacity=0.72+0.14*edge+0.09*layer;
    color=vec4(base,opacity*smoothstep(0.0,0.46,t));
})";
        prog=compileProgram(vs,fs);
        if (!prog) return false;
        GLint linked=0;
        glGetProgramiv(prog,GL_LINK_STATUS,&linked);
        if (!linked) { glDeleteProgram(prog); prog=0; return false; }
        glGenVertexArrays(1,&vao);
        glActiveTexture(GL_TEXTURE0);
        const uint8_t empty[4]={};
        blank=upload(1,1,empty);
        glUseProgram(prog);
        for (int i=0;i<6;i++)
            glUniform1i(glGetUniformLocation(prog,("s"+std::to_string(i)).c_str()),i);
        mode=glGetUniformLocation(prog,"mode");
        time=glGetUniformLocation(prog,"t");
        rect=glGetUniformLocation(prog,"uRect");
        return true;
    }
    void begin(int effect,float age,float x,float y,float w,float h) const {
        glUseProgram(prog); glBindVertexArray(vao);
        glUniform1i(mode,effect); glUniform1f(time,age); glUniform4f(rect,x,y,w,h);
        glDisable(GL_DEPTH_TEST); glDepthMask(GL_FALSE);
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    }
    void bind(int i,GLuint tex) const {
        glActiveTexture(GL_TEXTURE0+i); glBindTexture(GL_TEXTURE_2D,tex?tex:blank);
    }
    static void end() {
        glDrawArrays(GL_TRIANGLE_STRIP,0,4);
        for (int i=5;i>=0;i--) {
            glActiveTexture(GL_TEXTURE0+i); glBindTexture(GL_TEXTURE_2D,0);
        }
        glBindVertexArray(0); glDisable(GL_BLEND); glDepthMask(GL_TRUE); glEnable(GL_DEPTH_TEST);
    }
};
