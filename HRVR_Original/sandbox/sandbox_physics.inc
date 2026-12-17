// The play area uses metres, z-up. Props share the player's collision world.
// The simulation uses a fixed step and the actual imported dimensions.
namespace cargo {
constexpr float halfPi=1.570796327f;
struct Shape {
    float x,y,z,c,s; // half sizes and horizontal forward (c,s)
    Shape(const Sandbox::Prop& p,const Sandbox::Mesh& mesh){
        x=std::max(.03f,mesh.hi[0]);y=std::max(.03f,mesh.hi[1]);
        z=std::max(.03f,mesh.hi[2]*.5f);c=cosf(p.yaw);s=sinf(p.yaw);
        if(p.type==Sandbox::Drum){
            float r=std::max(x,y),u=cosf(p.tilt),v=sinf(p.tilt);
            x=r;y=r*u+z*v;z=r*v+z*u;
        }
    }
    float support(float dx,float dy)const{
        return fabsf(dx*s-dy*c)*x+fabsf(dx*c+dy*s)*y;
    }
};
static float mobility(int type){
    if(type>=Sandbox::Catalog)return .9f;
    switch(type){
        case Sandbox::Crate:return .83f;
        case Sandbox::Drum:return .65f;
        case Sandbox::Chair:return 1.15f;
        case Sandbox::Cone:return 2.f;
        case Sandbox::Block:return .18f;
        default:return .06f;
    }
}
static void tip(Sandbox::Prop& p,float x,float y,float strength){
    if(p.type!=Sandbox::Drum||p.tilt>.06f||strength<2.1f)return;
    p.yaw=atan2f(y,x);
    p.tipRate=std::min(7.f,2.f+strength*.56f);
    p.sleep=0;
}
static void contact(Sandbox::Prop& a,const Shape& A,Sandbox::Prop& b,const Shape& B,bool handA,bool handB){
    if((a.fixed&&b.fixed)||(a.sleep>.46f&&b.sleep>.46f))return;
    float x=b.p[0]-a.p[0],y=b.p[1]-a.p[1],z=b.p[2]+B.z-a.p[2]-A.z;
    float depth=A.z+B.z-fabsf(z);
    if(depth<-.001f||fabsf(x)+fabsf(y)>1.42f*(A.x+A.y+B.x+B.y))return;
    float n[]={0,0,z>=0?1.f:-1.f};
    for(auto h:{&A,&B})for(int i=0;i<2;++i){
        float u=i?h->s:h->c,v=i?-h->c:h->s,proj=x*u+y*v;
        float overlap=A.support(u,v)+B.support(u,v)-fabsf(proj);
        if(overlap<=0)return;
        if(overlap<depth){depth=overlap;n[0]=proj<0?-u:u;n[1]=proj<0?-v:v;n[2]=0;}
    }
    float wa=a.fixed||handA?0:mobility(a.type),wb=b.fixed||handB?0:mobility(b.type);
    if(n[2]>0&&!handB){b.grounded=true;if(a.grounded)wa=0;}
    if(n[2]<0&&!handA){a.grounded=true;if(b.grounded)wb=0;}
    // A held object stops at a frozen obstacle too.
    if(wa+wb==0){if(handA)wa=1;else if(handB)wb=1;else return;}
    float dv=0;for(int k=0;k<3;++k)dv+=(b.v[k]-a.v[k])*n[k];
    const float correction=std::max(0.f,depth)/(wa+wb);
    const float impulse=std::max(0.f,-dv)*(dv<-1.5f?1.19f:1.f)/(wa+wb);
    for(int k=0;k<3;k++){
        a.p[k]-=n[k]*correction*wa;b.p[k]+=n[k]*correction*wb;
        a.v[k]-=n[k]*impulse*wa;b.v[k]+=n[k]*impulse*wb;
    }
    if(dv<-.6f||depth>.01f){a.sleep=b.sleep=0;}
    if(!n[2]&&dv<-1.f){
        float twist=std::clamp(x*n[1]-y*n[0],-.45f,.45f)*impulse;
        a.yawRate+=twist*wa;b.yawRate+=twist*wb;
        if(wa)tip(a,-n[0],-n[1],impulse*wa);
        if(wb)tip(b,n[0],n[1],impulse*wb);
    }
}
}
void Sandbox::nudge(App& a,const float* pos,const float* aim,float force){
    auto& col=a.level->col;float hit;
    if(!col.raycast(pos,aim,item==Bar?2.45f:84.f,hit)||col.lastBox<0)return;
    for(auto& p:props)if(p.type>=Crate&&p.box==col.lastBox&&!p.fixed){
        float x=pos[0]+aim[0]*hit-p.p[0],y=pos[1]+aim[1]*hit-p.p[1];
        const float k=force*cargo::mobility(p.type)*(item==Shot?7.2f:item==Bar?6.6f:4.3f);
        for(int j=0;j<3;j++)p.v[j]+=k*aim[j];
        p.v[2]+=k*.14f;
        p.yawRate+=std::clamp((x*aim[1]-y*aim[0])*k*1.6f,-4.f,4.f);
        cargo::tip(p,aim[0],aim[1],k);wakeProps();
        break;
    }
}
void Sandbox::simulate(App& a,const float* pos,const float* aim,float dt){
    using cargo::Shape;
    auto& col=a.level->col;
    int ids[64],count=0;
    for(int i=0;i<int(props.size());i++)if(props[i].type>=Crate&&i!=ride)ids[count++]=i;
    if(!count){clock=0;return;}
    // Spring target is clamped by the first occluder. Never pull through a wall.
    float target[3]{};
    if(held>=0){
        auto& p=props[held];const Shape shape(p,models[p.type]);
        col.enableBox(p.box,false);
        float len=distance,t,extent=shape.support(aim[0],aim[1])+shape.z*fabsf(aim[2]);
        if(col.raycast(pos,aim,distance+extent,t))len=std::min(len,t-extent-.05f);
        col.enableBox(p.box,true);
        if(len<.82f)grab(a,false);
        else{
            for(int k=0;k<3;k++)target[k]=pos[k]+aim[k]*len;
            target[2]-=shape.z;beam=true;
        }
    }
    constexpr float step=1.f/90.f;
    clock=std::min(clock+dt,.1f);
    while(clock+1e-7f>=step){
        clock-=step;
        for(int slot=0;slot<count;slot++){
            int i=ids[slot];auto& p=props[i];
            if(p.fixed)continue;
            const auto& mesh=models[p.type];
            const bool hand=i==held;
            if(hand){
                p.sleep=0;p.yawRate=turn;
                for(int k=0;k<3;k++)p.v[k]=std::clamp((target[k]-p.p[k])*12.f,-15.f,15.f);
            }
            if(p.sleep>.46f)continue;
            const float bottom=p.p[2];
            if(!hand)p.v[2]=std::max(-24.f,p.v[2]-18.f*step);
            p.yaw+=std::clamp(p.yawRate,-7.f,7.f)*step;
            if(p.type==Drum&&p.tipRate>0&&!hand){
                p.tipRate+=sinf(p.tilt)*step*9.f;
                p.tilt=std::min(cargo::halfPi,p.tilt+step*p.tipRate);
                if(p.tilt>=cargo::halfPi)p.tipRate=0;
            }
            const Shape sh(p,mesh);
            // Sweep three parallel rays at the leading face for each moving axis.
            for(int k=0;k<2;k++){
                float move=p.v[k]*step;
                if(fabsf(move)<.00001f)continue;
                float dir[3]={};dir[k]=move<0?-1.f:1.f;
                float ext=sh.support(dir[0],dir[1]),across=sh.support(dir[1],dir[0]);
                float allowed=fabsf(move);
                for(float side:{0.f,-.76f,.76f}){
                    float o[]={p.p[0],p.p[1],bottom+sh.z},t;
                    o[1-k]+=across*side;
                    if(col.rayStatic(o,dir,ext+allowed+.003f,t)&&fabsf(col.hitN[2])<.7f)
                        allowed=std::min(allowed,std::max(0.f,t-ext-.003f));
                }
                if(allowed+.0001f<fabsf(move))p.v[k]*=-.18f;
                p.p[k]+=dir[k]*allowed;
            }
            p.grounded=false;
            const float dz=p.v[2]*step;
            float limit=fabsf(dz),dir[]={0.f,0.f,dz>0?1.f:-1.f};
            for(int corner=-1;corner<4;corner++){
                float x=corner<0?0:sh.x*(corner&1?.82f:-.82f),y=corner<0?0:sh.y*(corner&2?.82f:-.82f);
                float o[]={p.p[0]+sh.s*x+sh.c*y,p.p[1]-sh.c*x+sh.s*y,bottom+sh.z},t;
                if(col.rayStatic(o,dir,sh.z+limit+.006f,t)&&fabsf(col.hitN[2])>.44f){
                    limit=std::min(limit,std::max(0.f,t-sh.z-.002f));
                    if(dz<=0)p.grounded=true;
                }
            }
            p.p[2]+=dir[2]*limit;
            if(limit+.0001f<fabsf(dz)){
                if(!hand&&dz<0&&p.v[2]<-3.1f){
                    cargo::tip(p,p.v[0],p.v[1],hypotf(p.v[0],p.v[1]));
                    p.v[2]*=-.19f;
                }else p.v[2]=0;
            }
        }
        // Three sequential impulse passes keep stacked boxes stable.
        for(int pass=0;pass<3;pass++)for(int l=0;l<count;l++){
            int i=ids[l];auto& p=props[i];const Shape A(p,models[p.type]);
            for(int r=l+1;r<count;r++){
                int j=ids[r];auto& q=props[j];
                if((p.fixed||p.sleep>.46f)&&(q.fixed||q.sleep>.46f))continue;
                if(fabsf(p.p[0]-q.p[0])+fabsf(p.p[1]-q.p[1])>12.f)continue;
                cargo::contact(p,A,q,Shape(q,models[q.type]),i==held,j==held);
            }
        }
        for(int slot=0;slot<count;slot++){
            int i=ids[slot];auto& p=props[i];
            if(p.fixed)continue;
            Shape sh(p,models[p.type]);
            float dx=p.p[0]-a.player.pos[0],dy=p.p[1]-a.player.pos[1],dist=hypotf(dx,dy);
            // The top face belongs to the walking surface, never to the push volume.
            if(!a.fly&&dist>.0001f&&a.player.pos[2]+.16f<p.p[2]+2*sh.z&&a.player.pos[2]+1.72f>p.p[2]){
                dx/=dist;dy/=dist;
                float depth=sh.support(dx,dy)+Player::radius-dist;
                if(depth>0){
                    float approach=a.player.vel[0]*dx+a.player.vel[1]*dy;
                    float dv=std::max(0.f,approach*.55f-p.v[0]*dx-p.v[1]*dy);
                    if(dv>.01f||i==held){
                        p.sleep=0;
                        p.v[0]+=dx*dv;p.v[1]+=dy*dv;
                        if(i==held){p.p[0]+=dx*depth;p.p[1]+=dy*depth;}
                    }
                }
            }
            if(i==held||p.sleep>.46f)continue;
            const bool rolling=p.type==Drum&&p.tilt>1.5f;
            if(p.grounded){
                float side=p.v[0]*sh.s-p.v[1]*sh.c,forward=p.v[0]*sh.c+p.v[1]*sh.s;
                const float brake=(rolling?.52f:4.9f)*step;
                side-=std::clamp(side,-brake,brake);
                forward-=std::clamp(forward,-step*4.9f,step*4.9f);
                if(rolling)p.spin+=side*step/sh.x;
                p.v[0]=side*sh.s+forward*sh.c;p.v[1]=-side*sh.c+forward*sh.s;
                p.yawRate*=.91f;
            }
            if(p.grounded&&hypotf(p.v[0],p.v[1])<.012f&&fabsf(p.v[2])<.02f&&fabsf(p.yawRate)<.04f&&!p.tipRate)
                p.sleep+=step;
            else p.sleep=0;
        }
    }
    for(int slot=0;slot<count;slot++){
        int i=ids[slot];auto& p=props[i];
        if(p.p[2]<a.level->bmin[2]-12.f){erase(a,i);continue;}
        if(!p.fixed&&p.sleep<.5f)box(a,p);
        if(i==held){memcpy(beamEnd,p.p,12);beamEnd[2]+=Shape(p,models[p.type]).z;}
    }
}
#ifdef HR_PC
#include "sandbox_physics_test.inc"
#endif
