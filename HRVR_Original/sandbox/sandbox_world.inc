// The playground owns all spawned objects. No campaign entities get a tool handle.
void Sandbox::mount(App& a){
    const char* dir=a.app->activity->internalDataPath;
    if(!dir || !a.archivesOk)return;
    auto add=[&](const char* name,const char* marker){
    if(a.A.has(marker))return;
    std::string path=std::string("sandbox/")+name;
    AAsset* asset=AAssetManager_open(a.app->activity->assetManager,path.c_str(),AASSET_MODE_STREAMING);
    if(!asset)return;
    const auto length=AAsset_getLength(asset);
    const std::string file=std::string(dir)+"/v40-"+name+"-"+std::to_string(length)+".pack";
    if(FILE* old=fopen(file.c_str(),"rb")){
        fseek(old,0,SEEK_END);bool matches=ftell(old)==length;fclose(old);
        if(matches&&a.A.mountExtra(file)){AAsset_close(asset);return;}
    }
    const std::string temp=file+".partial";
    FILE* out=fopen(temp.c_str(),"wb");
    size_t written=0;
    if(out){
        unsigned char buf[16384];
        while(written<size_t(length)){
            int n=AAsset_read(asset,buf,sizeof buf);
            if(n<=0||fwrite(buf,1,n,out)!=size_t(n))break;
            written+=n;
        }
        if(fclose(out)!=0)written=0;
    }
    AAsset_close(asset);
    if(written&&written==size_t(length)&&!std::rename(temp.c_str(),file.c_str()))a.A.mountExtra(file);
    else std::remove(temp.c_str());
    };
    add("pc_arch_dimobox_sandbox.bin","data/levels/dm_sandbox/dm_sandbox.rhm");
#ifdef __ANDROID__
    // Optional caches for private builds. User-supplied files in the selected directory win.
    add("pc_arch_dimobox_gm_construct.bin","data/levels/gm_construct/gm_construct.rhm");
    add("pc_arch_dimobox_gm_flatgrass.bin","data/levels/gm_flatgrass/gm_flatgrass.rhm");
    add("pc_arch_dimobox_models.bin","data/dimobox/phys.dms");
    add("pc_arch_hl2view.bin","data/local/hl2/pistol.hvm");
#endif
}
void Sandbox::message(App& a,const std::string& s){
    notice=s;noticeTo=a.time+2.6f;
    LOGI("sandbox: %s props=%d ride=%d held=%d item=%d",s.c_str(),activeCount(),ride,held,item);
}
void Sandbox::init(App& a){
    active=true;
    const auto flag=getenv("HR_MODS_HL2");
    hl2=(!flag || strcmp(flag,"0")) && a.A.has("data/local/hl2/pistol.hvm");
    auto& g=a.game;
    oldGun=g.curGun;oldKatana=g.katana;oldMode[0]=g.curMode[0];oldMode[1]=g.curMode[1];
    savedXp=g.xp;
    lastShot=g.shotCount;
    g.god=false;g.infAmmo=false;g.setUnlockAll(true);
    g.avatarView=1;
    memcpy(spawn,a.player.pos,12);
    initRenderer(a);
    weather(a);
    message(a,a.menu.controls.keyName(10)+"  /  Меню песочницы");
}
void Sandbox::close(App& a){
    if(!active)return;
    Game& g=a.game;
    g.avatarView=0;g.avatarExternalItem=false;g.avatarItemId="";
    g.xp=savedXp;g.curMode[0]=oldMode[0];g.curMode[1]=oldMode[1];
    g.selectWeapon(oldGun);g.applyMode();if(oldKatana)g.selectKatana();
    g.setUnlockAll(a.menu.flags.unlockAll);
    g.god=a.menu.flags.god;g.infAmmo=a.menu.flags.infAmmo;
    for(auto& m:models)for(auto& part:m.parts){
        glDeleteTextures(1,&part.tex);glDeleteBuffers(1,&part.vbo);glDeleteVertexArrays(1,&part.vao);
    }
    glDeleteTextures(1,&beamPart.tex);glDeleteBuffers(1,&beamPart.vbo);glDeleteVertexArrays(1,&beamPart.vao);
    if(program)glDeleteProgram(program);
    if(sky)glDeleteProgram(sky);
    if(emptyVao)glDeleteVertexArrays(1,&emptyVao);
    *this=Sandbox{};
}
#include "sandbox_climate.inc"
void Sandbox::weather(App& a){
    auto& level=*a.level;
    AreaLight z;
    z.sunDir[0]=.46f;z.sunDir[1]=-.53f;z.sunDir[2]=.71f;
    if(night){
        z.sunDir[0]=cosf(moonYaw)*.94f;z.sunDir[1]=sinf(moonYaw)*.94f;z.sunDir[2]=.341f;
    }
    const float daylight[3]={1.f,.92f,.78f}, fill[3]={.40f,.48f,.57f}, moonlight[3]={.24f,.36f,.56f};
    const float sunK=storm?.30f:rain?.5f:snow?.62f:1.f;
    for(int k=0;k<3;k++){
        float bounce=flash*(.42f+.08f*k);
        z.sun[k]=(night?moonlight[k]*(moon?.87f:.28f):daylight[k]*sunK)+bounce;
        z.sun2[k]=z.sun[k]*.18f;
        z.ambient[k]=(night?moonlight[k]*.58f:fill[k]*(storm?.68f:rain?.85f:snow?1.18f:1.f))+bounce*.52f;
        z.glowTint[k]=1;
    }
    z.glowThr=.84f;z.glowStr=1.15f;z.gamma=1;z.vignette=false;
    level.setArea(z);
    const float day[]={.55f,.71f,.82f},evening[]={.037f,.075f,.15f},overcast[]={.32f,.415f,.51f},winter[]={.77f,.83f,.88f};
    const float* tint=night?evening:snow?winter:rain?overcast:day;
    float fog[3];for(int i=0;i<3;i++)fog[i]=tint[i]+flash*.19f;
    level.setFog(fog,mist?.024f:snow?.008f:storm?.006f:rain?.004f:.00135f,mist?.97f:.83f);
    int mode=storm?3:snow?2:rain?1:0;
    if(a.game.weatherMode()!=mode)a.rainSampled=false;
    a.game.setSandboxWeather(mode,std::max(64.f,level.bmax[2]+2.f),precipitation==0?.55f:precipitation==1?1.f:1.4f);
}
void Sandbox::choose(App& a,int id){
    auto& g=a.game;
    if(id>=Pistol && id<Crate && id!=Gravity && !hl2){message(a,"Включите мод Half-Life 2 в меню Redux");return;}
    if(held>=0)grab(a,false);
    item=id;
    if(id==Bar)g.selectKatana();
    else if(id>=0){
        const int branch=(id==Pulse||id==Bow||id==Phys)?1:0;
        const int mode=id==Frag?2:id==Slam?4:(id==Shot||id==Magnum)?1:(id==Rocket||id==Bow)?3:0;
        g.selectWeapon(branch);
        if(mode<g.availableModes(branch))g.curMode[branch]=mode;
        g.applyMode();g.switchClip=nullptr;g.switchT=0;
    }
    lastGun=g.curGun;
    g.avatarExternalItem=id>=0;
    lockFire=true;prevFire=false;pull=pullWasDown=false;
    if(id>=0)message(a,std::string(names[id])+(models[id].local?"  /  Source":"  /  Dimobox"));
}
void Sandbox::matrix(const Prop& p,float* m)const{
    const float c=cosf(p.yaw),s=sinf(p.yaw);
    const float t[]={s,-c,0,0,c,s,0,0,0,0,1,0,p.p[0],p.p[1],p.p[2],1};
    memcpy(m,t,sizeof t);
    if(p.type==Drum&&p.tilt>0){
        const float u=cosf(p.tilt),v=sinf(p.tilt),sn=sinf(p.spin),cs=cosf(p.spin);
        const float h=models[Drum].hi[2]*.5f;
        const float r=std::max(models[Drum].hi[0],models[Drum].hi[1]);
        for(int k=0;k<3;k++){
            float y=t[4+k]*u-t[8+k]*v;
            m[8+k]=t[4+k]*v+t[8+k]*u;
            m[k]=t[k]*cs+y*sn;m[4+k]=y*cs-t[k]*sn;
            m[12+k]+=t[8+k]*(h*u+r*v)-h*m[8+k];
        }
    }
}
void Sandbox::box(App& a,Prop& p){
    auto& col=a.level->col;
    float m[16];auto& mesh=models[p.type];
    // A circular shell must not climb up and down the corners of a spinning collision box.
    if(p.type==Drum){auto shell=p;shell.spin=0;matrix(shell,m);}else matrix(p,m);
    for(int k=0;k<3;++k){
        float center=(mesh.hi[k]+mesh.lo[k])*.5f;
        for(int j=0;j<3;++j){
            m[12+j]+=m[k*4+j]*center;
            m[k*4+j]*=std::max(.06f,mesh.hi[k]-mesh.lo[k]);
        }
    }
    if(p.box<0){
        float lo[]={-.5f,-.5f,-.5f},hi[]={.5f,.5f,.5f};
        p.box=col.addBox(m,lo,hi);
    }else col.setBox(p.box,m);
    col.enableBox(p.box,ride!=int(&p-props.data()));
}
bool Sandbox::point(App& a,float* p,float far,float radius){
    const float d[]={cosf(a.pitch)*cosf(a.yaw),cosf(a.pitch)*sinf(a.yaw),sinf(a.pitch)};
    auto& c=a.level->col;
    float t=far;
    if(c.raycast(a.cam,d,far,t)&&c.hitN[2]<.55f)t-=radius+.08f;
    if(t<radius+1.f)return false;
    for(int j=0;j<3;++j)p[j]=a.cam[j]+d[j]*t;
    float z,nz;
    if(!c.groundBelow(p[0],p[1],std::max(p[2]+.35f,a.player.pos[2]+.5f),a.player.pos[2]-16,z,nz)||nz<.57f)return false;
    p[2]=z+.04f;
    if(hypotf(p[0]-a.player.pos[0],p[1]-a.player.pos[1])<radius+.66f)return false;
    float check[]={p[0],p[1],z+radius+.08f},n[3];
    return !c.pushSphere(check,radius,n);
}
int Sandbox::place(App& a,int type){
    if(type<Crate||!loadModel(a,type))return -1;
    for(int i=0;i<int(props.size());i++)if(props[i].type<0){
        Prop p;
        float radius=type>=Catalog?std::clamp(std::max(models[type].hi[0],models[type].hi[1]),.16f,1.55f):.52f;
        if(!point(a,p.p,vehicle(type)?5.8f:4.2f,vehicle(type)?1.38f:radius)){
            message(a,"Нужна свободная площадка");return -1;
        }
        p.type=type;p.box=props[i].box;p.yaw=a.yaw;
        props[i]=p;box(a,props[i]);
        message(a,vehicle(type)?"E  /  Войти в транспорт":type>=Catalog?catalog[type-Catalog].title:"Объект добавлен");
        return i;
    }
    message(a,"Лимит 64 объекта");return -1;
}
void Sandbox::erase(App& a,int id){
    if(id<0||id==ride||props[id].type<0)return;
    if(held==id)held=-1;
    auto& p=props[id];a.level->col.enableBox(p.box,false);p.type=-1;wakeProps();
}
void Sandbox::grab(App& a,bool freeze){
    if(held<0)return;
    auto& p=props[held];
    p.fixed=freeze;
    p.sleep=0;
    if(freeze){memset(p.v,0,12);p.tipRate=p.yawRate=0;}
    held=-1;beam=false;
    if(freeze)message(a,"Объект зафиксирован");
}
void Sandbox::interact(App& a){
    if(held>=0){grab(a,true);return;}
    if(ride>=0){
        auto& p=props[ride];const float r=std::max(.9f,models[p.type].hi[0])+.7f;
        for(int k=0;k<8;k++){
            const float theta=p.yaw+1.57079633f+k*.78539816f;
            float radius=k==0||k==4?r:std::max(r,models[p.type].hi[1]+.9f);
            float x=p.p[0]+radius*cosf(theta),y=p.p[1]+radius*sinf(theta),z,nz,n[3];
            if(!a.level->col.groundBelow(x,y,p.p[2]+1,p.p[2]-2,z,nz)||nz<.65f)continue;
            float f[]={x,y,z+.45f},h[]={x,y,z+1.48f};
            if(a.level->col.pushSphere(f,.36f,n)||a.level->col.pushSphere(h,.36f,n))continue;
            ride=-1;speed=0;box(a,p);third=wasThird;
            a.player.pos[0]=x;a.player.pos[1]=y;a.player.pos[2]=z+.025f;
            memset(a.player.vel,0,12);message(a,"Выход из транспорта");return;
        }
        message(a,"Нет места для выхода");return;
    }
    int id=-1;float best=3.5f;
    for(int i=0;i<int(props.size());++i)if(vehicle(props[i].type)){
        auto& p=props[i];float d=hypotf(p.p[0]-a.player.pos[0],p.p[1]-a.player.pos[1]);
        if(d<best&&fabsf(p.p[2]-a.player.pos[2])<2){id=i;best=d;}
    }
    if(id<0){message(a,"Подойдите к машине");return;}
    auto& p=props[id];
    float dir[]={p.p[0]-a.cam[0],p.p[1]-a.cam[1],p.p[2]+.85f-a.cam[2]},t;
    const float len=sqrtf(dir[0]*dir[0]+dir[1]*dir[1]+dir[2]*dir[2]);
    for(auto& d:dir)d/=std::max(.01f,len);
    if(a.level->col.rayStatic(a.cam,dir,len,t)){message(a,"Проход закрыт");return;}
    ride=id;rideYaw=p.yaw;wasThird=third;third=a.game.vr?vrRideThird:true;speed=0;p.fixed=false;
    a.fly=false;orbit=false;memset(p.v,0,12);p.yawRate=p.steer=0;
    a.level->col.enableBox(p.box,false);
    memcpy(a.player.pos,p.p,12);memset(a.player.vel,0,12);a.yaw=p.yaw;a.pitch=-.15f;
    message(a,"WASD  /  Управление      E  /  Выйти");
}
void Sandbox::drive(App& a,float* wish,float sx,float sy,float dt){
    auto& p=props[ride];
    auto& mesh=models[p.type];
    const bool boat=p.type==Boat;
    const float goal=-sy*(sy<0?(boat?16.f:p.type==Jeep?14.f:17.f):6.f);
    const float accel=speed*goal<0?14.f:fabsf(sy)<.08f?(boat?4.f:8.f):boat?6.f:8.f;
    speed+=std::clamp(goal-speed,-dt*accel,dt*accel);
    p.steer+=std::clamp(-sx*.49f-p.steer,-dt*2.7f,dt*2.7f);
    const float rate=boat?1.20f:1.68f;
    rideYaw+=(p.steer/.49f)*dt*std::clamp(speed*(boat?.19f:.32f),-rate,rate);
    if(!a.game.vr){
        float error=atan2f(sinf(rideYaw-a.yaw),cosf(rideYaw-a.yaw));
        a.yaw+=error*(1.f-expf(-dt*(third?5.8f:9.f)));
    }
    float dir[3]={cosf(rideYaw),sinf(rideYaw),0};
    for(int i=-1;i<=1;i++){
        float o[]={a.player.pos[0]+i*dir[1]*mesh.hi[0]*.85f,a.player.pos[1]-i*dir[0]*mesh.hi[0]*.85f,a.player.pos[2]+.76f};
        float d[]={dir[0]*(speed<0?-1.f:1.f),dir[1]*(speed<0?-1.f:1.f),0},t;
        if(a.level->col.raycast(o,d,mesh.hi[1]+fabsf(speed)*dt,t)&&a.level->col.hitN[2]<.55f){
            speed=0;a.player.vel[0]=a.player.vel[1]=0;break;
        }
    }
    for(int i=0;i<2;++i)wish[i]=dir[i]*speed/17.f;
    a.player.speedMul=17.f/9.f;a.jumpReq=false;a.dashReq=false;a.dashT=0;
}
void Sandbox::tick(App& a,const float* pos,const float* aim,bool fire,float dt){
    if(!active)return;
    Game& g=a.game;
    if(item>=0&&(g.curGun!=lastGun||(!g.vr&&g.katana!=(item==Bar))))choose(a,-1);
    static const char* viewIds[]={"","","pistol","smg1","shotgun","ar2","crossbow","rpg","crowbar","357",
                                  "physcannon","grenade","stunstick","bugbait","slam"};
    g.avatarItemId=(ride<0&&item>=0&&item<Crate)?viewIds[item]:"";
    // In the cockpit the standing legs would cut through the dashboard.
    g.avatarView=(third&&!a.fly)?(ride>=0?3:2):g.vr&&ride>=0?0:1;
    g.avatarExternalItem=item>=0||ride>=0;
    if(!fire)lockFire=false;
    if(open||dt<=0)return;
    auto& c=a.level->col;
    fire=fire&&!lockFire&&ride<0;
    beam=false;
    if(ride>=0){
        auto& v=props[ride];
        if(v.type==Jeep){
            const float distance=(a.player.pos[0]-v.p[0])*cosf(rideYaw)+(a.player.pos[1]-v.p[1])*sinf(rideYaw);
            v.spin=remainderf(v.spin-distance/.425f,6.2831853f);
        }
        memcpy(v.p,a.player.pos,12);v.yaw=rideYaw;
    }
    if((item==Phys||item==Tool)&&fire&&!prevFire){
        float hit;
        if(c.raycast(pos,aim,38.f,hit)&&c.lastBox>=0){
            for(int i=0;i<int(props.size());i++)if(props[i].type>=0&&props[i].box==c.lastBox){
                if(item==Tool){erase(a,i);message(a,"Объект удалён");}
                else{held=i;distance=std::clamp(hit+.3f,2.4f,24.f);props[i].fixed=false;wakeProps();}
                break;
            }
        }
        if(item==Phys&&held<0)message(a,"Наведитесь на созданный объект");
    }
    if(item==Gravity && ride<0){
        const bool impulse=fire&&!prevFire;
        if(held<0 && (impulse || (pull&&!pullWasDown))){
            float t=0;
            if(c.raycast(pos,aim,12.f,t)&&c.lastBox>=0){
                for(int i=0;i<int(props.size());++i){
                    auto& p=props[i];
                    if(p.type<0||vehicle(p.type)||p.fixed||p.box!=c.lastBox)continue;
                    held=i;distance=2.45f;wakeProps();break;
                }
            }
        }
        if(held>=0 && impulse){
            auto& p=props[held];
            grab(a,false);
            for(int j=0;j<3;++j) p.v[j]=aim[j]*19.f;
            p.v[2]+=1.7f;p.sleep=0;wakeProps();
            g.avatarItem.trigger(g.mix);
            message(a,"Гравипушка   /   Импульс");
        }else if(!pull && held>=0)grab(a,false);
        pullWasDown=pull;
    }else if(!fire&&held>=0)grab(a,false);
    prevFire=fire;
    // Game::update resolves shots after this tick. Process the completed shot once next frame.
    if(lastShot!=g.shotCount){
        lastShot=g.shotCount;
        if(ride<0&&!isTool())nudge(a,pos,aim,1.f);
    }
    simulate(a,pos,aim,dt);
}
#include "sandbox_physics.inc"
void Sandbox::camera(App& a,const float* fwd){
    if(!active)return;
    if(!third){
        if(ride>=0&&!a.game.vr&&props[ride].type==Jeep&&!models[Jeep].local){
            const auto& v=props[ride];
            a.cam[0]=v.p[0]-.39f*sinf(v.yaw)-.05f*cosf(v.yaw);
            a.cam[1]=v.p[1]+.39f*cosf(v.yaw)-.05f*sinf(v.yaw);
            a.cam[2]=v.p[2]+1.48f;
        }
        return;
    }
    const float r=ride>=0?6.6f:a.fly?2.75f:3.35f;
    const float back[]={-fwd[0],-fwd[1],-fwd[2]};
    if(ride>=0&&a.game.vr){
        // Keep the chase boom on the centreline and above the fan/roll bar.
        // The headset still owns pitch, roll, stereo and the look direction.
        const auto& p=props[ride];
        memcpy(a.cam,p.p,12);
        a.cam[2]+=std::max(2.55f,models[p.type].hi[2]+.40f);
    }else a.cam[2]+=ride>=0?.56f:a.fly?1.02f-Player::eye:.40f;
    float len=r;
    for(int i=-1;!a.fly&&i<=1;i++){
        float from[]={a.cam[0]+.20f*i*fwd[1],a.cam[1]-.20f*i*fwd[0],a.cam[2]},hit;
        if(a.level->col.raycast(from,back,r,hit))len=std::min(len,std::max(0.f,hit-.24f));
    }
    for(int j=0;j<3;j++)a.cam[j]+=back[j]*len;
}
