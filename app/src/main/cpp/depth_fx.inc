// Ambient obscurance and wet reflections are evaluated before foreground layers.
// Input Z comes from the current perspective projection, not a linear depth buffer.
static bool wantDepthFx(const App& a) {
    const auto& f=a.menu.flags;
    return !a.depthFxBlocked && !a.inMenu && !a.cardboard && !f.cardboard && !vrActive() && a.gameOk
        && (f.ao>0 || (!f.lowCostWet && f.ssr>0 && f.wetness>0 && f.reflection && f.reflectGain>0));
}

static bool initDepthFx(App& a, int w, int h) {
    static const char* vs=R"(#version 300 es
void main(){
    vec2 p=vec2(float((gl_VertexID<<1)&2),float(gl_VertexID&2));
    gl_Position=vec4(p*2.0-1.0,0.0,1.0);
})";
    static const char* fs=R"(#version 300 es
precision highp float;
precision highp int;
uniform highp sampler2D uDepth;
uniform sampler2D uScene;
uniform vec4 uP, uFx;
uniform mat3 uView;
uniform vec2 uCam;
out vec4 color;
float depthZ(vec2 uv) { return uP.w/(textureLod(uDepth,uv,0.0).r*2.0-1.0+uP.z); }
vec3 pointAt(vec2 uv) { return vec3((uv*2.0-1.0)*uP.xy,-1.0)*depthZ(uv); }
vec3 tangentAt(vec3 p,vec2 uv,vec2 stepUV){
    vec3 a=pointAt(uv+stepUV)-p, b=p-pointAt(uv-stepUV);
    return abs(a.z)<abs(b.z)?a:b;
}
float obscurance(vec3 p,vec3 n,vec2 uv,vec2 px) {
    float radius=clamp(.36/(-p.z*uP.y*px.y),3.0,54.0);
    float sum=0.0;
    vec2 d=vec2(.8,.6);
    for(int k=0;k<10;++k){
        vec2 duv=round(d*max(2.0,radius*(.08+.1*float(k))))*px;
        vec2 q=uv+duv;
        vec3 delta=pointAt(clamp(q,.5*px,1.0-.5*px))-p;
        float r2=dot(delta,delta);
        float h=dot(n,delta)-.009;
        sum+=max(0.0,h*inversesqrt(r2+.0001)-.08)*max(0.0,1.0-r2/.64);
        d=mat2(-.73737,.67549,-.67549,-.73737)*d;
    }
    return min(.6,sum*.29)*(1.0-smoothstep(14.0,32.0,-p.z));
}
// Same world-space basins as the wet surface shader in level.cpp.
float noiseWet(vec2 p) {
    vec2 i=floor(p),f=fract(p); f=f*f*(3.0-2.0*f);
    vec4 h=fract(dot(i,vec2(.1031,.11369))+vec4(0,.1031,.11369,.21679));
    h*=h+33.33; h=fract(h*(h+19.19));
    return mix(mix(h.x,h.y,f.x),mix(h.z,h.w,f.x),f.y);
}
vec2 projectUV(vec3 q) { return .5-.5*q.xy/(q.z*uP.xy); }
vec4 reflected(vec3 p,vec3 n,vec2 uv) {
    vec3 up=uView[2], eye=normalize(-p);
    float level=dot(n,up), angle=dot(eye,up);
    if(level<.93 || angle<.045 || -p.z>27.0) return vec4(0);
    vec2 world=uCam+(transpose(uView)*p).xy;
    float basin=.67*noiseWet(world*.58)+.33*noiseWet(mat2(1.9,1.4,-1.4,1.9)*world);
    float pool=smoothstep(.59,.70,basin+.27*uFx.z)*uFx.z*smoothstep(.93,.995,level);
    if(pool<.015) return vec4(0);
    vec3 r=reflect(-eye,normalize(mix(up,n,.3)));
    vec3 start=p+up*.035;
    float prev=.0,dist=.16;
    bool front=false;
    for(int i=0;i<18;i++) {
        vec3 q=start+r*dist;
        if(q.z>=-.12) break;
        vec2 st=projectUV(q);
        if(any(greaterThan(abs(st-.5),vec2(.499)))) break;
        float gap=-q.z-depthZ(st);
        if(gap>=0.0 && front) {
            float left=prev,right=dist;
            for(int j=0;j<4;++j) {
                float mid=(left+right)*.5;
                vec3 b=start+r*mid;
                if(-b.z>depthZ(projectUV(b))) right=mid;
                else left=mid;
            }
            q=start+r*right;
            st=projectUV(q);
            float thickness=.09+min(.24,-q.z*.012);
            float confidence=1.0-smoothstep(thickness*.35,thickness,abs(-q.z-depthZ(st)));
            vec2 edge=min(st,1.0-st);
            confidence*=smoothstep(.0,.075,min(edge.x,edge.y))*smoothstep(.006,.035,length(st-uv));
            confidence*=1.0-smoothstep(13.0,25.0,max(right,-p.z));
            float fresnel=.045+.955*pow(clamp(1.0-angle,0.0,1.0),5.0);
            float weight=min(.55,uFx.y*uFx.w*pool*(.17+.8*fresnel))*confidence;
            return vec4(textureLod(uScene,st,0.0).rgb*weight,weight);
        }
        front=gap<-.012;
        prev=dist;
        dist=dist*1.22+.12;
    }
    return vec4(0);
}
void main() {
    vec2 px=1.0/vec2(textureSize(uDepth,0));
    vec2 uv=min((2.0*floor(gl_FragCoord.xy)+.5)*px,1.0-.5*px);
    vec3 p=pointAt(uv);
    color=vec4(0);
    if(-p.z>32.0 || -p.z<.15) return;
    vec3 n=cross(tangentAt(p,uv,vec2(px.x,0)),tangentAt(p,uv,vec2(0,px.y)));
    if(dot(n,n)<1e-20) return;
    n=normalize(n);
    float shade=uFx.x>0.0 ? obscurance(p,n,uv,px)*uFx.x : 0.0;
    vec4 refl=uFx.y>0.0 ? reflected(p,n,uv) : vec4(0);
    color=vec4(refl.rgb,1.0-(1.0-refl.a)*(1.0-shade));
})";
    static const char* upsample=R"(#version 300 es
