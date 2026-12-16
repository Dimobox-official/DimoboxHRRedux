// Spawn panel, tool grip and an optional per-eye resolve. No campaign state.
static void vrGameRender(App& a,float dt);

struct VrSandboxPost {
    GLuint program=0,vao=0,fbo=0,tex=0,depth=0;
    GLint style=-1,image=-1;
    int width=0,height=0;
    bool hdr=false,blocked=false;
    void destroy(){
        if(program)glDeleteProgram(program);
        if(vao)glDeleteVertexArrays(1,&vao);
        if(fbo)glDeleteFramebuffers(1,&fbo);
        if(depth)glDeleteRenderbuffers(1,&depth);
        if(tex)glDeleteTextures(1,&tex);
        *this=VrSandboxPost{};
    }
    bool prepare(Sandbox& sb,int w,int h){
        if(!sb.active || !sb.post || w<1 || h<1 || blocked)return false;
        if(!program){
            const char* vs=R"(#version 300 es
out vec2 uv;
void main(){
    uv=vec2(float((gl_VertexID<<1)&2),float(gl_VertexID&2));
    gl_Position=vec4(uv*2.0-1.0,0.0,1.0);
})";
            const char* fs=R"(#version 300 es
precision highp float;
uniform highp sampler2D scene;
uniform vec4 style; // bloom strength, tone mapping, vignette and FXAA
uniform vec3 image; // exposure, saturation, contrast
in vec2 uv; out vec4 outColor;
float luma(vec3 x){return dot(x,vec3(.299,.587,.114));}
vec3 sampleAt(vec2 xy){return max(texture(scene,xy).rgb,vec3(0.0));}
vec3 bright(vec2 d){
    vec3 c=sampleAt(uv+d);
    return c*smoothstep(.72,1.35,max(c.r,max(c.g,c.b)));
}
void main(){
    vec2 px=1.0/vec2(textureSize(scene,0));
    vec3 c=sampleAt(uv);
    if(style.w>.5){
        float nw=luma(sampleAt(uv-px));
        float ne=luma(sampleAt(uv+vec2(px.x,-px.y)));
        float sw=luma(sampleAt(uv+vec2(-px.x,px.y)));
        float se=luma(sampleAt(uv+px));
        float lo=min(luma(c),min(min(nw,ne),min(sw,se)));
        float hi=max(luma(c),max(max(nw,ne),max(sw,se)));
        if(hi-lo>max(.04,hi*.11)){
            vec2 dir=vec2(sw+se-nw-ne,nw+sw-ne-se);
            float reduce=max(.0078,(nw+ne+sw+se)*.03125);
            dir=clamp(dir/(min(abs(dir.x),abs(dir.y))+reduce),-6.,6.)*px;
            vec3 a=.5*(sampleAt(uv-dir/6.)+sampleAt(uv+dir/6.));
            vec3 b=.5*a+.25*(sampleAt(uv-dir*.5)+sampleAt(uv+dir*.5));
            c=luma(b)<lo||luma(b)>hi?a:b;
        }
    }
    if(style.x>0.0){
        vec2 d=max(px,vec2(.00085));
        vec2 x=vec2(d.x,0.)*2.,y=vec2(0.,d.y)*2.,r=vec2(-d.x,d.y)*3.;
        vec3 glow=bright(x)+bright(-x)+bright(y)+bright(-y);
        glow+=.5*(bright(r)+bright(-r)+bright(d*3.)+bright(-d*3.));
        c+=glow*(style.x*.047);
    }
    c*=image.x;
    c=mix(vec3(luma(c)),c,image.y);
    c=max(vec3(0.),(c-.5)*image.z+.5);
    // Keep midtones and compress only the HDR shoulder.
    if(style.y>.5){
        vec3 high=max(c-.72,vec3(0.));
        c=min(c,vec3(.72))+.28*high/(.28+high);
    }
    c*=1.-style.z*smoothstep(.18,.72,length(uv-.5));
    outColor=vec4(c,1.);
})";
            program=compileProgram(vs,fs);
            GLint linked=0;
            if(program)glGetProgramiv(program,GL_LINK_STATUS,&linked);
            if(!linked){destroy();blocked=true;return false;}
            style=glGetUniformLocation(program,"style");
            image=glGetUniformLocation(program,"image");
            glGenVertexArrays(1,&vao);glGenFramebuffers(1,&fbo);
            glGenTextures(1,&tex);glGenRenderbuffers(1,&depth);
        }
        if(w==width&&h==height&&sb.hdr==hdr)return true;
        glBindFramebuffer(GL_FRAMEBUFFER,fbo);glBindRenderbuffer(GL_RENDERBUFFER,depth);
        glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,w,h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,depth);
        glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,tex);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        // Reuse a single target for both eyes. The headset's own targets stay
        // untouched until resolve, independent of their AA and colour format.
        for(int fp=sb.hdr?1:0;fp>=0;--fp){
            glTexImage2D(GL_TEXTURE_2D,0,fp?GL_RGBA16F:GL_RGBA8,w,h,0,GL_RGBA,fp?GL_HALF_FLOAT:GL_UNSIGNED_BYTE,nullptr);
            glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex,0);
            if(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE){
                width=w;height=h;hdr=sb.hdr=fp!=0;
                glBindFramebuffer(GL_FRAMEBUFFER,0);
                LOGI("vr sandbox: %dx%d %s",w,h,hdr?"RGBA16F":"RGBA8");
                return true;
            }
        }
        glBindFramebuffer(GL_FRAMEBUFFER,0);destroy();blocked=true;
        LOGI("vr sandbox: direct render, no complete eye target");
        return false;
    }
    void resolve(const Sandbox& sb,GLuint dst)const{
        glBindFramebuffer(GL_FRAMEBUFFER,dst);glViewport(0,0,width,height);
        glDepthMask(GL_TRUE);glClear(GL_DEPTH_BUFFER_BIT);
        glDisable(GL_DEPTH_TEST);glDisable(GL_BLEND);glDisable(GL_CULL_FACE);
        glUseProgram(program);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,tex);
        const auto& q=sb.quality;
        glUniform4f(style,q.bloom?q.glow:0.f,float(hdr),q.vignetteAmount,float(q.fxaa));
        glUniform3f(image,q.exposure,q.saturation,q.contrast);
        glBindVertexArray(vao);glDrawArrays(GL_TRIANGLES,0,3);glBindVertexArray(0);
        glBindTexture(GL_TEXTURE_2D,0);glEnable(GL_DEPTH_TEST);
    }
};
struct VrSandboxState {
    VrSandboxPost post;
    bool panel=false,pointing=false,stick=false,gripOK=false,chasing=false;
    float center[3]{},right[3]{},up[3]={0,0,1},hit[3]{},grip[16]{},offset[3]{};
    float chaseYaw=0;
    int hover=-1,hand=1;
    static constexpr float halfWidth=.88f;
    float halfHeight()const{return halfWidth*gVr.scrH/gVr.scrW;}
    void setup(){
        auto& v=gVr;
        float dir[3],pos[3];vrDir(v.f.head,0,0,-1,dir);vrPos(v.f.head.p,pos);
        dir[2]=0;
        if(vlen(dir)<.01f)memcpy(dir,v.headF,12);
        vnorm(dir);vmad(pos,dir,1.28f,center);center[2]-=.08f;
        right[0]=dir[1];right[1]=-dir[0];
        hover=-1;stick=false;panel=true;
        v.tele=false;v.arc.clear();v.wheel=false;v.wheelSel=-1;
    }
    void drawPanel(const VrEye& E)const{
        float x[]={right[0]*halfWidth,right[1]*halfWidth,0},y[]={0,0,halfHeight()};
        vrQuad(E.VP,center,x,y,0,1,1,1,1,0,gVr.scrTex,false);
        if(pointing){
            vrBeam(E,gVr.h[hand].ap,hit,.0025f,.28f,.83f,1,.75f);
            vrDot(E,hit,.012f,1,.68f,.24f,1,false);
        }
    }
    void camera(App& a){
        auto& v=gVr;
        memset(offset,0,sizeof offset);
        if(!a.sb.active||!a.sb.third){chasing=false;return;}
        // A glance to the side rotates the eyes, never the chase boom.
        if(!chasing)chaseYaw=atan2f(v.headF[1],v.headF[0])-v.gameYaw;
        chasing=true;
        float yaw=a.sb.ride>=0?a.sb.rideYaw:chaseYaw+v.gameYaw;
        float fwd[]={cosf(yaw),sinf(yaw),0};
        float saved[3];memcpy(saved,a.cam,12);memcpy(a.cam,v.headW,12);
        a.sb.camera(a,fwd);
        for(int k=0;k<3;++k)offset[k]=a.cam[k]-v.headW[k];
        memcpy(a.cam,saved,12);
    }
};
static VrSandboxState vrSb;

