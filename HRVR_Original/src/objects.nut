// Inserted into dimobox_xr.nut after the local xr table. Only retain IDs
// between ticks. Redux may destroy or replace a rigid body at any time.
xr.heldMask <- 0;
xr.contactL <- 0;
xr.contactR <- 0;
xr.objectHands <- [null, null];
xr.objectError <- false;

// Model origin at the guard. Match Motion::update without encoding extra
// pose fields. The signed projection places either hand nearest the guard.
xr.swordGuard <- function(data)
{
    local support = data.hands[1 - data.mainHand];
    if (!data.twoHand || !support.valid) return 0.12;
    local main = data.hands[data.mainHand];
    local span = (support.pos - main.pos).Dot(main.dir);
    return 0.12 + 0.5 * (span < -0.14 ? -0.14 : (span > 0.14 ? 0.14 : span));
};

xr.objectPulse <- function(i)
{
    if (i == 0) contactL++;
    else contactR++;
};

xr.objectBody <- function(world, ref)
{
    local obj = world.GetById(ref.oid);
    if (!obj || !obj.IsOfType(EObjectType.TYPE_DESTRUCTABLE) ||
        !("qm_PhysicsSystem" in obj) || !obj.qm_PhysicsSystem ||
        !("qm_SubEntityList" in obj) || !obj.qm_SubEntityList ||
        !(ref.id in obj.qm_SubEntityList)) return null;
    local e = ::CEntity.GetById(ref.id);
    if (::CEntity.IsNull(e) || e.GetAgent() != ref.oid ||
        ::CEntity.GetIsPinned(e) || ::CEntity.GetParentEntityId(e) > 0) return null;
    return e;
};

xr.objectVelocity <- function(e, v, limit)
{
    if (v.LengthSq() > limit * limit) v = v * (limit / v.Length());
    ::CEntity.SetVelocity(e, v.X, v.Y, v.Z);
};

xr.objectVisible <- function(origin, point, oid)
{
    if (origin.DistanceSq(point) < 0.0001) return true;
    local hit = ::QPhysic.Trace(origin.X, origin.Y, origin.Z, point.X, point.Y, point.Z,
                                 EPhysicsLayer.All_Visibility, false);
    return !hit.Hit || ::CPhysicsContactInfo.OIDHit(hit) == oid;
};

xr.objectDistanceSq <- function(p, a, b)
{
    local ab = b - a;
    local d = ab.LengthSq();
    if (d < 0.000001) return p.DistanceSq(a);
    local t = (p-a).Dot(ab) / d;
    return p.DistanceSq(a + ab * (t < 0 ? 0.0 : (t > 1 ? 1.0 : t)));
};

// Collect IDs first. Do not query or change physics inside the native callback.
xr.objectFind <- function(world, pc, origin, palm, tip, previous, radius, exclude)
{
    local found = [];
    local add = function(kind, oid, eid, bone) : (found)
    {
        if (kind == 1 && oid != -1 && eid > 0)
            found.push({oid=oid, id=eid});
    };
    local mid = (palm + tip) * 0.5;
    local range = mid.Distance(tip) + previous.Distance(tip) + radius;
    ::QPhysic.FindObjectsInRange(add, mid.X, mid.Y, mid.Z, 0.0, range, pc.id);
    local best = null, score = radius * radius;
    foreach (ref in found)
    {
        if (ref.oid == pc.id || (exclude && exclude.id == ref.id)) continue;
        local e = objectBody(world, ref);
        if (!e) continue;
        local p = ::Vector(e.GetCenterOfMass());
        local d = objectDistanceSq(p, palm, tip);
        local arc = objectDistanceSq(p, previous, tip);
        if (arc < d) d = arc;
        if (d >= score) continue;
        local mass = ::CEntity.GetMass(ref.id, -1);
        if (mass <= 0.0 || mass > 25.0 || !objectVisible(origin, p, ref.oid)) continue;
        best = ref;
        score = d;
    }
    return best;
};

// Only activate the interactable already selected and allowed by QUser.
xr.objectUse <- function(world, palm)
{
    local user = world.GetUser();
    if (!user || user.qm_Usable == -1 || user.qm_UsableButCannot ||
        (user.qm_CurrentlyUsed != null && user.qm_CurrentlyUsed != -1) ||
        !user.AllowUse()) return false;
    local oid = user.qm_Usable, obj = world.GetById(oid);
    if (!obj || !obj.qm_Activated || !("NearestBoundingBoxBorder" in obj)) return false;
    local distance = obj.NearestBoundingBoxBorder(palm, 0.0);
    if (typeof distance == "bool" || distance == null || distance < 0 || distance > 0.20) return false;
    user.SetCurrentlyUsed(oid);
    return user.qm_CurrentlyUsed == oid;
};

