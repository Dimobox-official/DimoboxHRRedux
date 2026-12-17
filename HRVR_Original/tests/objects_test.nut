// Standalone Squirrel 2 physics mock. No actual game objects are moved.
local vr = ::dimoboxXR;
local before = ::CEntity;
::EObjectType <- { TYPE_DESTRUCTABLE=1, TYPE_AGENT=2 };
::EPhysicsLayer <- { All_Visibility=9, EPL_LevelStatic=8, EPL_LevelStaticObstacles=65536,
                    All_LevelGeometryAndCreatures=1141189150 };
::CPhysicsContactInfo <- {
    OIDHit=function(hit){ return hit.oid; }, HitPos=function(hit){ return hit.point; },
    EntityHit=function(hit){ return hit.entity; }, BoneHit=function(hit){ return 6; }
};
local physics = { visible=true, deleted=false, wall=false, pinned=false,
    attachedTo=0, mass=2.0, count=0, kind=1, center=::Vector(0,0.5,0), vel=::Vector(),
    GetAgent=function(){ return 12; }, GetId=function(){ return 3; },
    GetCenterOfMass=function(){ return center; } };
::CEntity = {
    GetById=function(id) : (physics) { return !physics.deleted && id==3 ? physics : null; },
    IsNull=function(e){ return e==null; },
    GetIsPinned=function(e){ return e.pinned; },
    GetParentEntityId=function(e){ return e.attachedTo; },
    GetMass=function(id,bone) : (physics){ assert(id==3 && bone==-1); return physics.mass; },
    GetVelocity=function(e){ return e.vel; },
    SetVelocity=function(e,x,y,z){ e.count++; e.vel=::Vector(x,y,z); }
};
::QPhysic <- {
    FindObjectsInRange=function(cb,x,y,z,inner,range,ignore) : (physics) {
        assert(ignore==4 && inner==0);
        cb(0,4,0,-1);
        if (physics.center.Distance(::Vector(x,y,z))<=range) cb(physics.kind,12,3,-1);
    },
    Trace=function(x,y,z,a,b,c,mask,flag) : (physics) {
        return {Hit=(mask==9 ? !physics.visible : physics.wall),oid=-1,
                point=::Vector(x+a,y+b,z+c)*0.5};
    }
};
local u = { qm_Usable=12, qm_UsableButCannot=false, qm_CurrentlyUsed=-1, uses=0,
    AllowUse=function(){return true;}, SetCurrentlyUsed=function(oid){ qm_CurrentlyUsed=oid; uses++; } };
local prop = { qm_PhysicsSystem=true, qm_Activated=true, qm_SubEntityList={[3]=true},
    distance=0.1, IsOfType=function(t){return t==1;},
    NearestBoundingBoxBorder=function(p,expand){return distance;} };
local world = { qm_CachedCameraPos=::Vector(), qm_CachedCameraOrientation=::Quaternion(0,0,0),
    GetById=function(id) : (prop) {return id==12 ? prop : null;},
    GetUser=function() : (u) {return u;} };
