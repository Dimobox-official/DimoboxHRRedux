// PC test uses the same hit regions as the Android touch menu.
#ifdef HR_PC
static void testSandboxWeather(App& a,int frame){
    Sandbox& sb=a.sb;
    static int rain=0,snow=0,storm=0,flight=0;
    static float anchor[3],heading=0;
    static bool menu=false,moon=false,clear=false,orbit=false,flash=false,dry=false;
    const auto shot=[](const char* name){
#ifdef _WIN32
        extern void pcTestShot(const char*);
        pcTestShot(name);
#endif
    };
    if(frame==0){
        sb.toggle(a);
        SbLayout layout(a.W,a.H);
        sb.tap(a,layout.x+layout.tab*.45f,layout.y+layout.h*(.184f+6.5f*sbTabPitch));
        menu=sb.tab==6;
        a.pitch=.10f;
    }
    if(frame==2){
        shot("weather");
        SbLayout layout(a.W,a.H);
        sb.tap(a,layout.x+layout.tab+layout.gap+layout.step*.5f,layout.y+layout.h*.26f);
        menu&=sb.rain&&sb.open;
        sb.toggle(a);
    }
    if(frame==16){
        rain=a.game.weatherDrawn();shot("rain");sb.action(a,1);
    }
    if(frame==34){
        snow=a.game.weatherDrawn();dry=!a.game.rainEnabled()&&a.rainExposure==0.f;
        shot("snow");sb.action(a,1);sb.action(a,4);a.pitch=.23f;
    }
    if(frame==39){
        moon=sb.night&&sb.moon&&sb.stars&&sb.sky;shot("moon");sb.action(a,2);
    }
    if(frame==57){
        flash=sb.flash>.6f;storm=a.game.weatherDrawn();shot("storm");
    }
    if(frame==65){sb.action(a,8);a.pitch=0;}
    if(frame==68){
        clear=!sb.night&&!sb.mist&&!sb.storm&&!sb.snow&&!sb.rain&&!sb.flash&&!a.game.weatherMode()&&!a.game.weatherDrawn();
        sb.third=true;toggleNoclip(a);a.cam[2]+=1.75f;memcpy(anchor,a.cam,12);
        heading=a.yaw;sb.noticeTo=0;sb.action(a,1);
    }
    if(frame==74){shot("orbitBack");a.yaw+=3.14159265f;}
    if(frame==90){
        flight=a.game.weatherDrawn();
        orbit=sb.orbit&&a.game.avatarView==2&&a.game.hasBodyPose()&&fabsf(sb.flightYaw-heading)<.005f&&
            !memcmp(anchor,a.cam,12);
        shot("orbitFront");sb.third=false;
    }
    if(frame==94){
        orbit&=a.game.avatarView==0;sb.third=true;
    }
    if(frame==99){
        toggleNoclip(a);
        orbit&=!a.fly&&fabsf(a.player.pos[2]+Player::eye-anchor[2])<.001f&&
            hypotf(a.player.pos[0]-anchor[0],a.player.pos[1]-anchor[1])<.001f;
        sb.action(a,8);
        LOGI("weather test: menu=%d rain=%d snow=%d dry=%d storm=%d flash=%d moon=%d clear=%d orbit=%d flight=%d ok=%d",
            menu,rain,snow,dry,storm,flash,moon,clear,orbit,flight,
            int(menu&&rain>0&&snow>0&&dry&&storm>0&&flash&&moon&&clear&&orbit&&flight>0));
    }
}
#endif
