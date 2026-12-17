// Physical Touch contacts. Traces and native contact handles live for a
// single tick. Never retain a game object, entity, bone or ray result.
xr.bladeStop <- 1.0;
xr.meleeWarned <- false;

xr.meleeRay <- function(a,b)
{
    if (a.DistanceSq(b) < 0.000001) return null;
    local hit = ::QPhysic.Trace(a.X,a.Y,a.Z,b.X,b.Y,b.Z,
        EPhysicsLayer.All_LevelGeometryAndCreatures | EPhysicsLayer.EPL_LevelStaticObstacles,true);
    if (!hit.Hit) return null;
    return { trace=hit, oid=::CPhysicsContactInfo.OIDHit(hit),
             point=::Vector(::CPhysicsContactInfo.HitPos(hit)) };
};

xr.meleeEnemy <- function(world,pc,data,now,obj,hit,velocity,blade)
{
    local user = world.GetUser(), actor = world.GetPC();
    if (!actor || !user.AllowFire() || user.qm_Usable != -1 ||
        !obj.qm_Activated || !obj.HasTag("enemy") || obj.IsDying() ||
        ("qm_oidOwner" in obj && obj.qm_oidOwner == pc.id)) return false;
    local weapon = blade ? actor.GetWeapon() : null;
    if (blade && (equipped != 3 || eq.pending != -1 || eq.pulseId != -1 ||
        weaponSlot(weapon) != 3 || !weaponReady(user,weapon) || eq.holsterId == weapon.GetId() ||
        weapon.qm_WeaponModeActive[0] != -1 || weapon.qm_WeaponModeActive[1] != -1 ||
        now < eq.nextCut)) return false;

    local damage = null, impulse = null;
    local speed = velocity.Length();
    try
    {
        if (!("ApplyDamage" in obj)) throw "ApplyDamage unavailable";
        local amount = speed < 6.0 ? speed * 2.0 : 12.0;
        local force = amount * 2.0;
        if (blade)
        {
            // Same mode stats and upgrade multipliers as w1_sword.nut.
            local stats = weapon.GetModeStats(weapon.GetMode(weapon.GetCurrentModeIndex(0)));
            amount = stats.CalculateStat("Damage",stats.GetStatMod("DirectDamage"),
                         stats.GetStatMult("DirectDamage")) * actor.GetStats().GetCounter("KatanaDmgMult");
            force = stats.CalculateStat("DirectForce");
        }
        if (amount <= 0.0) return false;
        local p = hit.point, f = velocity * (force / speed);
        local e = ::CPhysicsContactInfo.EntityHit(hit.trace);
        if (::CEntity.IsNull(e)) return false;
        impulse = ::CForceInfo(EForceType.POINT,f.X,f.Y,f.Z,p.X,p.Y,p.Z,
                               e,::CPhysicsContactInfo.BoneHit(hit.trace));
        damage = ::QDamageInfo(amount,blade ? EDamageType.KATANA : EDamageType.IMPACT_MELEE,
                               pc.id,1.0,blade ? {SpecialType=null} : null);
    }
    catch (error)
    {
        if (!meleeWarned) ::print("Dimobox XR melee unavailable: " + error + "\n");
        meleeWarned = true;
        if (blade && "fallbackSlash" in this) fallbackSlash(world,data,now);
        return false;
    }
    // ApplyDamage can synchronously kill/destroy a target. Never follow it
    // with an animation attack, even if a game event throws after the hit.
    if (blade) eq.nextCut = now + 0.22;
    obj.ApplyDamage(damage,impulse,true);
    return true;
};

xr.meleePush <- function(world,ref,velocity,exclude,hit=null)
{
    if (exclude && exclude.id == ref.id) return false;
    local e = objectBody(world,ref);
    if (!e) return false;
    local mass = ::CEntity.GetMass(ref.id,-1);
    if (mass <= 0.0 || mass > 25.0) return false;
    // Exchange momentum along the direction of travel. Do not accelerate
    // a prop that already moves away faster than the hand.
    local v = ::Vector(::CEntity.GetVelocity(e));
    local axis = velocity * (1.0 / velocity.Length());
    local closing = (velocity - v).Dot(axis);
    if (closing > 0.0)
    {
        local delta = closing * (2.4 / (2.0 + mass));
        if (delta > 8.0) delta = 8.0;
        if (hit)
        {
            // Apply off-centre impulses at the native collision point so
            // Havok can resolve both translation and spin.
            local f = axis * (mass * delta), p = hit.point;
            local impulse = ::CForceInfo(EForceType.POINT,f.X,f.Y,f.Z,p.X,p.Y,p.Z,
                                         e,::CPhysicsContactInfo.BoneHit(hit.trace));
            world.GetById(ref.oid).ApplyForce(impulse,true);
        }
        else
        {
            // The proximity fallback has only a centre of mass.
            v = v + axis * delta;
            ::CEntity.SetVelocity(e,v.X,v.Y,v.Z);
        }
    }
    return true;
};

