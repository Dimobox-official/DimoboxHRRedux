// Dimobox. Curved display, including perspective-correct pointer coordinates.
#pragma once
#include "terminal_mesh.h"
struct TerminalSurface {
    TerminalMesh mesh;
    GLuint fbo=0, texture=0, vao=0, vbo=0, program=0;
    int width=0, height=0;
    bool failed=false, mapped=false;
    float transform[16]{}, openedAt=0, clickedAt=-10, selectionAt=-10;
    int lastSelection=0;
    void release() {
        if (program) glDeleteProgram(program);
        if (fbo) glDeleteFramebuffers(1,&fbo);
        if (texture) glDeleteTextures(1,&texture);
        if (vbo) glDeleteBuffers(1,&vbo);
        if (vao) glDeleteVertexArrays(1,&vao);
        *this=TerminalSurface{};
    }
    bool prepare(const Archives& archives, bool compact) {
        if (failed || program) return !failed;
        if (!mesh.load(archives) || mesh.triangles.empty()) { failed=true; return false; }
        static const char* vs=R"(#version 300 es
layout(location=0) in vec3 position;
layout(location=1) in vec2 uv;
uniform mat4 matrix;
out vec2 v;
void main(){
    gl_Position=matrix*vec4(position,1.);
    v=vec2(uv.x,1.-uv.y);
})";
        static const char* fs=R"(#version 300 es
precision highp float;
in vec2 v;
uniform sampler2D frame;
uniform vec3 anim;
out vec4 color;
void main(){
    vec2 sampleUV=v;
    float wave=exp(-abs(v.y-fract(anim.x*.29))*25.);
    sampleUV.x+=.0015*wave*sin(450.*v.y+20.*anim.x);
    float row=clamp(floor((.792-v.y)/.17),0.,2.);
    if (v.y<.792 && v.y>.28) {
        float shift=1.-smoothstep(.4+row*.2,.6+row*.2,anim.y);
        sampleUV.x-=shift;
    }
    vec4 pixel=sampleUV.x<0.?vec4(.02,.07,.10,1.):texture(frame,sampleUV);
    float line=.978+.022*sin(v.y*984.);
    float sweep=exp(-abs(v.y-fract(anim.x*.31))*46.);
    float bevel=1.-smoothstep(.0,.009,min(min(v.x,1.-v.x),min(v.y,1.-v.y)));
    vec3 cyan=vec3(.0392,.9804,.9608);
    float vertical=smoothstep(.0,.2,anim.y),horizontal=smoothstep(.2,.4,anim.y);
    float scan=(1.-smoothstep(vertical,vertical+.06,abs(v.y-.5)*2.))*
               (1.-smoothstep(horizontal,horizontal+.06,abs(v.x-.5)*2.));
    vec3 rgb=pixel.rgb*line + cyan*(.05*sweep+.28*bevel+.13*anim.z);
    color=vec4(rgb,scan*min(1.,.88+.12*length(rgb)));
})";
        program=compileProgram(vs,fs);
        if (!program) { failed=true; return false; }
        glGenVertexArrays(1,&vao); glBindVertexArray(vao);
        glGenBuffers(1,&vbo); glBindBuffer(GL_ARRAY_BUFFER,vbo);
        glBufferData(GL_ARRAY_BUFFER,mesh.triangles.size()*sizeof(float),mesh.triangles.data(),GL_STATIC_DRAW);
        glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,5*sizeof(float),nullptr);
        glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,5*sizeof(float),(const void*)(3*sizeof(float)));
        glEnableVertexAttribArray(0); glEnableVertexAttribArray(1);
        glBindVertexArray(0); glBindBuffer(GL_ARRAY_BUFFER,0);
        GLint prior; glGetIntegerv(GL_FRAMEBUFFER_BINDING,&prior);
        height=compact?512:1024; width=height*3/2;
        glGenTextures(1,&texture); glBindTexture(GL_TEXTURE_2D,texture);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glGenFramebuffers(1,&fbo); glBindFramebuffer(GL_FRAMEBUFFER,fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
        failed=glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE;
        glBindFramebuffer(GL_FRAMEBUFFER,prior);
        LOGI("terminal mesh: %zu triangles %dx%d ready=%d",mesh.triangles.size()/15,width,height,!failed);
        return !failed;
    }
    void draw(float t) {
        glUseProgram(program); glBindVertexArray(vao);
        glUniformMatrix4fv(glGetUniformLocation(program,"matrix"),1,GL_FALSE,transform);
        glUniform3f(glGetUniformLocation(program,"anim"),t,std::min(1.f,t-openedAt),
                    std::max(0.f,1.f-(t-clickedAt)*3.6f));
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D,texture);
        glUniform1i(glGetUniformLocation(program,"frame"),0);
        glDisable(GL_CULL_FACE); glDisable(GL_DEPTH_TEST);
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        glDrawArrays(GL_TRIANGLES,0,(GLsizei)(mesh.triangles.size()/5));
        mapped=true;
    }
    bool pick(float x,float y,float& u,float& v) const {
        if (!mapped) return false;
        float best=0;
        for (size_t i=0;i+14<mesh.triangles.size();i+=15) {
            float px[3],py[3],rw[3]; bool valid=true;
            const float* p=&mesh.triangles[i];
            for (int k=0;k<3;++k) {
                auto at=[&](int j){return transform[j]*p[5*k]+transform[j+4]*p[5*k+1]+transform[j+8]*p[5*k+2]+transform[j+12];};
                const float w=at(3);
                if (w<.001f) {valid=false;break;}
                rw[k]=1/w; px[k]=at(0)*rw[k]-x; py[k]=at(1)*rw[k]-y;
            }
            if (!valid) continue;
            float a=px[1]*py[2]-py[1]*px[2], b=px[2]*py[0]-py[2]*px[0], c=px[0]*py[1]-py[0]*px[1];
            float area=a+b+c;
            if (fabsf(area)<1e-10f || a*area<0 || b*area<0 || c*area<0) continue;
            a*=rw[0]/area; b*=rw[1]/area; c*=rw[2]/area;
            if (a+b+c<=best) continue;
            best=a+b+c;
            u=(a*p[3]+b*p[8]+c*p[13])/best;
            v=(a*p[4]+b*p[9]+c*p[14])/best;
        }
        return best>0;
    }
};
