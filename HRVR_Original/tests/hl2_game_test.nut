// Standalone Squirrel 2 checks for the HL2 add-on. All physics, damage and
// stats are local test doubles. The normal Redux world is never modified.
local xr = ::dimoboxXR;
local originalEntity = ::CEntity;
local prop = {
    qm_PhysicsSystem=true, qm_Activated=true, qm_SubEntityList={[3]=true},
    center=::Vector(0,0.5,0), velocity=::Vector(), hits=0, type=0, visible=true,
    GetAgent=function(){return 12;}, GetId=function(){return 3;},
    GetCenterOfMass=function(){return center;},
    IsOfType=function(t){return t==1;},
    ApplyDamage=function(d,impulse,apply){assert(d.owner==4);hits++;type=d.type;}
};
::EObjectType <- {TYPE_DESTRUCTABLE=1,TYPE_AGENT=2};
::EPhysicsLayer <- {All_Visibility=9,All_LevelGeometryAndCreatures=2,EPL_LevelStaticObstacles=4};
::EDamageType <- {IMPACT_PIERCING=1,ELECTRICITY=2,IMPACT_MELEE=3};
::EForceType <- {POINT=0};
::CEntity = {
    GetById=function(id) : (prop) {return id==3 ? prop : null;},
    IsNull=function(e){return e==null;}, GetIsPinned=function(e){return false;},
    GetParentEntityId=function(e){return 0;}, GetMass=function(id,bone){return 2.0;},
    SetVelocity=function(e,x,y,z){e.velocity=::Vector(x,y,z);}
};
::QPhysic <- {
    Trace=function(x,y,z,a,b,c,mask,flag) : (prop) {
        return {Hit=(mask==9 ? !prop.visible : true),oid=mask==9 ? -1 : 12,
                point=prop.center,entity=prop};
    }
};
::CPhysicsContactInfo <- {
    OIDHit=function(hit){return hit.oid;}, HitPos=function(hit){return hit.point;},
    EntityHit=function(hit){return hit.entity;}, BoneHit=function(hit){return 6;},
    ChildHit=function(hit){return -1;}
};
::CForceInfo <- function(type,x,y,z,a,b,c,entity,bone,child=-1){return ::Vector(x,y,z);};
::QDamageInfo <- function(value,t,id){return {damage=value,type=t,owner=id};};
::QAICommon <- {
    alerts=0,StartCombatInRange=function(range,p,a,b,c,d){alerts++;}
};
::QWeapon <- {
    SpawnBulletFunction=function(range,impact) {
        return function(w,n,o,q) : (impact,range) {
            local hit=impact({entity=null},o,w.GetMode(n));
            assert(hit.Damage.owner==4 && hit.Damage.type==EDamageType.IMPACT_PIERCING);
            w.damage=hit.Damage.damage;
            w.origin=::Vector(o);
            w.range=range;
            w.bullets++;
        };
    }
};
local user = {
    qm_WeaponIsUnHolster=true, qm_WeaponNonvisible=false, qm_UsingStationaryGun=false,
    qm_PlayerControlsDevice=-1,qm_DisabledFire=0,qm_StaminaProc=0.5,qm_LevelExp=[0,1000],
    qm_upgradeMachineActive=false,
    stopped=0, IsWeaponHolstered=function(){return false;},
    PCFireStop=function(i){stopped++;},
    SetFireDisablingFlag=function(enable,bit){
        qm_DisabledFire=enable?(qm_DisabledFire|bit):(qm_DisabledFire & ~bit);
    },
    AllowFire=function(){return !qm_DisabledFire;}
};
local entity={visible=true,GetId=function(){return 18;},SetVisible=function(v){visible=v;}};
local actor={
    qm_Equipped=true, ep={HP=95,HP_max=100,HPPickupsReserve=0,SP=50,SP_max=100,XP=0,
        Level=0,SkillPoints=3,EP1=200,EP2=100},
    projectiles=[],bullets=0,damage=0,origin=null,range=0,mode={UseSpawnAttachment="muzzle"},
    GetSlot=function(){return "W1";},GetId=function(){return 41;},
    GetEntity=function() : (entity){return entity;},
    GetPrivateVal=function(k){return false;}, GetInventory=function(){return this;},
    GetStats=function(){return this;}, GetItem=function(key){return this;},
    GetWeapon=function(){return this;}, GetCounter=function(pool){return ep[pool];},
    SubFrom=function(k,n){ep[k]-=n;assert(ep[k]>=0);},IsImmortal=function(){return false;},
    GetMode=function(n){return mode;},
    SpawnProjectile=function(name,m,pos,q,ctx){
        assert(!("UseSpawnAttachment" in m) && "UseSpawnAttachment" in mode);
        local p={
            qm_Template={DirectDamage=0.0,SplashDamage=0.0,SplashRange=0.0,SplashForce=0.0,SpawnByWeapon=41},
            id=100+projectiles.len(), kind=name, context=ctx, destroyed=false,
            GetId=function(){return id;}, GetTemplateName=function(){return kind;},
            DestroySelf=function(){destroyed=true;}
        };
        projectiles.push(p);
        return p;
    }
};
local world={
    qm_CachedCameraPos=::Vector(),qm_CachedCameraOrientation=::Quaternion(0,0,0),
    GetPC=function() : (actor){return actor;},GetUser=function() : (user){return user;},
    GetById=function(id) : (actor,prop){
        if (id==12) return prop;
        if (id>=100 && id-100<actor.projectiles.len()) return actor.projectiles[id-100];
        return null;
    },
    fireAndForgetEffectFromCache=function(name,ctx){assert("Position" in ctx);}
};
local pc={id=4};
local hand={valid=true,pos=::Vector(0,0.2,0),dir=::Vector(0,1,0)};
local data={hl2=1,hl2Buttons=0,mainHand=1,flat=true,seq=0,selectId=1,hands=[null,hand]};
local timer={now=100.0};
local tick=function(id,buttons=0,dt=0.02) : (xr,world,pc,data,timer){
    data.seq++;
    data.hl2=id;
    data.hl2Buttons=buttons;
    timer.now+=dt;
    local active=xr.hl2Game(world,pc,data,timer.now);
    assert(!xr.hl2.warned);
    return active;
};
local ep=actor.ep, h=xr.hl2;
xr.hl2Reset();
xr.resetTerminal();
local shots=xr.shots;
assert(tick(1,1) && xr.shots==shots && user.stopped==2 && !entity.visible);
assert(user.qm_DisabledFire==h.flag && xr.ammo==18 && h.reserve==182);
tick(1); tick(1,1); tick(1,1,0.25);
assert(actor.bullets==1 && actor.damage==5 && ep.EP1==199 && xr.ammo==17);
tick(1,4); assert(h.reload==0);
tick(1,0,0.72); assert(h.reload>=495 && h.reload<510);
tick(2); assert(h.reload==-1);
tick(1); assert(xr.ammo==17 && ep.EP1==199);
tick(1,4); tick(1,0,1.5);
assert(xr.ammo==18 && h.reserve==181 && ep.EP1==199 && h.reload==-1);
tick(2); tick(2,1);
assert(xr.ammo==5 && actor.damage==40 && ep.EP1==198);
tick(3); tick(3,1); tick(3,1,0.1);
assert(actor.bullets==4 && ep.EP1==196 && xr.ammo==43);
tick(3,2,0.1);
assert(actor.projectiles[0].kind=="grenade" && ep.EP1==186 && xr.ammo==43);
tick(4); tick(4,1); tick(4,2,0.12);
assert(actor.projectiles[1].kind=="proj_plasma_gun" && ep.EP2==89 && ep.EP1==186);
assert(actor.projectiles[2].qm_Template.SplashDamage==55);
tick(5); tick(5,2);
assert(actor.bullets==16 && xr.ammo==4 && ep.EP1==184);
tick(5,4,0.8); tick(5,0,0.56);
assert(xr.ammo==5 && h.reload==0);
tick(5,1);
assert(actor.bullets==23 && xr.ammo==4 && h.reload==-1);
tick(6); tick(6,1);
assert(actor.range==240 && actor.damage==100 && xr.ammo==0);
tick(6,0,0.7); assert(h.reload==0);
tick(6,0,1.9); assert(xr.ammo==1 && h.reload==-1 && ep.EP1==182);
tick(7); tick(7,1);
assert(actor.projectiles[3].kind=="grenaderocket" && ep.EP1==181);
tick(8); tick(8,1);
assert(actor.projectiles[4].context.ProjectileVeolcity==14 && ep.EP1==180);
tick(9); tick(9,1);
assert(prop.hits==1 && prop.type==EDamageType.IMPACT_MELEE);
tick(10); tick(10,2);
assert(h.body && prop.velocity.Y>0 && prop.velocity.Y<=9);
tick(10,3); assert(!h.body && prop.velocity.Y==22);
tick(11); tick(11,1);
assert(::QAICommon.alerts==1);
tick(12); tick(12,1);
assert(prop.hits==2 && prop.type==EDamageType.ELECTRICITY && ep.EP1==180);
tick(13); tick(13,1);
local foreign=actor.projectiles[5];
assert(foreign.kind=="sticky_grenade" && ep.EP1==179);
foreign.qm_Template.SpawnByWeapon=55;
tick(13,0,0.5); tick(13,0,0.9); tick(13,1);
local mine=actor.projectiles[6];
tick(13,0,0.5); tick(13,2);
assert(!foreign.destroyed && mine.destroyed && h.mines.len()==0 && ep.EP1==178);

