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
    float chaseYaw=0,boardHead[3]{};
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
    void anchorDriver(App& a) const {
        auto& v=gVr;
        float eye[3];a.sb.driverSeat(a.player.pos,eye);
        for(int k=0;k<3;++k)v.origin[k]=eye[k]-v.headL[k];
    }
    void changeView(App& a){
        gVr.fade=.75f;chasing=false;
        if(a.sb.ride>=0){
            a.sb.message(a,a.sb.third?"Камера сзади     R3  /  В кабину":"Камера в кабине     R3  /  Вид сзади");
            vrHaptic(1,.22f,.035f);
        }
    }
    void camera(App& a){
        auto& v=gVr;
        memset(offset,0,sizeof offset);
        if(!a.sb.active){chasing=false;return;}
        if(a.sb.third){
            // A glance to the side rotates the eyes, never the chase boom.
            if(!chasing)chaseYaw=atan2f(v.headF[1],v.headF[0])-v.gameYaw;
            float yaw=a.sb.ride>=0?a.sb.rideYaw:chaseYaw+v.gameYaw;
            float fwd[]={cosf(yaw),sinf(yaw),0};
            float saved[3];memcpy(saved,a.cam,12);memcpy(a.cam,v.headW,12);
            a.sb.camera(a,fwd);
            for(int k=0;k<3;++k)offset[k]=a.cam[k]-v.headW[k];
            memcpy(a.cam,saved,12);
        }
        chasing=a.sb.third;
        if(a.sb.ride>=0){
            // Seat height does not depend on playing seated or standing.
            // Preserve a bounded physical lean, even while the menu pauses
            // the simulation. Apply one translation to both unmodified eyes.
            float raw[3],delta[3],current[3];
            for(int k=0;k<3;++k)raw[k]=v.f.head.p[k]-boardHead[k];
            vrLocal(raw,delta);vrPos(v.f.head.p,current);
            const float scale=.23f/std::max(.23f,vlen(delta));
            for(int k=0;k<3;++k)offset[k]+=v.headW[k]-current[k]+delta[k]*scale;
        }
    }
};
static VrSandboxState vrSb;

static void vrSandboxInteract(App& a){
    auto& sb=a.sb;
    float look[3];vrDir(gVr.f.head,0,0,-1,look);
    const float headYaw=atan2f(look[1],look[0]);
    int ride=sb.ride;
    sb.interact(a);
    if(ride==sb.ride)return;
    auto& v=gVr;
    v.noclip=false;v.tele=false;v.arc.clear();v.fade=.92f;v.trigLock=true;
    v.gunPrevOk=v.swordPrevOk=false;vrSb.chasing=false;
    a.dashT=0;a.jumpReq=false;
    if(sb.ride>=0){
        v.gameYaw+=sb.rideYaw-headYaw;v.yaw=v.gameYaw;
        memcpy(vrSb.boardHead,v.f.head.p,12);
        sb.message(a,"Левый стик  /  Вождение     R3  /  Вид     X  /  Выйти");
    }
    vrLocal(v.f.head.p,v.headL);
    for(int k=0;k<2;k++)v.origin[k]=a.player.pos[k]-v.headL[k];
    v.origin[2]=a.player.pos[2];
    vrHaptic(0,.35f,.04f);
}

#ifdef HR_PC
// Hidden -vremu smoke. Drive through the real input edges and compare eye
// pixels immediately around the vehicle pass, before post and UI overlays.
struct VrRideTest {
    int step=-1,id=-1,passed=0;
    bool ok=false,measure=false;
    float startYaw=0;
    std::vector<uint32_t> pixels;
    void input(App& a){
        static const bool enabled=getenv("HR_SMOKE") && getenv("HR_TEST_UI") &&
                                  !strcmp(getenv("HR_TEST_UI"),"vrdrive");
        if(!enabled || !gVr.gameInit || gVr.levelPtr!=a.level.get())return;
        const int phase=++step%8,index=step/8;
        measure=phase==2||phase==4;
        auto& sb=a.sb;
        if(index>=3){LOGI("vrdrive: passed=%d/3",passed);a.app->destroyRequested=1;return;}
        auto& left=gVr.f.hand[0];auto& right=gVr.f.hand[1];
        if(!phase){
            constexpr int kind[]={Sandbox::Car,Sandbox::Boat,Sandbox::Jeep};
            memcpy(a.player.pos,sb.spawn,12);memcpy(a.cam,sb.spawn,12);
            a.cam[2]+=Player::eye;a.pitch=0;
            id=sb.place(a,kind[index]);
            ok=id>=0&&sb.activeCount()==1;
            if(id>=0){
                auto& p=sb.props[id];
                a.player.pos[0]=p.p[0]+2.25f*sinf(p.yaw);
                a.player.pos[1]=p.p[1]-2.25f*cosf(p.yaw);
                memcpy(a.cam,a.player.pos,12);a.cam[2]+=Player::eye;
                startYaw=p.yaw;
            }
        }
        left.b1=phase==0||phase==6;
        left.sy=phase>=1&&phase<=4?1.f:0.f;
        left.sx=left.sy*.55f;
        right.click=phase==3;
        if(phase==5){
            ok=ok&&sb.speed>0&&sb.rideYaw<startYaw;
            sb.tab=0;sb.action(a,2);
            ok=ok&&!sb.third;
        }
        if(phase==7){
            ok=ok&&sb.ride<0;
            if(ok)++passed;
            LOGI("vrdrive: vehicle=%d ok=%d",index,int(ok));
            if(id>=0)sb.erase(a,id);
        }
    }
    void sample(App& a,const VrEye& eye,int e,bool after){
        if(!measure)return;
        auto& sb=a.sb;
        const bool chase=step%8==4;
        auto& f=gVr.f;
        // GLES cannot read an RGBA16F colour attachment as unsigned bytes.
        // Compare all four channels per pixel, keeping the HDR eye intact.
        const bool hdr=sb.post && vrSb.post.fbo && vrSb.post.hdr && !vrSb.post.blocked;
        const size_t words=hdr?4:1;
        std::vector<uint32_t> image(size_t(f.w)*f.h*words);
        glReadPixels(0,0,f.w,f.h,GL_RGBA,hdr?GL_FLOAT:GL_UNSIGNED_BYTE,image.data());
        const auto error=glGetError();
        if(error!=GL_NO_ERROR){ok=false;LOGI("vrdrive: eye read failed GL=%x",error);}
        if(!after){pixels.swap(image);return;}
        int changed=0;
        for(size_t i=0;i<image.size();i+=words)
            changed+=memcmp(&pixels[i],&image[i],words*sizeof(uint32_t))!=0;
        const float gap=vdist(eye.pos,gVr.headW);
        ok=ok && changed>100 && sb.ride==id && sb.third==chase &&
           (chase?gap>3.f:gap<.05f) && a.game.avatarView==(chase?3:0);
        LOGI("vrdrive: view=%s eye=%d changed=%d distance=%.3f",chase?"third":"first",e,changed,gap);
    }
};
static VrRideTest vrRideTest;
#endif