local pc={id=4};
local l={valid=true,pos=::Vector(0,0.4,0),dir=::Vector(0,1,0),grab=false,trigger=false,fist=false};
local r=clone l;
local input={slot=0,mainHand=1,twoHand=false,hands=[l,r],swingId=0,punchL=0,punchR=0};
local time={now=100.0};
local tick=function(dt=0.02) : (vr,world,pc,input,time) {
    time.now+=dt;
    vr.objects(world,pc,input,time.now);
    assert(!vr.objectError);
};
vr.objects(world,pc,null,time.now);
local haptic=vr.contactL;
// Both hands compete for the same object. Exactly one can own it.
l.grab=true; r.grab=true; tick();
assert(vr.heldMask==1 && vr.contactL==haptic+1 && physics.vel.Y<0);
l.pos=::Vector(0,0.6,0); tick();
assert(physics.vel.Y>0 && physics.vel.Length()<=7.01);
l.pos=::Vector(0,0.7,0); l.grab=false; tick();
assert(vr.heldMask==0 && physics.vel.Y>0 && physics.vel.Length()<=8.01);
r.grab=false; tick();
r.grab=true; tick();
assert(vr.heldMask==2);
r.valid=false; tick();
assert(vr.heldMask==0 && physics.vel.LengthSq()==0);
r.valid=true; r.grab=false; tick();
// A grip press 20 cm away from the prop should leave room to close a fist.
l.grab=true; tick(); assert(vr.heldMask==0);
l.pos=::Vector(0,0.54,0); l.grab=false; tick();
// A stale or inaccessible object cannot receive a new movement command.
local tries=physics.count;
foreach (test in [["pinned",true],["attachedTo",19],["mass",35.0],["deleted",true],
                  ["visible",false],["kind",0]])
{
    local old=physics[test[0]];
    physics[test[0]]=test[1];
    l.grab=true; tick(); assert(vr.heldMask==0);
    l.grab=false; tick();
    physics[test[0]]=old;
}
assert(physics.count==tries);
l.grab=true; tick();
assert(vr.heldMask==1);
physics.deleted=true; tick();
assert(vr.heldMask==0 && physics.count==tries+1);
physics.deleted=false; l.grab=false; tick();
l.grab=true; tick(); tick(0.27);
assert(vr.heldMask==0 && physics.vel.LengthSq()==0);
vr.objects(world,pc,null,time.now);
// A fist pushes a prop once, with a cooldown, without acquiring it.
l.pos=::Vector(0,0.3,0); l.fist=true; l.trigger=true;
haptic=vr.contactL; tick();
l.pos=::Vector(0,0.47,0); input.punchL++; tick();
assert(vr.heldMask==0 && vr.contactL==haptic+1 && physics.vel.Y>0);
l.pos=::Vector(0,0.57,0); tick();
assert(vr.contactL==haptic+1);
l.valid=false; tick();
// Blade hits a prop on the middle of the blade, then touches a static wall.
input.slot=3; haptic=vr.contactR;
r.pos=::Vector(-0.2,0.1,0); tick();
r.pos=::Vector(0,0.1,0); input.swingId++; tick();
assert(vr.contactR==haptic+1 && physics.vel.X>0);
physics.wall=true; physics.pinned=true;
tick(0.12); tick(0.10);
r.pos=::Vector(0.1,0.1,0); input.swingId++; tick();
assert(vr.contactR==haptic+2);
assert(::fabs(vr.bladeStop-0.5)<0.001);
// A support-hand change can move the blade tip without a real strike.
// Check both sides, release and loss of tracking against a solid wall.
tick(0.12); tick(0.10);
assert(vr.objectHands[1].tip.Distance(::Vector(0.1,1.10,0)) < 0.0001);
l.valid=true; l.trigger=false; l.fist=false;
l.pos=::Vector(0.1,-0.04,0); input.twoHand=true; tick();
assert(vr.objectHands[1].tip.Distance(::Vector(0.1,1.03,0)) < 0.0001);
input.twoHand=false; tick();
l.pos=::Vector(0.1,0.24,0); input.twoHand=true; tick();
assert(vr.objectHands[1].tip.Distance(::Vector(0.1,1.17,0)) < 0.0001);
l.valid=false; input.twoHand=false; tick();
assert(vr.contactR==haptic+2);
// A prop near the tip, outside the old 78 cm reach, should move.
physics.wall=false; physics.pinned=false; physics.center=::Vector(0.16,1.10,0);
r.pos=::Vector(0.16,0.1,0); input.swingId++; tick();
assert(vr.contactR==haptic+3 && physics.vel.X>0);
assert(vr.bladeStop==1.0);
// A nearby trigger press can operate an already-usable switch exactly once.
input.slot=0; r.pos=::Vector(0,0.4,0); tick(); tick();
r.trigger=true; tick(); tick();
assert(u.uses==1);
u.qm_CurrentlyUsed=-1; u.qm_UsableButCannot=true;
r.trigger=false; tick(); r.trigger=true; tick();
assert(u.uses==1);
u.qm_UsableButCannot=false; prop.distance=0.31;
r.trigger=false; tick(); r.trigger=true; tick();
assert(u.uses==1);
u.qm_CurrentlyUsed=null; prop.distance=0.11;
r.trigger=false; tick(); r.trigger=true; tick();
assert(u.uses==2);
// With a quarter turn, local forward becomes world +X. Dropping the
// connection must release the prop even if the grip stays squeezed.
physics.wall=false; physics.pinned=false;
world.qm_CachedCameraPos=::Vector(20,10,2);
world.qm_CachedCameraOrientation=::Quaternion(90,0,0);
physics.center=::Vector(20.5,10,2);
r.trigger=false; tick(); tick();
r.grab=true; tick();
assert(vr.heldMask==2 && physics.vel.X<0);
vr.objects(world,pc,null,time.now);
assert(vr.heldMask==0 && physics.vel.LengthSq()==0);

// Use a thin target on the plane X=0. Only an interior swept path can
// hit it with the blade travelling sideways between the two poses.
::EDamageType <- { KATANA=0x100001, IMPACT_MELEE=0x401 };
::EForceType <- { POINT=1 };
::QDamageInfo <- function(d,type,id,mult,extra) {
    assert(id==4 && mult==1.0);
    return {Damage=d,Type=type,Extra=extra};
};
::CForceInfo <- function(mode,x,y,z,a,b,c,entity,bone) {
    assert(mode==1 && bone==6 && entity!=null && ::fabs(a)<0.001);
    return ::Vector(x,y,z);
};
local target={qm_Activated=true, alive=true, hostile=true, hits=0, damage=null, impulse=null,
    IsOfType=function(t){ return t==2; },
    HasTag=function(tag){ return tag=="enemy" && hostile; },
    IsDying=function(){ return !alive; },
    ApplyDamage=function(d,f,nonPC) { assert(nonPC); hits++; damage=d; impulse=f; } };