// A tracked crowbar can hit without a trigger, but a head turn cannot.
data.flat=false;
tick(9); world.qm_CachedCameraOrientation=::Quaternion(40,0,0); tick(9);
assert(prop.hits==2);
hand.pos.X=0.16; tick(9);
assert(prop.hits==3 && prop.type==EDamageType.IMPACT_MELEE);
world.qm_CachedCameraOrientation=::Quaternion(0,0,0);
tick(1); hand.valid=false; tick(1,1);
hand.valid=true; tick(1,1);
assert(ep.EP1==178);
tick(1); tick(1,1);
assert(actor.origin.DistanceSq(hand.pos)<0.00001 && ep.EP1==177);
xr.terminalState=2; tick(1,0,0.2); tick(1,1);
xr.resetTerminal(); tick(1,1);
assert(ep.EP1==177);
tick(1); prop.visible=false; tick(1,1);
assert(ep.EP1==177 && actor.bullets==25);
prop.visible=true;
local empty=h.emptyCount;
ep.EP1=0; tick(1,0,0.5); tick(1,1);
assert(h.emptyCount==empty+1 && xr.ammo==0 && ep.EP1==0);
ep.EP1=3; tick(1); assert(xr.ammo+h.reserve==3);
// Existing game restrictions must survive both an active mod and its removal.
user.SetFireDisablingFlag(true,1);
tick(1,1,0.5); assert(ep.EP1==3 && user.qm_DisabledFire==(h.flag | 1));
assert(!tick(0) && user.qm_DisabledFire==1 && entity.visible);
assert(!tick(14) && !tick(3,8) && h.index==0);
user.SetFireDisablingFlag(false,1);
tick(1); user.qm_UsingStationaryGun=true;
assert(!tick(1,1) && entity.visible && user.AllowFire());
xr.hl2Reset();
user.qm_UsingStationaryGun=false;

