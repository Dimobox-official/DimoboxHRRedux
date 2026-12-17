// Called inside Game::update. This skeleton climbs the tower in absolute
// map coordinates. Use the same animated pelvis for aim, culling and hits.
// Ground integration and steering would otherwise move the whole tower rig.
if(std::strcmp(df.name,"boss_building_robot")==0){
    SkinnedModel& model=*models[e.model];
    auto play=[&](const char* name,bool loop){
        if(!e.anim||std::strcmp(e.anim,name)!=0)setAnim(e,name,loop);
    };
    if(e.state==4){
        play("last_death",false);
    }else if(!frozen){
        const int phase=e.hp>df.hp*.66667f?0:e.hp>df.hp*.33333f?1:2;
        const char* rest[]={"climb_idle_01","climb_idle_02","climb_idle_03"};
        const char* shot[]={"fire_01_center","fire_02_center","fire_03_center"};
        const char* climb[]={"climbing_01","climbing_02","climbing_04"};
        if(e.spec!=phase){
            e.spec=phase;e.state=1;e.shotT=3.f;
            play(climb[phase],false);
        }
        const bool moving=e.anim&&std::strcmp(e.anim,climb[phase])==0&&e.clip&&e.animT<e.clip->duration;
        if(!moving){
            if(e.state==5){
                if(!e.attackDone&&e.animT>.48f){
                    e.attackDone=true;
                    enemyFire(e,df,eye,col);
                }
                if(!e.clip||e.animT>=e.clip->duration){e.state=1;e.shotT=df.fireCd;}
            }else if((e.shotT-=dt)<=0&&dist<110.f){
                e.state=5;e.attackDone=false;
                play(shot[phase],false);
            }else play(rest[phase],true);
        }
    }
    const int pelvis=model.bone("pelvis");
    if(e.clip&&pelvis>=0){
        e.clip->sample(e.animT,e.loop,model.sk,pose);
        skinPalette(model.sk,pose,world,pal);
        std::memcpy(e.body.pos,world.data()+size_t(pelvis)*16+12,12);
        e.body.pos[2]-=df.height*.5f;
    }
    continue;
}