local game={ qm_Equipped=true, qm_WeaponModeActive=[-1,-1], blocked=false, oid=33,
    GetWeapon=function(){return this;}, GetSlot=function(){return "W3";}, GetId=function(){return 44;},
    GetStats=function(){return this;},
    GetCounter=function(s){assert(s=="KatanaDmgMult"); return 1.25;},
    GetCurrentModeIndex=function(n){return n;}, GetMode=function(n){return this;},
    GetModeStats=function(mode){return this;},
    GetStatMod=function(s){return 0.0;}, GetStatMult=function(s){return 1.0;},
    CalculateStat=function(s,mod=0,mult=1){return s=="Damage" ? 30.0 : 50.0;}
};
u.qm_Usable=-1;
u.qm_WeaponNonvisible <- false;
u.qm_WeaponIsUnHolster <- true;
u.AllowFire <- function(){return true;};
u.IsWeaponHolstered <- function(){return false;};
world.GetPC <- function() : (game){return game;};
world.GetById=function(id) : (target,prop){return id==33 ? target : (id==12 ? prop : null);};
::QPhysic.Trace=function(x,y,z,a,b,c,mask,flag) : (target,game,physics) {
    if(mask==9) return {Hit=game.blocked && b>0.5,oid=-1};
    assert(flag && (mask & 65536));
    if(x*a>=0.0 || ::fabs(y-0.66)>0.01) return {Hit=false};
    return {Hit=true,oid=game.oid,point=::Vector(0,0.66,0),entity=game.oid==12 ? physics : target};
};
world.qm_CachedCameraPos=::Vector();
world.qm_CachedCameraOrientation=::Quaternion();
vr.equipped=3; vr.eq.pending=-1;
input.slot=3; r.trigger=false; r.grab=false; r.pos=::Vector(-0.1,0.1,0);
physics.pinned=true;
tick(); haptic=vr.contactR;
r.pos.X=0.1; tick(); // no room-space swing event
assert(target.hits==0);
r.pos.X=-0.1; input.swingId++; tick();
assert(target.hits==1 && target.damage.Type==EDamageType.KATANA);
assert(target.damage.Damage==37.5 && target.impulse.X<0 && vr.contactR==haptic+1);
r.pos.X=0.1; tick(); assert(target.hits==1);
local attack=function() : (tick,r,input) {
    tick(0.13); tick(0.13);
    r.pos.X=-r.pos.X; input.swingId++; tick();
};
game.blocked=true; attack(); game.blocked=false;
target.hostile=false; attack(); target.hostile=true;
target.alive=false; attack(); target.alive=true;
game.oid=4; attack(); game.oid=33;
game.qm_WeaponModeActive[0]=0; attack(); game.qm_WeaponModeActive[0]=-1;
vr.eq.pending=2; attack(); vr.eq.pending=-1;
u.qm_WeaponNonvisible=true; attack(); u.qm_WeaponNonvisible=false;
assert(target.hits==1 && vr.contactR==haptic+1);
attack(); assert(target.hits==2);
// The native impulse is applied at the hit point exactly once.
prop.pushes <- 0;
prop.ApplyForce <- function(f,nonPC) { assert(nonPC && ::fabs(f.X)>0.0); pushes++; };
game.oid=12; physics.pinned=false; physics.vel=::Vector(); attack();
assert(prop.pushes==1);
physics.pinned=true; attack(); game.oid=33;
assert(prop.pushes==1 && target.hits==2);
// A missing damage factory permits one stock fallback on an actual hit.
local saveFactory=::QDamageInfo;
local saveFallback=("fallbackSlash" in vr) ? vr.fallbackSlash : null;
game.fallbacks <- 0;
vr.fallbackSlash <- function(world,d,now) : (game){ game.fallbacks++; };
::QDamageInfo=function(d,type,id,mult,extra){ throw "expected unavailable factory"; };
vr.meleeWarned=true;
attack(); tick();
assert(game.fallbacks==1 && target.hits==2);
vr.meleeWarned=false;
::QDamageInfo=saveFactory;
if (saveFallback) vr.fallbackSlash=saveFallback; else delete vr.fallbackSlash;
// A head turn, locomotion or stale counter must not generate a punch.
input.slot=0; r.pos=::Vector(-0.1,0.66,0); r.fist=true; r.trigger=true; r.grab=true;
tick();
world.qm_CachedCameraPos.X=0.2; input.punchR++; tick();
world.qm_CachedCameraPos.X=0; tick();
world.qm_CachedCameraOrientation=::Quaternion(90,0,0); input.punchR++; tick();
world.qm_CachedCameraOrientation=::Quaternion(); r.fist=false; tick();
assert(target.hits==2);
input.seq <- 1; input.punchR++; r.fist=true; r.pos.X=0.1; tick();
assert(target.hits==3 && target.damage.Type==EDamageType.IMPACT_MELEE);
assert(target.damage.Damage<=12.0 && target.impulse.X>0);
r.pos.X=-0.1; tick(); tick(); assert(target.hits==3);
vr.objects(world,pc,null,time.now);
assert(vr.bladeStop==1.0 && !vr.meleeWarned);
::CEntity=before;
::print("XR props and melee passed: grab, throw, tracking loss, sweep, wall, enemy filters, fist, blade, switch\n");