xr.meleeStep <- function(world,pc,data,now,i,s,origin,view,start,tipLocal,side,exclude)
{
    local blade = s.blade, tip = s.tip;
    local hit = blade ? meleeRay(start,tip) : null;
    local obstructed = blade && !objectVisible(origin,start,-2);
    if (obstructed) bladeStop = 0.0;
    else if (hit) bladeStop = start.Distance(hit.point) / 0.88;
    if (bladeStop > 1.0) bladeStop = 1.0;

    // A simulation tick can reuse an XR sample. Measure velocity between
    // distinct poses and require agreement between local and world motion.
    local packet = ("seq" in data) ? data.seq : null;
    local eventId = blade ? data.swingId :
        (("punchL" in data && "punchR" in data) ? (i == 0 ? data.punchL : data.punchR) : null);
    local old = s.melee;
    if (old && packet != null && packet == old.packet) return;
    local forward = view.MulByVector(::Vector(0,1,0));
    local current = {packet=packet, eventId=eventId, side=side, time=now, until=-1.0,
                     localTip=::Vector(tipLocal), start=start, tip=tip, origin=origin, forward=forward};
    s.melee = current;
    // Keep the open hand as a baseline for a punch that closes in flight.
    if (!blade && !data.hands[i].fist) return;
    if (!old || old.side != side || old.forward.Dot(forward) < 0.94) return;
    local dt = now - old.time;
    if (dt < 0.001 || dt > 0.10 || now < s.nextContact) return;
    local fresh = eventId != null && old.eventId != null && eventId > old.eventId;
    current.until = fresh ? now + 0.18 : old.until;
    if (eventId != null && now > current.until) return;
    local relative = view.MulByVector(tipLocal - old.localTip);
    local travel = (tip - old.tip) - (origin - old.origin);
    local dist = travel.Length(), localDist = relative.Length();
    if (dist < 1.2*dt || localDist < 1.2*dt || dist > 26.0*dt ||
        travel.Dot(relative) < 0.5*dist*localDist) return;
    local velocity = travel * (1.0 / dt);
    if (!obstructed && !hit)
    {
        // Sweep across the previous pose as well as along the current
        // blade. Sample its interior to catch a fast lateral cut.
        if (blade)
        {
            for (local j=0; j<=6 && !hit; j++)
            {
                local t = j / 6.0;
                hit = meleeRay(old.start + (old.tip-old.start)*t,start + (tip-start)*t);
            }
        }
        else hit = meleeRay(old.tip,tip + travel * (0.055 / dist));
    }
    if (!obstructed && hit)
    {
        if (hit.oid == pc.id || (exclude && hit.oid == exclude.oid)) return;
        if (hit.oid >= 0)
        {
            // A swept path might begin behind a wall. Check both player
            // visibility and the segment from the guard to the actual hit.
            if (!objectVisible(origin,hit.point,hit.oid) ||
                !objectVisible(blade ? start : old.tip,hit.point,hit.oid)) return;
            local obj = world.GetById(hit.oid);
            if (obj && obj.IsOfType(EObjectType.TYPE_AGENT))
            {
                current.until = -1.0;
                if (!meleeEnemy(world,pc,data,now,obj,hit,velocity,blade)) return;
            }
            else if (obj && obj.IsOfType(EObjectType.TYPE_DESTRUCTABLE))
            {
                local e = ::CPhysicsContactInfo.EntityHit(hit.trace);
                if (!::CEntity.IsNull(e)) meleePush(world,{oid=hit.oid,id=e.GetId()},velocity,exclude,hit);
            }
        }
    }
    else if (!obstructed)
    {
        // Cover tiny exposed rigid bodies between samples. Agents always
        // require an actual collision and can never be hit by proximity.
        local ref = objectFind(world,pc,origin,start,tip,old.tip,blade ? 0.055 : 0.075,exclude);
        if (!ref) return;
        local e = objectBody(world,ref);
        if (!e || !objectVisible(start,::Vector(e.GetCenterOfMass()),ref.oid) ||
            !meleePush(world,ref,velocity,exclude)) return;
    }
    current.until = -1.0;
    objectPulse(i);
    if (blade && data.twoHand) objectPulse(1-i);
    s.nextContact = now + 0.20;
};
