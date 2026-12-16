// HR_TEST_UI=drive, PC smoke only. Call after the rendered frame. Frame 23
// reports the result. Render cadence is independent of the fixed input steps.
#ifdef HR_PC
static void testSandboxDrive(App& a,int frames){
    constexpr int stride=8;
    if(frames<0||frames>=stride*3)return;
    const int index=frames/stride,phase=frames%stride;
    static constexpr const char* labels[]={"boat","jeep","buggy"};
    static constexpr int kinds[]={Sandbox::Boat,Sandbox::Jeep,Sandbox::Car};
    auto& sb=a.sb;
    struct Result {
        int id=-1;
        bool placed=false,boarded=false,camera=false,nose=false,forward=false,right=false,reverse=false,exited=false;
        float metres=0,back=0,turn=0,alignment=0,behind=0;
    };
    static Result result;
    static int passed=0;
    static Player start;
    static float yaw=0,pitch=0;
    static bool third=false;
    if(frames==0){
        passed=0;start=a.player;yaw=a.yaw;pitch=a.pitch;third=sb.third;
    }
    if(!a.level||!a.level->ready()||!sb.active){
        if(!phase)LOGI("drive test: vehicle=%s ok=0 reason=not-in-sandbox",labels[index]);
        if(frames==3*stride-1)LOGI("drive test: passed=%d/3",passed);
        return;
    }
    auto& col=a.level->col;
    auto eye=[&](){
        memcpy(a.cam,a.player.pos,12);
        a.cam[2]+=Player::eye;
    };
    auto forward=[&](float* aim){
        aim[0]=cosf(a.pitch)*cosf(a.yaw);
        aim[1]=cosf(a.pitch)*sinf(a.yaw);
        aim[2]=sinf(a.pitch);
    };
    auto run=[&](int count,float sx,float sy){
        constexpr float step=1.f/30.f;
        for(int i=0;i<count&&sb.ride==result.id;++i){
            float wish[2]{},aim[3];
            sb.drive(a,wish,sx,sy,step);
            a.player.update(col,step,wish,true,false);
            eye();forward(aim);
            sb.tick(a,a.cam,aim,false,step);
        }
    };
    auto reset=[&](){
        a.player=start;a.yaw=yaw;a.pitch=pitch;eye();
        a.kF=a.kB=a.kL=a.kR=false;
        sb.third=third;
    };
    if(phase==0){
        result=Result{};
        if(sb.ride>=0 || sb.open || a.fly)return;
        reset();sb.third=false;a.pitch=0;
        const int kind=kinds[index];
        if(sb.models[kind].parts.empty())return;
        // Find a flat, unobstructed stretch. Never disable a map collision
        // or synthesize the vehicle transform to make the assertions pass.
        for(int attempt=0;attempt<16;++attempt){
            a.yaw=yaw+attempt*.392699082f;
            float p[3];
            if(!sb.point(a,p,5.8f,1.38f))continue;
            const float dx=cosf(a.yaw),dy=sinf(a.yaw);
            bool clear=true;
            for(float d:{-2.f,2.f,4.f,6.f}){
                float ground,nz;
                if(!col.groundBelow(p[0]+dx*d,p[1]+dy*d,p[2]+.45f,p[2]-.5f,ground,nz)||
                   nz<.93f||fabsf(ground-p[2])>.25f){clear=false;break;}
            }
            if(!clear)continue;
            float o[]={p[0],p[1],p[2]+.76f},dir[]={dx,dy,0},t;
            if(col.rayStatic(o,dir,6.f,t))continue;
            result.id=sb.place(a,kind);
            if(result.id>=0)break;
        }
        if(result.id<0)return;
        auto& car=sb.props[result.id];
        result.placed=car.type==kind&&col.boxOn(car.box);
        float m[16];sb.matrix(car,m);
        const float side=std::max(fabsf(sb.models[kind].lo[0]),fabsf(sb.models[kind].hi[0]))+.75f;
        for(float sign:{1.f,-1.f}){
            const float x=car.p[0]+sign*side*m[0],y=car.p[1]+sign*side*m[1];
            float ground,nz;
            if(!col.groundBelow(x,y,car.p[2]+.5f,car.p[2]-.5f,ground,nz)||nz<.7f)continue;
            float body[]={x,y,ground+1.f},normal[3];
            if(col.pushSphere(body,Player::radius,normal))continue;
            a.player.pos[0]=x;a.player.pos[1]=y;a.player.pos[2]=ground;
            eye();sb.interact(a);
            if(sb.ride>=0)break;
        }
        result.boarded=sb.ride==result.id&&sb.third&&!col.boxOn(car.box);
        sb.noticeTo=0;
        return;
    }
    if(result.boarded&&sb.ride==result.id){
        auto& car=sb.props[result.id];
        float m[16];sb.matrix(car,m); // X is right, positive local Y is the nose.
        const float x=car.p[0],y=car.p[1];
        auto along=[&](){return (car.p[0]-x)*m[4]+(car.p[1]-y)*m[5];};
        if(phase==1){
            result.alignment=m[4]*cosf(sb.rideYaw)+m[5]*sinf(sb.rideYaw);
            result.nose=result.alignment>.999f&&fabsf(m[6])<.001f&&m[0]*m[5]-m[1]*m[4]>.999f;
            run(18,0,-1);
            result.metres=along();
            result.forward=result.metres>.4f&&sb.speed>0&&
                hypotf(car.p[0]-a.player.pos[0],car.p[1]-a.player.pos[1])<.01f;
        }else if(phase==2){
            float aim[3];eye();forward(aim);sb.camera(a,aim);
            result.behind=(x-a.cam[0])*m[4]+(y-a.cam[1])*m[5];
            const float look=m[4]*aim[0]+m[5]*aim[1];
            result.camera=sb.third&&result.behind>1.f&&look>.90f&&a.cam[2]>car.p[2]&&a.game.avatarView==3;
            eye();
        }else if(phase==3){
            run(8,1,-1);
            float turned[16];sb.matrix(car,turned);
            result.turn=m[0]*turned[4]+m[1]*turned[5];
            result.right=result.turn>.05f&&along()>0;
        }else if(phase==4){
            // Capture the actual backbuffer rendered after steering, before
            // braking. This also exposes a reversed imported mesh visually.
#ifdef _WIN32
            extern void pcTestShot(const char*);
            pcTestShot(labels[index]);
#endif
            sb.third=false;
            run(26,0,0);
        }else if(phase==5){
#ifdef _WIN32
            extern void pcTestShot(const char*);
            pcTestShot((std::string(labels[index])+"Cab").c_str());
#endif
            sb.third=true;
            run(24,0,1);
            result.back=-along();
            result.reverse=result.back>.4f&&sb.speed<0;
        }else if(phase==6){
            run(25,0,0);
            sb.interact(a);
            result.exited=sb.ride<0&&!sb.third&&col.boxOn(car.box)&&
                hypotf(car.p[0]-a.player.pos[0],car.p[1]-a.player.pos[1])>Player::radius;
        }
    }
    if(phase==stride-1){
        const auto& r=result;
        const bool ok=r.placed&&r.boarded&&r.camera&&r.nose&&r.forward&&r.right&&r.reverse&&r.exited;
        passed+=ok;
        LOGI("drive test: vehicle=%s placed=%d boarded=%d camera=%d nose=%d forward=%d right=%d reverse=%d exit=%d advance_m=%.2f reverse_m=%.2f right_dot=%.3f nose_dot=%.3f camera_behind_m=%.2f ok=%d",
            labels[index],r.placed,r.boarded,r.camera,r.nose,r.forward,r.right,r.reverse,r.exited,
            r.metres,r.back,r.turn,r.alignment,r.behind,ok);
        // Tear down only the current case, even after a failed exit.
        if(r.id>=0){
            if(sb.ride==r.id){sb.ride=-1;sb.speed=0;}
            sb.erase(a,r.id);
        }
        reset();sb.noticeTo=0;
        if(index==2)LOGI("drive test: passed=%d/3",passed);
    }
}
#endif