precision highp float;
precision highp int;
uniform highp sampler2D uDepth;
uniform sampler2D uScene;
uniform vec4 uP;
out vec4 color;
float zAt(ivec2 p) { return uP.w/(texelFetch(uDepth,p,0).r*2.0-1.0+uP.z); }
void main(){
    ivec2 pixel=ivec2(gl_FragCoord.xy);
    float z=zAt(pixel);
    color=vec4(0);
    if(z>32.0) return;
    vec2 f=fract(vec2(pixel)*.5);
    float total=.001;
    ivec2 hi=textureSize(uScene,0)-1;
    for(int k=0;k<4;++k){
        ivec2 corner=ivec2(k&1,k>>1);
        ivec2 q=min(pixel/2+corner,hi);
        vec2 weight=mix(1.0-f,f,vec2(corner));
        float w=weight.x*weight.y*(1.0-smoothstep(.012,.06,abs(zAt(q*2)-z)/z));
        color+=w*texelFetch(uScene,q,0);
        total+=w;
    }
    color/=total;
})";
    if (!a.depthProg[0]) {
        a.depthProg[0]=compileProgram(vs,fs);
        a.depthProg[1]=compileProgram(vs,upsample);
        for (GLuint p:a.depthProg) {
            GLint linked=0; glGetProgramiv(p,GL_LINK_STATUS,&linked);
            if (!linked) return false;
        }
        glGenVertexArrays(1,&a.depthVao);
    }
    auto alloc=[](GLuint& id, int x,int y,bool depth) {
        glGenTextures(1,&id); glBindTexture(GL_TEXTURE_2D,id);
        glTexImage2D(GL_TEXTURE_2D,0,depth?GL_DEPTH_COMPONENT24:GL_RGBA8,x,y,0,
            depth?GL_DEPTH_COMPONENT:GL_RGBA,depth?GL_UNSIGNED_INT:GL_UNSIGNED_BYTE,nullptr);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    };
    alloc(a.depthTex,w,h,true);
    alloc(a.depthOut,(w+1)/2,(h+1)/2,false);
    glBindTexture(GL_TEXTURE_2D,0);
    glGenFramebuffers(1,&a.depthFbo);
    glBindFramebuffer(GL_FRAMEBUFFER,a.depthFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,a.depthOut,0);
    bool ok=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER,a.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,a.depthTex,0);
    return ok && glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
}

