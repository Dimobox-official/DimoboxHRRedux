#pragma once
#include "tracking.hpp"
#include "gloves.hpp"
#include <cstdio>
#include <cstdint>

// Inputs in LOCAL space. The game expects components (right, forward, up)
// in a camera frame without roll. Keep the VR origin independent of look pitch.
namespace motion {
using namespace tracking;
inline Vec operator+(Vec a,Vec b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
inline Vec operator-(Vec a,Vec b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
inline Vec operator*(Vec a,float s){return {a.x*s,a.y*s,a.z*s};}
inline float dot(Vec a,Vec b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline float length(Vec a){return std::sqrt(dot(a,a));}
inline Vec unit(Vec v,Vec fallback={0,0,-1}){
    float n=length(v);
    return n>.00001f?v*(1/n):fallback;
}
inline Vec xyz(const VrPose& p){return {p.p[0],p.p[1],p.p[2]};}
inline Vec camera(const VrPose& p,Vec v,float roll){return unroll(rotate(p,v,true),roll);}
inline bool sane(Vec v) { return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z); }
// Orthonormal frame with local -Z along forward, +Y along up.
inline VrPose basis(Vec point,Vec forward,Vec up) {
    Vec z=unit(forward)*-1.f,x=unit(cross(up,z),{1,0,0}),y=cross(z,x);
    float tr=x.x+y.y+z.z;
    VrPose result{{point.x,point.y,point.z},{0,0,0,1},true};
    auto& q=result.q;
    if(tr>0){
        float s=2*std::sqrt(1+tr);
        q[3]=s*.25f;q[0]=(y.z-z.y)/s;q[1]=(z.x-x.z)/s;q[2]=(x.y-y.x)/s;
    }else if(x.x>y.y && x.x>z.z){
        float s=2*std::sqrt(1+x.x-y.y-z.z);
        q[0]=s*.25f;q[3]=(y.z-z.y)/s;q[1]=(y.x+x.y)/s;q[2]=(z.x+x.z)/s;
    }else if(y.y>z.z){
        float s=2*std::sqrt(1+y.y-x.x-z.z);
        q[1]=s*.25f;q[3]=(z.x-x.z)/s;q[0]=(y.x+x.y)/s;q[2]=(z.y+y.z)/s;
    }else{
        float s=2*std::sqrt(1+z.z-x.x-y.y);
        q[2]=s*.25f;q[3]=(x.y-y.x)/s;q[0]=(z.x+x.z)/s;q[1]=(z.y+y.z)/s;
    }
    return result;
}
// CLN/NRG use kGunFront - kGunGrip from vrplay.inc. The imported guns
// have individual handholds, measured in metres from the HVA grip.
struct FrontGrip {
    float reach,height;
    bool vertical=false;
    Vec offset(Vec forward,Vec up) const {return forward*reach+up*height;}
};
inline FrontGrip frontGrip(int slot,int hl2Weapon) {
    switch(hl2Weapon) {
        case 0: return slot==2?FrontGrip{.32f,.02f}:FrontGrip{.33f,-.01f};
        case 3: return {.187f, .002f,true}; // SMG
        case 4: return {.243f, .002f,true}; // AR2
        case 5: return {.342f,-.004f};      // shotgun pump
        case 6: return {.273f,-.014f};      // crossbow
        case 7: return {.153f,-.012f,true}; // RPG
        case 10:return {.226f,-.019f};      // gravity gun
        default:return {};                 // no foregrip
    }
}
inline Vec foregrip(int slot,Vec forward,Vec up,int hl2Weapon=0){
    return frontGrip(slot,hl2Weapon).offset(forward,up);
}
struct Hand {
    Vec pos{},dir{0,0,-1},up{0,1,0};
    bool valid=false,grab=false,fist=false,trigger=false;
    int bits() const { return (valid?1:0)|(grab?2:0)|(fist?4:0)|(trigger?8:0); }
};
struct Feedback {
    unsigned seq=0,shots=0,contact[2]{},lastSelection=0,errors=0;
    int game=0,equipped=-1,health=-1,armor=-1,ammo=-1,heldMask=0,modeMask=0,modeCurrent=0;
    int bladeHidden=0,bladeVisible=1000,gunHidden=0;
    int ammoFraction=0,xpFraction=0,staminaFraction=0;
    int skillPoints=0,terminal=0,achievementSerial=0,achievementIndex=0,achievementStars=0;
    int mainMenu=0,hl2=0,reserve=0,reload=-1,reloadCount=0,emptyCount=0,warned=0,yaw=0,pitch=0;
    bool read(const char *s) {
        char extra=0;
        int n=std::sscanf(s,"%u %d %u %u %u %d %d %d %d %d %u %u %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %c",
            &seq,&game,&shots,&contact[0],&contact[1],&equipped,&health,&armor,&ammo,
            &heldMask,&lastSelection,&errors,&modeMask,&modeCurrent,&bladeHidden,&bladeVisible,&gunHidden,
            &ammoFraction,&xpFraction,&staminaFraction,&skillPoints,&terminal,&achievementSerial,
            &achievementIndex,&achievementStars,&mainMenu,&hl2,&reserve,&reload,&reloadCount,
            &emptyCount,&warned,&yaw,&pitch,&extra);
        return n==34 && (mainMenu==0||mainMenu==1) && !(game&&mainMenu) &&
            hl2>=0 && hl2<WeaponCatalog::limit && reserve>=0 && reload>=-1 && reload<=1000 &&
            reloadCount>=0 && emptyCount>=0 && (warned==0||warned==1) && skillPoints>=0 && terminal>=0 && terminal<=3 && achievementSerial>=0 &&
            achievementIndex>=0 && achievementIndex<=0x03ffffff && achievementStars>=0 && achievementStars<=3 &&
            (achievementIndex ? achievementSerial>0 : achievementStars==0) &&
            staminaFraction>=0 && staminaFraction<=1000 &&
            ammoFraction>=0 && ammoFraction<=1000 && xpFraction>=0 && xpFraction<=1000 &&
            (gunHidden==0||gunHidden==1) && (bladeHidden==0||bladeHidden==1) &&
            !(gunHidden && bladeHidden) && bladeVisible>=0 && bladeVisible<=1000 &&
            modeMask>=0 && modeMask<32 && modeCurrent>=0 && modeCurrent<=5 &&
            (game==0||game==1) && heldMask>=0 && heldMask<=3 &&
            equipped>=-1 && equipped<=3 && health>=-1 && health<=100 &&
            armor>=-1 && armor<=100 && ammo>=-1;
    }
};
// vrplay.inc uses the upper sector as zero and enumerates clockwise.
// On the PC build slots can be locked, so map the radial index back to
// the original 1-based mode number before sending a selection.
inline int arsenalSector(float x,float y,int fallback,int count=WeaponCatalog::builtin) {
    if(count<1 || count>WeaponCatalog::limit) return 0;
    if(!std::isfinite(x)||!std::isfinite(y)||x*x+y*y<.55f*.55f)return fallback;
    return int(std::floor(std::atan2(x,y)*(float(count)/6.28318530718f)+float(count)+.5f))%count;
}
struct Wheel {
    bool down=false,waitCenter=false,moved=false,confirmed=false,cancelled=false;
    int owner=0,modeChoice=0,modeSlot=0;
    unsigned modeId=0;
    float duration=0;
    static int sector(int mask,float x,float y) {
        int slots[5]{},count=0;
        for(int i=0;i<5;++i) if(mask&(1<<i)) slots[count++]=i+1;
        if(!count || x*x+y*y<=.55f*.55f) return 0;
        const float fraction=std::atan2(x,y)/6.28318530718f;
        return slots[int(std::floor(fraction*count+.5f+count))%count];
    }
    void reset(GloveInfo& info) {
        info.wheel=false; info.modeSelected=0;
        down=waitCenter=moved=confirmed=cancelled=false;
    }
    bool step(GloveInfo& info,const VrFrame& f,bool live,float dt) {
        const VrHand& r=f.hand[1];
        const VrHand& h=f.hand[info.mainHand];
        const bool available=live && info.slot>0 && info.slot<=2 && info.modeMask &&
                                h.grip.ok && r.grip.ok;
        moved=confirmed=false;
        if(waitCenter && r.sx*r.sx+r.sy*r.sy<.12f) waitCenter=false;
        if(!r.click) {
            if(!down) return false;
            down=false;
            const bool quick=!info.wheel && !cancelled && r.grip.ok;
            if(info.wheel && available && info.slot==owner && info.modeSelected>0 &&
               (info.modeMask&(1<<(info.modeSelected-1)))) {
                if(info.modeSelected!=info.modeCurrent) {
                    modeChoice=info.modeSelected;modeSlot=owner;++modeId;
                    confirmed=true;
                }
            }
            waitCenter=info.wheel || cancelled;
            info.wheel=false;info.modeSelected=0;
            return quick;
        }
        if(!down) {
            down=true; duration=0; cancelled=false; owner=available?info.slot:0;
        } else duration+=std::clamp(dt,0.f,.1f);
        if(owner && (!available || owner!=info.slot)) cancelled=true;
        if(cancelled || !owner) {info.wheel=false; return false;}
        int choice=sector(info.modeMask,h.sx,h.sy);
        if(!choice && info.mainHand==0) choice=sector(info.modeMask,r.sx,r.sy);
        if(!info.wheel && (duration>=.17f || choice)) {
            info.wheel=true;
            info.modeSelected=info.modeCurrent;
        }
        if(info.wheel && choice && choice!=info.modeSelected) {
            info.modeSelected=choice;moved=true;
        }
        return false;
    }
};
struct Punch {
    Vec previous{};
    bool seen=false,armed=false;
    float cooldown=0;
    unsigned id=0;
    void reset(){ seen=armed=false; }
    void sample(bool fist,Vec pos,float dt){
        cooldown=std::max(0.f,cooldown-dt);
        if(!fist || !sane(pos)){reset();return;}
        if(seen && dt>.0002f && dt<.085f) {
            float speed=length(pos-previous)/dt;
            if(speed<1.3f) armed=true;
            if(speed>2.35f && armed && cooldown<=0){
                armed=false;
                if(speed<12.f){++id;cooldown=.22f;}
            }
        } else armed=false;
        previous=pos;seen=true;
    }
};
// A trigger held while approaching the terminal must never become an accept.
// Wait for release at every transition, including the confirmation dialog.
struct TerminalInput {
    bool blocked=true;
    int state=0,button=0;
    void update(int next,const VrHand& hand,bool trigger) {
        if(next!=state || !hand.grip.ok) blocked=true;
        state=next;
        button=0;
        if(!hand.grip.ok) return;
        if(!trigger && !hand.b1 && !hand.b2) {blocked=false;return;}
        if(!blocked && (state==1 || state==2))
            button=hand.b2?3:trigger?1:hand.b1?2:0;
    }
};
struct Motion {
    GloveInfo info{};
    int hl2=0,hl2Buttons=0;
    bool flat=false;
    TerminalInput terminal;
    int lastNotice=0;
    Punch punches[2]{};
    bool overlay=false,gunOverlay=false;
    Wheel wheel{};
    Hand hands[2]{};
    bool squeezed[2]{},used[2]{},seen[2]{},triggerBlock=true;
    bool previousTip=false,armed=false,swung=false,selected=false;
    int pulseMask=0,swordSide=0,supportFacing=1;
    unsigned selectId=0,swingId=0;
    Vec tip{},center{},lean{};
    float cool=0,selectionTime=0;
    bool centered=false;
    Motion(){info.slot=1;}
    void suspend() {
        for(int i=0;i<2;++i){
            punches[i].reset();
            squeezed[i]=used[i]=seen[i]=false; hands[i]={}; info.nearSlot[i]=0;
        }
        info.twoHand=false; info.heldMask=0; wheel.reset(info);
        info.drawBlade=info.drawGun=false; info.bladeFraction=1.f; info.modeMask=info.modeCurrent=0;
        info.shotAge=10.f;
        info.health=info.armor=info.ammo=-1;
        info.ammoFraction=info.xpFraction=info.staminaFraction=0.f;
        info.skillPoints=info.terminal=info.achievementIndex=info.achievementStars=0;
        hl2=hl2Buttons=info.hl2Weapon=info.selectedId=info.reserve=0;
        info.reloadProgress=-1; info.arsenal=false;
        terminal={};
        triggerBlock=true; previousTip=armed=centered=false; swordSide=0; lean={};
    }
    void accept(const Feedback& msg) {
        info.drawBlade=overlay && msg.equipped==3 && msg.bladeHidden==1;
        info.drawGun=gunOverlay && msg.equipped>0 && msg.equipped<=2 && msg.gunHidden==1;
        info.bladeFraction=msg.bladeVisible*.001f;
        info.heldMask=msg.heldMask;
        info.modeMask=msg.modeMask;info.modeCurrent=msg.modeCurrent;
        info.health=msg.health;info.ammo=msg.ammo;info.armor=msg.armor;
        info.ammoFraction=msg.ammoFraction*.001f; info.xpFraction=msg.xpFraction*.001f;
        info.staminaFraction=msg.staminaFraction*.001f;
        info.skillPoints=msg.skillPoints;
        info.terminal=msg.terminal;
        if(!msg.achievementIndex) {
            info.achievementIndex=0;
            lastNotice=msg.achievementSerial;
        } else if(msg.achievementSerial!=lastNotice) {
            lastNotice=msg.achievementSerial;
            info.achievementIndex=msg.achievementIndex;
            info.achievementStars=msg.achievementStars;
            info.achievementAge=0.f;
        }
        if(info.selectedId!=msg.hl2) {
            info.twoHand=false; triggerBlock=true; previousTip=false;
            info.shotAge=10.f;
        }
        info.selectedId=msg.hl2;
        info.hl2Weapon=info.catalog?info.catalog->model(msg.hl2):(msg.hl2<=13?msg.hl2:0);
        info.reserve=msg.reserve;
        info.reloadProgress=msg.reload<0?-1.f:msg.reload*.001f;
        info.hl2Pitch=msg.pitch*.01f; info.hl2Yaw=msg.yaw*.01f;
        if(info.hl2Weapon) {
            info.drawBlade=msg.hl2==9 || msg.hl2==12;
            info.drawGun=!info.drawBlade;
            info.slot=info.drawBlade?3:1;
            return;
        }
        if(msg.equipped>=0 && (msg.lastSelection==selectId || selectionTime<=0)) {
            if(info.slot!=msg.equipped) {
                info.slot=msg.equipped;
                info.twoHand=false;
                triggerBlock=true;
                previousTip=false;
            }
        }
    }
    static int holster(Vec v,float height){
        Vec slots[3]={{.24f,-height,-.02f},{-.24f,-height,-.02f},{.14f,-.08f,.15f}};
        float best=1;
        int found=0;
        for(int i=0;i<3;++i) {
            Vec delta=v-slots[i];
            if(i<2) delta.y*=.82f;
            float score=length(delta)/(i==2?.235f:.213f);
            if(score<best){best=score;found=i+1;}
        }
        return found;
    }
    void update(const VrFrame& f,float dt,bool interactive,float hipDrop=.69f,float leanLimit=.28f){
        info.shotAge=std::min(info.shotAge+dt,10.f);
        if(info.achievementIndex) info.achievementAge+=dt;
        selected=swung=false;pulseMask=0;
        info.hipDrop=hipDrop;
        cool=std::max(0.f,cool-dt);
        selectionTime=std::max(0.f,selectionTime-dt);
        if(!f.head.ok || !sane(xyz(f.head))) {suspend();return;}
        const Angles a=angles(f.head);
        if(!centered){center=xyz(f.head);centered=true;}
        Vec delta=xyz(f.head)-center;
        const float radius=length(delta);
        if(radius>1.3f){center=xyz(f.head);delta={};}
        else if(radius>leanLimit) delta=delta*(leanLimit/radius);
        lean=camera(f.head,delta,a.roll);
        float c=std::cos(a.yaw/deg),s=std::sin(a.yaw/deg);
        bool press[2]{};
        for(int i=0;i<2;++i){
            const auto& src=f.hand[i];
            Hand& h=hands[i];
            const bool prev=h.trigger;
            h={};
            info.nearSlot[i]=0;
            if(!src.grip.ok || !sane(xyz(src.grip))) {
                seen[i]=squeezed[i]=used[i]=false;
                if(info.mainHand==i) triggerBlock=true;
                continue;
            }
            Vec d=xyz(src.grip)-xyz(f.head);
            if(length(d)>2){seen[i]=false; continue;}
            h.valid=true;
            h.pos=camera(f.head,d,a.roll);
            const auto& pose=src.aim.ok?src.aim:src.grip;
            h.dir=unit(camera(f.head,rotate(pose,{0,0,-1}),a.roll));
            h.up=unit(camera(f.head,rotate(pose,{0,1,0}),a.roll),{0,1,0});
            h.trigger=button(src.trigger,prev);
            if(interactive && !info.hl2Weapon)
                info.nearSlot[i]=holster({c*d.x+s*d.z,d.y,-s*d.x+c*d.z},hipDrop);
            bool next=button(src.squeeze,squeezed[i]);
            press[i]=next && !squeezed[i] && seen[i];
            if(!seen[i] && next) used[i]=true; // no phantom draw when tracking returns
            if(!next) used[i]=false;
            squeezed[i]=next; seen[i]=true;
        }
        if(interactive && !info.hl2Weapon && !wheel.down && !wheel.waitCenter){
            for(int i=0;i<2;++i) {
                int slot=info.nearSlot[i];
                if(!press[i] || !slot || (info.heldMask&(1<<i))) continue;
                info.slot=info.slot==slot && info.mainHand==i?0:slot;
                info.drawBlade=info.drawGun=false;
                info.modeMask=0; info.modeCurrent=0;
                info.mainHand=i;
                ++selectId; selectionTime=1.6f;
                used[i]=true; triggerBlock=true; selected=true;
                pulseMask|=1<<i;
                info.twoHand=false;
                previousTip=armed=false;
                break;
            }
        }
        const int m=info.mainHand,o=1-m;
        Hand &primary=hands[m], &other=hands[o];
        // sword_energetic spans -0.24 .. +0.88 m along model +Y. Keep
        // each fist 5 cm inside the handle, with its midpoint between them.
        constexpr float halfGrip=.12f, bladeLength=.88f, margin=.05f;
        constexpr float maxGap=2*(halfGrip-margin);
        float guard=halfGrip;
        int side=0;
        if(!interactive || !primary.valid || !other.valid || !info.slot ||
           !squeezed[o] || (info.heldMask&(1<<o))) info.twoHand=false;
        if(info.slot==3 && primary.valid) {
            // The blade extends from the hand along grip -Z (Dimobox vrplay).
            primary.dir=unit(camera(f.head,rotate(f.hand[m].grip,{0,0,-1}),a.roll));
            primary.up=unit(camera(f.head,rotate(f.hand[m].grip,{0,1,0}),a.roll),{0,1,0});
        }
        if(interactive && primary.valid && other.valid && info.slot && !(info.heldMask&(1<<o))){
            Vec span=other.pos-primary.pos;
            float distance=length(span);
            bool sword=info.slot==3;
            float k=dot(span,primary.dir);
            float along=std::clamp(k,-halfGrip,halfGrip);
            // The stun baton only has space for one fist. The crowbar
            // supports a second grip on either side of the main hand.
            bool fits=info.hl2Weapon!=12 && distance>.05f && distance<=maxGap+.00001f;
            const auto front=frontGrip(info.slot,info.hl2Weapon);
            float frontDistance=length(span-front.offset(primary.dir,primary.up));
            float snap=info.hl2Weapon?std::min(.14f,front.reach*.62f):.185f;
            float limit=info.hl2Weapon?front.reach+.165f:.565f;
            if(!selected && !wheel.down && press[o] && !used[o] &&
               (sword ? (fits && length(span-primary.dir*along)<.13f)
                      : (front.reach>0 && k>.12f && frontDistance<snap))) {
                info.twoHand=true;used[o]=true;pulseMask|=1<<o;
            }
            if(sword ? !fits : (!front.reach || distance>limit || distance<.11f || k<-.04f)) info.twoHand=false;
            if(info.twoHand && sword) {
                // Choose the end once per squeeze. Twisting the controller
                // past perpendicular must not flip the blade mid-swing.
                side=swordSide ? swordSide : (k<0 ? -1 : 1);
                Vec right=cross(primary.dir,primary.up);
                primary.dir=unit(span)*float(side);
                if(!swordSide){
                    const Vec supportForward=camera(f.head,rotate(f.hand[o].grip,{0,0,-1}),a.roll);
                    supportFacing=dot(primary.dir,supportForward)<0?-1:1;
                }
                Vec up=primary.up-primary.dir*dot(primary.up,primary.dir);
                primary.up=unit(up,unit(cross(right,primary.dir),{0,1,0}));
                guard+=.5f*std::clamp(dot(span,primary.dir),-maxGap,maxGap);
            } else if(info.twoHand) {
                // Point the actual foregrip at the palm. Account for the
                // small vertical offset of the grip on the model.
                Vec alongHands=unit(span);
                Vec right=unit(cross(alongHands,primary.up),cross(primary.dir,primary.up));
                Vec above=unit(cross(right,alongHands),primary.up);
                float tilt=front.height/front.reach;
                primary.dir=unit(alongHands-above*tilt);
                primary.up=unit(cross(right,primary.dir),above);
            }
        }
        for(int i=0;i<2;++i) {
            Hand &h=hands[i];
            h.grab=interactive && h.valid && squeezed[i] && !used[i] &&
                (!info.slot || (i!=m && !info.twoHand));
            h.fist=h.grab && h.trigger;
            // Room-space knuckles are independent of stick turns and head motion.
            const auto& grip=f.hand[i].grip;
            punches[i].sample(h.fist && !wheel.down && !(info.heldMask&(1<<i)),
                xyz(grip)+rotate(grip,{0,0,-.04f}),dt);
        }
        if(!primary.valid || info.nearSlot[m] || selected || wheel.down || wheel.waitCenter || wheel.confirmed) triggerBlock=true;
        else if(!primary.trigger && !other.trigger) triggerBlock=false;
        if(side!=swordSide) previousTip=armed=false;
        swordSide=side;
        if(interactive && info.slot==3 && primary.valid && !info.nearSlot[m]) {
            Vec blade=rotate(f.head,unroll(primary.dir,-a.roll));
            // Unlike the sliding katana, both HVA tools stay fixed on
            // the main grip. Use the actual shaft length for swing speed.
            float reach=info.hl2Weapon==9?.5243f:info.hl2Weapon==12?.4346f:guard+bladeLength;
            Vec now=xyz(f.hand[m].grip)+blade*reach;
            if(previousTip && dt>.0002f && dt<.085f) {
                float speed=length(now-tip)/dt;
                if(speed<1.6f) armed=true;
                if(armed && cool<=0 && speed>3.1f && speed<23.f) {
                    ++swingId; swung=true;cool=.30f;armed=false;
                }
            }
            tip=now; previousTip=true;
        } else previousTip=armed=false;
    }
    // Align the palm hollow with the actual grip. The tracked hand remains
    // authoritative for the weapon centre, while the forehand follows the
    // model's fixed handle instead of floating above it.
    void fitToGun(VrFrame& frame) const {
        int m=info.mainHand,o=1-m;
        if(!info.drawGun || (info.slot!=1 && info.slot!=2) ||
           !frame.head.ok || !frame.hand[m].grip.ok || !hands[m].valid) return;
        float roll=angles(frame.head).roll;
        Vec f=unit(rotate(frame.head,unroll(hands[m].dir,-roll)));
        Vec u=unit(rotate(frame.head,unroll(hands[m].up,-roll)),{0,1,0});
        Vec r=unit(cross(f,u),{1,0,0});
        u=unit(cross(r,f),u);
        Vec p=xyz(frame.hand[m].grip);
        frame.hand[m].aim=basis(p,f,u);
        float rake=info.hl2Weapon==8 || info.hl2Weapon==11 || info.hl2Weapon==13 ? 0.f:.13f;
        frame.hand[m].grip=basis(p,u+f*rake,u*rake-f);
        if(info.hl2Weapon && !rake) frame.hand[m].trigger=1.f; // wrap index around item
        const auto front=frontGrip(info.slot,info.hl2Weapon);
        if(info.twoHand && front.reach && frame.hand[o].grip.ok) {
            Vec point=p+front.offset(f,u);
            Vec down=r*(o?.72f:-.72f)-u*.69f;
            Vec wrist=r*(o?.76f:-.76f)-f*.65f;
            frame.hand[o].grip=front.vertical?basis(point,u,wrist):basis(point,f,down);
        }
    }
    // Fit both fist axes to the same straight hilt as the Redux weapon.
    // Apply after input sampling only. Keep the two grip positions and roll.
    void fitToHandle(VrFrame& frame) const {
        if(info.slot!=3 || !info.twoHand || !swordSide || !frame.head.ok) return;
        const auto axis=rotate(frame.head,unroll(hands[info.mainHand].dir,-angles(frame.head).roll));
        for(int i=0;i<2;++i){
            VrPose& p=frame.hand[i].grip;
            if(!p.ok) continue;
            Vec local=rotate(p,axis*(i==info.mainHand?1.f:float(supportFacing)),true);
            // Shortest rotation from local -Z. At 180 degrees choose local up.
            Vec v{local.y,-local.x,0};
            float w=1-local.z;
            float norm=std::sqrt(dot(v,v)+w*w);
            if(norm<.0001f) {v={0,1,0};w=0;} else {v=v*(1/norm);w/=norm;}
            Vec q{p.q[0],p.q[1],p.q[2]};
            Vec out=q*w+v*p.q[3]+cross(q,v);
            p.q[0]=out.x;p.q[1]=out.y;p.q[2]=out.z;p.q[3]=p.q[3]*w-dot(q,v);
        }
    }
    int encode(char *dst,size_t cap,unsigned seq,bool enabled,float yaw,float pitch,bool aim,Vec ray) const {
        // Decimal, no script evaluation. Basis on the wire is Redux +Y forward, +Z up.
        int n=std::snprintf(dst,cap,"%u %d %.4f %.4f %d %.5f %.5f %.5f %d %d %d %u %u",
            seq,int(enabled),yaw,pitch,int(aim),ray.x,-ray.z,ray.y,
            info.slot,info.mainHand,int(info.twoHand),selectId,swingId);
        for(auto& h:hands){
            if(n<=0||size_t(n)>=cap) return -1;
            int k=std::snprintf(dst+n,cap-n," %d %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f",
                h.bits(),h.pos.x,-h.pos.z,h.pos.y,h.dir.x,-h.dir.z,h.dir.y,h.up.x,-h.up.z,h.up.y);
            if(k<0) return -1;
            n+=k;
        }
        if(n<=0 || size_t(n)>=cap) return -1;
        int k=std::snprintf(dst+n,cap-n," %.5f %.5f %.5f %u %d %d %d %u %u %d %d %d %d %d",lean.x,-lean.z,lean.y,
                            wheel.modeId,wheel.modeChoice,wheel.modeSlot,int(overlay),punches[0].id,punches[1].id,int(gunOverlay),
                            enabled ? terminal.button : 0,enabled ? hl2 : 0,enabled ? hl2Buttons : 0,int(flat));
        return k>0 && size_t(n+k)<cap ? n+k : -1;
    }
};
} // namespace motion