// Called once after vrBegin. A consumed frame is submitted here, exactly once.
static bool vrSandboxMenu(App& a,float dt){
    auto& v=gVr;auto& sb=a.sb;
    if(!a.level||!a.level->ready()||!a.gameOk)return false;
    v.yaw=v.gameYaw;
#ifdef HR_PC
    vrRideTest.input(a);
    // Exercise the real R3 edges in the emulated headset. Validate the
    // selected mesh one frame after release, including a return to Redux.
    static const bool testWheel=getenv("HR_SMOKE")&&getenv("HR_TEST_UI")&&!strcmp(getenv("HR_TEST_UI"),"vrwheel");
    if(testWheel&&v.gameInit&&v.levelPtr==a.level.get()){
        static int step=0,passed=0;
        const int phase=step%5, sector=step/5, choice=(sector+1)%16;
        static constexpr int items[]={-1,Sandbox::Pistol,Sandbox::Magnum,Sandbox::Compact,
            Sandbox::Pulse,Sandbox::Shot,Sandbox::Bow,Sandbox::Rocket,Sandbox::Frag,
            Sandbox::Bar,Sandbox::Gravity,Sandbox::Bait,Sandbox::Baton,Sandbox::Slam,
            Sandbox::Phys,Sandbox::Tool};
        auto& r=v.f.hand[1];
        r.click=phase<2;
        r.sx=r.click?sinf(choice*6.28318530718f/16):0;
        r.sy=r.click?cosf(choice*6.28318530718f/16):0;
        if(phase==4){
            bool ok=sb.item==items[choice] && !v.wheel && (sb.item<0 ||
                (!sb.models[sb.item].parts.empty() && vrSb.gripOK));
            passed+=int(ok);
            LOGI("wheel check: choice=%d item=%d grip=%d ok=%d",choice,sb.item,vrSb.gripOK,ok);
            if(sector==15){LOGI("wheel VR passed=%d/16 GL=%x",passed,glGetError());a.app->destroyRequested=1;}
        }
        ++step;
    }
    static const bool testProps=getenv("HR_SMOKE")&&getenv("HR_TEST_UI")&&!strcmp(getenv("HR_TEST_UI"),"vrprops");
    if(testProps&&v.gameInit&&v.levelPtr==a.level.get()){
        static int step=-1;
        ++step;
        // Hit Y, X to wrap to the new tab, select next page then spawn item 1.
        // Point off-panel so thumbstick navigation owns the selection.
        for(auto& h:v.f.hand){h.aim.q[1]=1;h.aim.q[3]=0;}
        auto& l=v.f.hand[0];auto& r=v.f.hand[1];
        l.b2=step==0;l.b1=step==1;
        l.sx=step==2?-1.f:step==4?1.f:0.f;
        r.trigger=step==3||step==5?1.f:0.f;
        if(step==8){
            const bool ok=!sb.open && sb.tab==sbCatalogTab && sb.catalogPage==1 &&
                sb.activeCount()==1 && sb.props[0].type==Sandbox::Catalog+6 &&
                a.level->col.boxOn(sb.props[0].box);
            LOGI("catalog VR: ok=%d page=%d objects=%d GL=%x",ok,sb.catalogPage,sb.activeCount(),glGetError());
            a.app->destroyRequested=1;
        }
    }
#endif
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
                if(sb.tab==1&&sb.cell==8){vrSandboxInteract(a);sb.toggle(a);}
                else sb.action(a,sb.cell);
                if(changedView)vrSb.changeView(a);
                if(sb.tab==1&&sb.cell>=5&&sb.cell<=7&&sb.activeCount()>previousObjects)
                    sb.message(a,"X  /  Войти в транспорт");
                if(sb.tab==5&&sb.cell==7){v.noclip=false;v.fade=1;}
                if(sb.tab==4||sb.tab==7||(sb.tab==0&&sb.cell<=1)){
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
