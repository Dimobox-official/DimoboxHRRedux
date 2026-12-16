// The menu and the quick rain/night buttons share a single state machine.
void Sandbox::changeWeather(App& a,int index){
    const bool dark=night,thunder=storm;
    switch(index){
    case 0: rain=!rain||storm;storm=snow=false;break;
    case 1: snow=!snow;rain=storm=false;break;
    case 2: rain=storm=!storm;snow=false;break;
    case 3: night=!night;break;
    case 4: moon=!night||!moon;night=true;break;
    case 5: stars=!night||!stars;night=true;break;
    case 6: mist=!mist;break;
    case 7: precipitation=(precipitation+1)%3;break;
    case 8: night=mist=rain=storm=snow=false;moon=stars=true;precipitation=1;break;
    default:return;
    }
    if(!dark&&night)moonYaw=a.yaw;
    if(storm!=thunder){stormTime=0;flash=0;boltYaw=a.yaw-.27f;}
    weather(a);
    LOGI("weather set: rain=%d snow=%d thunder=%d night=%d moon=%d stars=%d fog=%d density=%d",
        int(rain),int(snow),int(storm),int(night),int(night&&moon),int(night&&stars),int(mist),precipitation);
}
void Sandbox::advanceWeather(App& a,float dt){
    if(!storm||!active||open||dt<=0)return;
    // One subdued pulse per discharge. Use simulation time, shared by both eyes.
    stormTime+=dt;
    if(stormTime>=8.4f){
        stormTime=fmodf(stormTime,8.4f);
        boltYaw=a.yaw+.76f*sinf(a.time*3.13f);
    }
    const float t=stormTime-.48f;
    const float light=(t<0||t>=.82f)?0.f:std::min(t*10.f,1.f)*expf(-4.3f*std::max(0.f,t-.10f));
    if(light!=flash){flash=light;weather(a);}
}

void Sandbox::flyAvatar(App& a,float dt){
    auto& g=a.game;
    if(!orbit||!third)flightYaw=a.yaw;
    orbit=third;
    // The flight position is the orbit anchor. Rotating the camera neither
    // turns the avatar nor changes where the player exits noclip.
    Player pose=a.player;
    memcpy(pose.pos,a.cam,sizeof pose.pos);pose.pos[2]-=Player::eye;
    memset(pose.vel,0,sizeof pose.vel);pose.onGround=true;
    const float facing[]={cosf(flightYaw),sinf(flightYaw),0};
    g.avatarView=third?2:0;
    g.avatarExternalItem=item>=0;
    g.updateFly(a.A,*a.level,pose,a.cam,facing,dt);
}