static void vrSandboxInteract(App& a){
    auto& sb=a.sb;
    const float headYaw=a.yaw;
    int ride=sb.ride;
    sb.interact(a);
    if(ride==sb.ride)return;
    auto& v=gVr;
    v.noclip=false;v.tele=false;v.arc.clear();v.fade=.92f;v.trigLock=true;
    v.gunPrevOk=v.swordPrevOk=false;vrSb.chasing=false;
    a.dashT=0;a.jumpReq=false;
    if(sb.ride>=0){
        v.gameYaw+=sb.rideYaw-headYaw;v.yaw=v.gameYaw;
        vrLocal(v.f.head.p,v.headL);
        sb.message(a,"Левый стик  /  Вождение     X  /  Выйти");
    }
    for(int k=0;k<2;k++)v.origin[k]=a.player.pos[k]-v.headL[k];
    v.origin[2]=a.player.pos[2];
    vrHaptic(0,.35f,.04f);
}

// Called once after vrBegin. A consumed frame is submitted here, exactly once.
static bool vrSandboxMenu(App& a,float dt){
    auto& v=gVr;auto& sb=a.sb;
    if(!a.level||!a.level->ready()||!a.gameOk)return false;
    v.yaw=v.gameYaw;
    vrReadHands(dt);
    auto& L=v.h[0];auto& R=v.h[1];
    if(!v.gameInit||v.levelPtr!=a.level.get()||v.quick)return false;
    const bool wasOpen=sb.open;
    if(L.b2P)sb.toggle(a);
    if(!wasOpen&&!sb.open){vrSb.panel=false;return false;}
    if(sb.open&&!vrSb.panel){vrSb.setup();vrHaptic(0,.28f,.03f);}
    if(sb.open&&(R.b2P||L.menuP))sb.toggle(a);
    if(sb.open){
        SbLayout layout(v.scrW,v.scrH);
        int target=-1;vrSb.pointing=false;
        for(int i=1;i>=0;--i){
            auto& H=v.h[i];
            float x,y,point[3];
            if(!H.ok||!vrRayPlane(H.ap,H.aF,vrSb.center,vrSb.right,vrSb.up,x,y,point))continue;
            x=(.5f+.5f*x/vrSb.halfWidth)*v.scrW;
            y=(.5f-.5f*y/vrSb.halfHeight())*v.scrH;
            if(x<0||y<0||x>=v.scrW||y>=v.scrH)continue;
            if(vrSb.pointing&&!H.trigP)continue;
            target=layout.hit(x,y);vrSb.hand=i;
            vrSb.pointing=true;memcpy(vrSb.hit,point,12);
            if(H.trigP)break;
        }
        if(target!=vrSb.hover){
            vrSb.hover=target;vrSb.stick=false;
            if(target>=0)vrHaptic(vrSb.hand,.10f,.014f);
        }
        if(L.b1P||R.b1P){
            sb.key(a,L.b1P?AKEYCODE_Q:AKEYCODE_E);
            vrSb.stick=true;
        }
        float x=L.sx,y=L.sy;
        if(std::max(fabsf(R.sx),fabsf(R.sy))>std::max(fabsf(x),fabsf(y))){x=R.sx;y=R.sy;}
        sb.rep=std::max(0.f,sb.rep-dt);
        if(std::max(fabsf(x),fabsf(y))<.35f)sb.rep=0;
        if(std::max(fabsf(x),fabsf(y))>.64f&&sb.rep<=0){
            sb.key(a,fabsf(x)>fabsf(y)?(x>0?AKEYCODE_DPAD_RIGHT:AKEYCODE_DPAD_LEFT)
                                     :(y>0?AKEYCODE_DPAD_UP:AKEYCODE_DPAD_DOWN));
            sb.rep=.24f;vrSb.stick=true;vrHaptic(0,.13f,.02f);
        }
        if(vrSb.stick)vrSb.pointing=false;
        else if(target>=0&&target<9)sb.cell=target;
        if(vrSb.pointing?v.h[vrSb.hand].trigP:(L.trigP||R.trigP)){
            vrHaptic(vrSb.pointing?vrSb.hand:R.trigP?1:0,.35f,.034f);
            if(vrSb.pointing&&target==99)sb.toggle(a);
            else if(vrSb.pointing&&target>=20){sb.tab=target-20;sb.cell=0;}
            else if(!vrSb.pointing||(target>=0&&target<9)){
                const bool changedView=(sb.tab==0||sb.tab==5)&&sb.cell==2;
                const int previousObjects=sb.activeCount();
                if(sb.tab==1&&sb.cell==7){vrSandboxInteract(a);sb.toggle(a);}
                else sb.action(a,sb.cell);
                if(changedView){v.fade=.7f;vrSb.chasing=false;}
                if(sb.tab==1&&sb.cell>=5&&sb.cell<=6&&sb.activeCount()>previousObjects)
                    sb.message(a,"X  /  Войти в транспорт");
                if(sb.tab==5&&sb.cell==7){v.noclip=false;v.fade=1;}
                if(sb.tab==4||(sb.tab==0&&sb.cell<=1)){
                    int h=v.hold[0]==1?0:R.ok?1:0;
                    vrTakeGun(a,h,a.game.weapon());
                }
            }
        }
    }
    if(!sb.open){
        vrSb.panel=false;v.trigLock=true;v.gunPrevOk=v.swordPrevOk=false;
        L.b1P=L.b2P=L.menuP=R.b1P=R.b2P=L.trigP=R.trigP=false;
        L.sqP=R.sqP=L.clickP=R.clickP=false;
        L.sx=L.sy=R.sx=R.sy=0;
        for(int k=0;k<2;k++)v.origin[k]=a.player.pos[k]-v.headL[k];
        v.origin[2]=a.player.pos[2];
        return false;
    }
    vrScreenTarget();
    sb.drawMenu(a,v.scrW,v.scrH,true);
    glDisable(GL_BLEND);glEnable(GL_DEPTH_TEST);glBindVertexArray(0);
    vrGameRender(a,dt);
    return true;
}
