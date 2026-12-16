// Exercise a real map and its imported meshes. Smoke worlds have no persistent progress.
void Sandbox::testPhysics(App& a){
    auto& c=a.level->col;float look[]={cosf(a.yaw),sinf(a.yaw),0};
    auto step=[&](int count){for(int i=0;i<count;i++)simulate(a,a.cam,look,1.f/60.f);};
    auto spawnTest=[&](int i,int type,float x,float y,float z){
        auto& p=props[i];int id=p.box;p={};p.box=id;p.type=type;p.yaw=0;
        p.p[0]=x;p.p[1]=y;p.p[2]=z;box(a,p);
    };
    float x=a.player.pos[0]+look[0]*5,y=a.player.pos[1]+look[1]*5,z,nz;
    if(!c.groundBelow(x,y,a.player.pos[2]+2,a.player.pos[2]-8,z,nz)){LOGI("physics test: no floor faults=1");return;}
    const float h=models[Crate].hi[2];
    spawnTest(0,Crate,x,y,z+1);
    spawnTest(1,Crate,x,y,z+h+2);
    step(130);
    bool fall=fabsf(props[0].p[2]-z)<.12f;
    bool stack=fabsf(props[1].p[2]-props[0].p[2]-h)<.025f;
    float zero[3]={};Player body{};
    body.pos[0]=x;body.pos[1]=y;body.pos[2]=z+h*2+.72f;
    for(int i=0;i<60;i++)body.update(c,1.f/60,zero,true,false);
    float base=body.pos[2],peak=base;
    for(int i=0;i<88;i++){body.update(c,1.f/60,zero,true,i==0);peak=std::max(peak,body.pos[2]);}
    bool jump=body.onGround&&fabsf(base-z-2*h)<.12f&&fabsf(body.pos[2]-base)<.02f&&peak>base+.45f;
    erase(a,0);step(110);
    bool wake=fabsf(props[1].p[2]-z)<.12f;
    erase(a,1);
    spawnTest(0,Drum,x,y,z+.03f);step(50);
    const float eye[]={x-2,y,z+models[Drum].hi[2]*.63f},ray[]={1,0,0};
    nudge(a,eye,ray,1.08f);step(50);
    const bool tip=props[0].tilt>1.55f;
    const float startY=props[0].p[1]; props[0].v[1]=1.05f;props[0].sleep=0;
    step(200);
    bool roll=fabsf(props[0].spin)>.5f&&fabsf(props[0].p[1]-startY)>.3f;
    bool stop=hypotf(props[0].v[0],props[0].v[1])<.02f;
    erase(a,0);
    spawnTest(0,Crate,x,y,z+.02f);spawnTest(1,Crate,x+2,y,z+.02f);
    props[0].v[0]=5;step(38);
    bool push=props[1].p[0]>x+2.05f;
    LOGI("physics test: fall=%d stack=%d jump=%d wake=%d tip=%d roll=%d stop=%d push=%d faults=%d",fall,stack,jump,wake,tip,roll,stop,push,
        !fall+!stack+!jump+!wake+!tip+!roll+!stop+!push);
}