xr.objectReset <- function(world, i)
{
    local s = objectHands[i];
    objectHands[i] = null;
    if (s && s.held && world)
    {
        local e = objectBody(world, s.held);
        if (e) ::CEntity.SetVelocity(e, 0.0, 0.0, 0.0);
    }
};

xr.objectStep <- function(world, pc, data, now, i)
{
    local s = objectHands[i];
    if (!data || !pc || !("hands" in data) || !data.hands ||
        !data.hands[i].valid || data.hands[i].pos.LengthSq() > 2.56)
    {
        objectReset(world, i);
        return;
    }
    local h = data.hands[i];
    local blade = data.slot == 3 && i == data.mainHand;
    local free = data.slot == 0 || (i != data.mainHand && !data.twoHand);
    if (!blade && !free) { objectReset(world, i); return; }
    local origin = ::Vector(world.qm_CachedCameraPos);
    local view = ::Quaternion(world.qm_CachedCameraOrientation);
    local palm = origin + view.MulByVector(h.pos);
    local guard = blade ? swordGuard(data) : 0.0;
    local side = blade && data.twoHand ? (guard < 0.12 ? -1 : 1) : 0;
    local tipLocal = blade ? (h.pos + h.dir * (guard + 0.88)) : h.pos;
    local tip = origin + view.MulByVector(tipLocal);
    if (s && s.blade != blade)
    {
        objectReset(world, i);
        s = null;
    }
    if (s && (s.owner != pc.id || now < s.time ||
              now - s.time > 0.18 || s.palm.DistanceSq(palm) > 0.49))
    {
        objectReset(world, i);
        // A broken tracking sequence cannot generate a throw or a strike.
        return;
    }
    if (!s)
    {
        s = { held=null, owner=pc.id, blade=blade, grip=false, trigger=false,
              time=now, palm=palm, tip=tip, melee=null,
              throwVel=::Vector(0,0,0), nextContact=now };
        objectHands[i] = s;
    }
    local dt = now - s.time;
    local press = h.grab && !s.grip, click = h.trigger && !s.trigger;
    if (dt >= 0.001 && dt <= 0.10)
    {
        local v = (palm - s.palm) * (1.0 / dt);
        local weight = dt / (0.03 + dt);
        s.throwVel = s.throwVel * (1.0-weight) + v * weight;
    }
    s.palm = palm; s.tip = tip; s.time = now;
    s.trigger = h.trigger; s.grip = h.grab;
    local other = objectHands[1-i];
    local exclude = other ? other.held : null;
    if (!s.held && free && press && !h.fist)
    {
        // A squeeze just before a punch should not pull in a distant prop.
        s.held = objectFind(world, pc, origin, palm, palm, palm, 0.13, exclude);
        if (s.held) objectPulse(i);
    }
    if (s.held)
    {
        s.melee = null;
        local e = objectBody(world, s.held);
        if (!e) { s.held = null; return; }
        local center = ::Vector(e.GetCenterOfMass());
        local delta = palm - center;
        if (delta.LengthSq() > 0.49 || !objectVisible(origin, center, s.held.oid) ||
            !objectVisible(origin, palm, s.held.oid))
        {
            objectReset(world, i);
            return;
        }
        if (!h.grab)
        {
            s.held = null;
            objectVelocity(e, s.throwVel, 8.0);
            return;
        }
        // A capped velocity servo keeps original collision and gravity enabled.
        // No pin, reparent, gravity change or teleport to undo on script unload.
        local gain = dt > 0.04 ? 0.80 / dt : 20.0;
        local velocity = delta * gain + s.throwVel * 0.55;
        velocity.Z += 9.81 * (dt < 0.04 ? dt : 0.04);
        objectVelocity(e, velocity, 7.0);
        heldMask = heldMask | (1 << i);
        return;
    }
    if (data.slot == 0 && click && !h.grab && !h.fist && objectUse(world, palm))
    {
        objectPulse(i);
        return;
    }
    local start = blade ? (origin + view.MulByVector(h.pos + h.dir * guard)) : palm;
    meleeStep(world,pc,data,now,i,s,origin,view,start,tipLocal,side,exclude);
};

xr.objects <- function(world, pc, data, now)
{
    heldMask = 0;
    bladeStop = 1.0;
    for (local i=0; i<2; ++i)
    {
        try { objectStep(world, pc, data, now, i); }
        catch (error)
        {
            objectHands[i] = null;
            if (!objectError) ::print("Dimobox XR prop interaction failed: " + error + "\n");
            objectError = true;
        }
    }
};