// Trusted local registrations publish a strictly bounded, text-only catalog.
local originalWriter=::QFileWriter;
local log={text="",count=0,fail=false};
::QFileWriter=function(path) : (log) {
    assert(path=="dimobox_weapons.txt");
    return {
        IsInvalid=function() : (log){return log.fail;},
        Save=function(s) : (log){log.count++;log.text=s;}
    };
};
assert(!xr.addWeapon(0,96,"T","Test") && !xr.addWeapon(8,96,"T","Test"));
assert(!xr.addWeapon(1,0,"T","Test") && !xr.addWeapon(2,255,"T","Test"));
foreach (tag in ["","1234567","a b","a.b","a\n"])
    assert(!xr.addWeapon(1,96,tag,"Name"));
foreach (title in ["","012345678901234567890123456789012","Test\n2","a\tb","\x7f"])
    assert(!xr.addWeapon(1,96,"T",title));
foreach (bad in [{cap=0},{cap=10000},{cap=2.5},{wait=0},{delay=-1},{damage=-1},{attack=1}])
    assert(!xr.addWeapon(1,96,"T","Test",bad));
log.fail=true;
assert(!xr.addWeapon(1,96,"T","Test") && xr.hl2Profiles.len()==14 && !log.count);
log.fail=false;
local options={
    cap=10, wait=0.32, delay=1.6, damage=6.0,
    attack=function(ctx){
        assert(ctx.index==14 && ctx.baseId==1 && ctx.owner==4);
        local side=ctx.right*0.045;
        ctx.bullet(ctx.dir-side);
        ctx.bullet();
        ctx.bullet(ctx.dir+side);
        return !ctx.alt;
    }
};
assert(xr.addWeapon(1,96,"TRIO","Triple shot",options)==14);
options.cap=2;
assert(log.text=="1 96 10 TRIO Triple shot\n" && log.count==1 && h.magazines[14]==10);
assert(!xr.addWeapon(1,96,"OTHER","Key collision") && !xr.addWeapon(2,97,"TRIO","Tag collision"));
assert(xr.addWeapon(1,97,"B","Pistol B",{cap=8,damage=27})==15);
assert(xr.addWeapon(4,98,"PLASMA","Blue AR",{cap=9,damage=32})==16);
assert(xr.addWeapon(5,99,"SHOT","Shotgun",{cap=3,damage=12})==17);
assert(xr.addWeapon(7,100,"RPG-X","Rocket launcher",{damage=74})==18);
assert(xr.addWeapon(3,101,"SMG_2","Automatic")==19);
assert(!xr.addWeapon(1,102,"LAST","No room") && log.count==6);
assert(log.text=="1 96 10 TRIO Triple shot\n1 97 8 B Pistol B\n4 98 9 PLASMA Blue AR\n"+
                 "5 99 3 SHOT Shotgun\n7 100 1 RPG-X Rocket launcher\n3 101 45 SMG_2 Automatic\n");