static void applyDepthFx(App& a, const float* P, const float* V) {
    // All previous world-pass bindings survive, including depth for particles.
    GLint prog,vao,active,tex[2],vp[4],src,dst,srcA,dstA,eq,eqA,readFbo,drawFbo;
    glGetIntegerv(GL_CURRENT_PROGRAM,&prog); glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&vao);
    glGetIntegerv(GL_ACTIVE_TEXTURE,&active); glGetIntegerv(GL_VIEWPORT,vp);
    glGetIntegerv(GL_BLEND_SRC_RGB,&src); glGetIntegerv(GL_BLEND_DST_RGB,&dst);
    glGetIntegerv(GL_BLEND_SRC_ALPHA,&srcA); glGetIntegerv(GL_BLEND_DST_ALPHA,&dstA);
    glGetIntegerv(GL_BLEND_EQUATION_RGB,&eq); glGetIntegerv(GL_BLEND_EQUATION_ALPHA,&eqA);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&readFbo); glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&drawFbo);
    const GLenum states[]={GL_BLEND,GL_DEPTH_TEST,GL_CULL_FACE,GL_SCISSOR_TEST};
    GLboolean enabled[4];
    for(int j=0;j<4;++j) { enabled[j]=glIsEnabled(states[j]); glDisable(states[j]); }
    for(int j=0;j<2;++j) { glActiveTexture(GL_TEXTURE0+j); glGetIntegerv(GL_TEXTURE_BINDING_2D,&tex[j]); }
    glBindTexture(GL_TEXTURE_2D,a.depthTex);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(a.depthVao);
    auto pass=[&](GLuint p, GLuint image){
        glUseProgram(p);
        glUniform1i(glGetUniformLocation(p,"uDepth"),1);
        glUniform1i(glGetUniformLocation(p,"uScene"),0);
        glUniform4f(glGetUniformLocation(p,"uP"),1.f/P[0],1.f/P[5],P[10],P[14]);
        glBindTexture(GL_TEXTURE_2D,image);
    };
    glBindFramebuffer(GL_FRAMEBUFFER,a.depthFbo);
    glViewport(0,0,(a.fbW+1)/2,(a.fbH+1)/2);
    GLuint p=a.depthProg[0];
    pass(p,a.fbTex);
    const auto& f=a.menu.flags;
    float view[]={V[0],V[1],V[2],V[4],V[5],V[6],V[8],V[9],V[10]};
    glUniformMatrix3fv(glGetUniformLocation(p,"uView"),1,GL_FALSE,view);
    glUniform2f(glGetUniformLocation(p,"uCam"),a.cam[0],a.cam[1]);
    glUniform4f(glGetUniformLocation(p,"uFx"),f.ao,!f.lowCostWet && f.reflection && f.wetness>0 && f.reflectGain>0 ? f.ssr:0.f,f.wetness,f.reflectGain);
    glDrawArrays(GL_TRIANGLES,0,3);
    glBindFramebuffer(GL_FRAMEBUFFER,a.fbo);
    // Detach Z while reading it in the bilateral resolve to avoid a texture feedback loop.
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,0,0);
    glViewport(0,0,a.fbW,a.fbH);
    pass(a.depthProg[1],a.depthOut);
    glEnable(GL_BLEND);
    glBlendEquationSeparate(GL_FUNC_ADD,GL_FUNC_ADD);
    glBlendFuncSeparate(GL_ONE,GL_ONE_MINUS_SRC_ALPHA,GL_ZERO,GL_ONE);
    glDrawArrays(GL_TRIANGLES,0,3);
    for(int j=0;j<2;++j) { glActiveTexture(GL_TEXTURE0+j); glBindTexture(GL_TEXTURE_2D,tex[j]); }
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,a.depthTex,0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,drawFbo); glBindFramebuffer(GL_READ_FRAMEBUFFER,readFbo);
    glActiveTexture(active); glBindVertexArray(vao); glUseProgram(prog);
    glViewport(vp[0],vp[1],vp[2],vp[3]);
    glBlendFuncSeparate(src,dst,srcA,dstA);
    glBlendEquationSeparate(eq,eqA);
    for(int j=0;j<4;++j) { if(enabled[j]) glEnable(states[j]); else glDisable(states[j]); }
}