local prefix="123 1 0 0 0 0 1 0 1 1 0 2 0 0 0 0 0 0 1 0 0 0 1 0 0 0 0 0 1 0 0 0 1 0 0 0 1 0 0 0 0 0 0 0 ";
assert(xr.decode(prefix+"19 7 0").hl2==19 && xr.decode(prefix+"20 0 0")==null);
ep.EP1=100;ep.EP2=50;
data.flat=true;
local start=actor.bullets;
shots=xr.shots;
tick(14);tick(14,1);
assert(h.index==14 && xr.ammo==9 && actor.bullets==start+3 && actor.damage==6);
assert(ep.EP1==99 && xr.shots==shots+1 && h.magazines[1]==18);
tick(14,0,0.4); tick(14,2);
assert(!h.warned && ep.EP1==99 && actor.bullets==start+3 && xr.shots==shots+1);
tick(15);tick(15,1);assert(xr.ammo==7 && actor.damage==27 && ep.EP1==98);
tick(14,0,0.4);assert(xr.ammo==9);
tick(14,4);tick(14,0,0.8);assert(h.reload==500);
tick(14,0,0.9);assert(xr.ammo==10 && h.magazines[15]==7 && ep.EP1==98);
tick(16);tick(16,1);tick(16,1,0.11);
assert(ep.EP2==48 && ep.EP1==98 && xr.ammo==7 && h.magazines[4]==30);
assert(actor.projectiles.top().qm_Template.DirectDamage==32);
tick(17);tick(17,2);assert(xr.ammo==1 && actor.damage==12 && ep.EP1==96);
tick(18);tick(18,1);assert(actor.projectiles.top().qm_Template.SplashDamage==74);
tick(19);tick(19,1);tick(19,1,0.09);
assert(xr.ammo==43 && ep.EP1==93 && h.magazines[3]==45);
assert(!tick(0));
// A bridge reload retains the mod callbacks and independent magazines.
local fresh=clone xr;
fresh.hl2=clone h;
fresh.hl2Profiles=xr.hl2Profiles.slice(0,14);
fresh.hl2Restore(xr);
assert(fresh.hl2Profiles.len()==20 && fresh.hl2.magazines[19]==43 && log.count==7);
data.flat=false;data.hl2=14;data.hl2Buttons=0;
assert(fresh.hl2Game(world,pc,data,timer.now));
start=actor.bullets;data.hl2Buttons=1;
assert(fresh.hl2Game(world,pc,data,timer.now+0.02));
assert(!fresh.hl2.warned && actor.bullets==start+3 && ep.EP1==92);
assert(fresh.hl2.magazines[14]==9 && h.magazines[14]==10);
fresh.hl2Stop(world);
::QFileWriter=originalWriter;
::CEntity=originalEntity;
::print("HL2 arsenal passed, 13 weapons, EP, reload, VR swings, gravity, 6 local mods and F8\n");

