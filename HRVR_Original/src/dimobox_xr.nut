// Redux x64, Squirrel 2. Run with "sqrun dimobox_xr".
// Keep state outside live game classes. Re-running replaces the event chain.
local xr = {
    path = "data/scriptsbin64/gameplay/debug/dimobox_xr_pose.txt",
    seq = -1, sample = null, lastRead = -1.0, lastChange = -1.0,
    lastAck = -1.0, gameplay = null, owner = -1, baseline = 0.0, flatMode = null,
    reportedError = false, poseError = false, noticeWarned = false, lastStatus = "", drift = null, generation = 0
};

// @include objects.nut
// @include melee.nut
// @include equipment.nut
// @include terminal.nut
// @include achievements.nut
// @include hl2_game.nut

xr.readVec <- function(v,index)
{
    return ::Vector(v[index].tofloat(), v[index+1].tofloat(), v[index+2].tofloat());
};

// Fixed decimal ASCII only. Do not execute anything from the pose file.
xr.decode <- function(text)
{
    if (typeof text != "string" || text.len() > 640) return null;
    local v = ::split(text, " \t\r\n");
    if ((v.len() != 8 && v.len() != 36 && v.len() != 39 && v.len() != 42 &&
         v.len() != 43 && v.len() != 44 && v.len() != 47) || v[0].len() > 10 ||
        (v[1] != "0" && v[1] != "1") || (v[4] != "0" && v[4] != "1")) return null;
    foreach (i, token in v)
    {
        local n = token.len();
        if (n == 0 || n > 24) return null;
        local integer = i == 0 || (i >= 8 && i <= 13) || i == 23 || i >= 36;
        if (integer && n > 10) return null;
        local start = (!integer && token[0] == 45) ? 1 : 0;
        if (start == n) return null;
        local dot = false;
        for (local j = start; j < n; ++j)
        {
            local c = token[j];
            if (c >= 48 && c <= 57) continue;
            if (integer || c != 46 || dot || j == start || j == n-1) return null;
            dot = true;
        }
    }
    local seq = v[0].tointeger();
    local yaw = v[2].tofloat(), pitch = v[3].tofloat();
    if (seq < 0 || yaw < -1000000.0 || yaw > 1000000.0 ||
        pitch < -90.01 || pitch > 90.01) return null;
    local aim = null;
    if (v[4] == "1")
    {
        local x = v[5].tofloat(), y = v[6].tofloat(), z = v[7].tofloat();
        local norm2 = x*x + y*y + z*z;
        if (norm2 >= 0.25 && norm2 <= 4.0)
        {
            local k = 1.0 / ::sqrt(norm2);
            aim = ::Vector(x*k, y*k, z*k);
        }
    }
    local result = { seq = seq, enabled = v[1] == "1", yaw = yaw, pitch = pitch, aim = aim,
                     hl2 = 0, hl2Buttons = 0, flat = false };
    if (v.len() == 8) return result;
    if ((v[9] != "0" && v[9] != "1") || (v[10] != "0" && v[10] != "1")) return null;
    result.slot <- v[8].tointeger();
    result.mainHand <- v[9].tointeger();
    result.twoHand <- v[10] == "1";
    result.selectId <- v[11].tointeger();
    result.swingId <- v[12].tointeger();
    if (result.slot < 0 || result.slot > 3 || result.selectId < 0 || result.swingId < 0) return null;
    result.hands <- [];
    for (local i = 13; i <= 23; i += 10)
    {
        local bits = v[i].tointeger(), pos = readVec(v,i+1), dir = readVec(v,i+4), up = readVec(v,i+7);
        if (bits < 0 || bits > 15 || pos.LengthSq() > 4.1 ||
            dir.LengthSq() < 0.9 || dir.LengthSq() > 1.1 ||
            up.LengthSq() < 0.9 || up.LengthSq() > 1.1) return null;
        result.hands.push({valid=(bits & 1)!=0,grab=(bits & 2)!=0,fist=(bits & 4)!=0,
                           trigger=(bits & 8)!=0,pos=pos,dir=dir,up=up});
    }
    result.lean <- readVec(v,33);
    if (result.lean.LengthSq() > 0.161) return null;
    if (v.len() >= 39)
    {
        result.modeId <- v[36].tointeger();
        result.modeChoice <- v[37].tointeger();
        result.modeSlot <- v[38].tointeger();
        if (result.modeId < 0 || result.modeChoice < 0 || result.modeChoice > 5 ||
            result.modeSlot < 0 || result.modeSlot > 2) return null;
    }
    if (v.len() >= 42)
    {
        if (v[39] != "0" && v[39] != "1") return null;
        result.overlay <- v[39] == "1";
        result.punchL <- v[40].tointeger();
        result.punchR <- v[41].tointeger();
        if (result.punchL < 0 || result.punchR < 0) return null;
        if (v.len() >= 43) {
            if (v[42] != "0" && v[42] != "1") return null;
            result.gunOverlay <- v[42] == "1";
        }
        if (v.len() >= 44) {
            if (v[43].len() != 1 || v[43].tointeger() > 3) return null;
            result.terminalButton <- v[43].tointeger();
        }
        if (v.len() == 47) {
            if (v[44].len() > 2 || v[45].len() != 1 || (v[46] != "0" && v[46] != "1")) return null;
            result.hl2 = v[44].tointeger();
            result.hl2Buttons = v[45].tointeger();
            result.flat = v[46] == "1";
            if (result.hl2 >= hl2Profiles.len() || result.hl2Buttons > 7) return null;
        }
    }
    return result;
};

xr.poll <- function(now)
{
    if (now < lastRead || now - lastChange >= 0.25)
    {
        sample = null;
        owner = -1;
    }
    if (now >= lastRead && now - lastRead < 0.005) return;
    lastRead = now;
    local data = null;
    try { data = decode(::QFileSystem.LoadStringFrom(path)); }
    catch (ignored) {}
    if (data == null) return;
    if (data.seq == seq) return;
    // A previous launch can leave a well-formed file on disk. A second
    // sequence proves the producer is live before accepting input.
    sample = seq < 0 ? null : data;
    seq = data.seq;
    lastChange = now;
};

xr.player <- function(world)
{
    if (::QSystem.IsPaused()) return null;
    local area = world.GetArea(), u = world.GetUser();
    if (!area || area.qm_WarmupInProgress || !u || u.qm_PC == -1 || u.qm_CamNode == -1 ||
        u.qm_FreeCam || u.qm_Cutscene || u.qm_InCutscene || u.IsCutscenePlaying() ||
        u.qm_Dying || u.qm_DeathState || u.qm_DisabledControl || u.qm_HardLandingInProgress ||
        u.qm_UsingSwitch != -1 || (u.qm_Dialoging & 4)) return null;
    local node = world.GetById(u.qm_CamNode);
    if (!world.GetPC() || !node) return null;
    // A transform attachment on retail Redux can report entity 0 even
    // with an active camera node. Reject an explicitly different entity.
    local ownerId = ::CEntity.GetParentEntityId(::CEntity.GetCamera());
    if (ownerId != 0 && ownerId != node.GetEntity().GetId()) return null;
    local agent = ::CAgent.GetById(u.qm_PC);
    if (::CAgent.IsNull(agent)) return null;
    local behavior = agent.GetCreatureBehavior();
    if (::CBehaviorCreature.IsNull(behavior) || behavior.IsOrientationLocked()) return null;
    return { id = u.qm_PC, agent = agent, behavior = behavior };
};

xr.apply <- function(world, pc, data)
{
    // QUser.DetachControl and FreeCamUpdate expose Redux's angle conventions.
    // Forward is +Y. Positive Z rotation turns right, positive aim pitch looks down.
    if (owner != pc.id)
    {
        baseline = pc.behavior.GetYawOrientation() * 57.29577951308232 - data.yaw;
        owner = pc.id;
    }
    local yaw = baseline + data.yaw;
    local pitch = data.pitch;
    if (pitch > 89.0) pitch = 89.0;
    if (pitch < -89.0) pitch = -89.0;
    local rotation = ::Quaternion(yaw, ::Vector(0,0,1));
    pc.agent.SetOrientation(rotation.W, rotation.X, rotation.Y, rotation.Z);
    pc.behavior.SetAimPitch(-pitch * 0.017453292519943295);

    // World.Update refreshes this cache before events on every simulation step.
    // Offset only the cached direction. Never detach or rotate the camera node.
    if (data.aim != null)
    {
        local view = ::Quaternion(world.qm_CachedCameraOrientation);
        world.qm_CachedCameraOrientation = ::Quaternion.CreateLookAtQuaternion(view.MulByVector(data.aim));
    }
};

// Local, bounded lean on the attached camera. Keep the original parentId.
// Check the full path from the neutral point and disallow clipping through walls.
xr.leanCamera <- function(world,data)
{
    if (!drift && (!data || !("lean" in data) || data.lean.LengthSq() < 0.000004)) return;
    local camera = ::CEntity.GetCamera(), parentId = ::CEntity.GetParentEntityId(camera);
    if (drift && (parentId != drift.parentId || camera.GetId() != drift.id)) drift = null;
    if (!drift && !data) return;
    local pos = ::Vector(camera.GetPosition());
    if (drift && pos.DistanceSq(drift.last) > 0.000004) { drift = null; return; }
    local basePos = drift ? drift.basePos : pos;
    local target = basePos;
    if (data && "lean" in data && data.lean.LengthSq() > 0.000004)
    {
        local rot = ::Quaternion(camera.GetWorldOrientation()).UnitInversed() * ::Quaternion(camera.GetOrientation());
        local view = ::Quaternion(world.qm_CachedCameraOrientation);
        local from = ::Vector(camera.GetWorldPosition()) - rot.UnitInversed().MulByVector(pos-basePos);
        local delta = view.MulByVector(data.lean);
        local to = from + delta * (1.0 + 0.06/delta.Length());
        local hit = ::QPhysic.Trace(from.X,from.Y,from.Z,to.X,to.Y,to.Z,
                    EPhysicsLayer.EPL_LevelStatic | EPhysicsLayer.EPL_LevelStaticObstacles,false);
        if (!hit.Hit) target = basePos + rot.MulByVector(delta);
    }
    camera.SetPosition(target.X,target.Y,target.Z);
    drift = target.DistanceSq(basePos) < 0.000001 ? null :
            {id=camera.GetId(),parentId=parentId,basePos=basePos,last=target};
};

xr.release <- function(world)
{
    try { hl2Stop(world); } catch (ignored) {}
    if (flatMode) return;
    try { objects(world,null,null,0.0); } catch (ignored) {}
    try { equipment(world,null,null,0.0); } catch (ignored) {}
    try { leanCamera(world,null); } catch (ignored) {}
    owner = -1;
};

// The loading screen, the pause menu and the front page can all have no
// controllable player. The native menu manager owns the actual page stack.
xr.mainMenu <- function(world)
{
    if (world.GetArea() || ("qm_LoadWorldInProgress" in world && world.qm_LoadWorldInProgress))
        return false;
    if ("q_flattenLevel" in ::getroottable() && ::q_flattenLevel) return false;
    if (!("q_menuManager" in ::getroottable())) return true;
    local menu = ::q_menuManager;
    if (!menu || !menu.IsInMainMenu()) return false;
    local top = menu.Top();
    return top == "" || top == "main";
};

xr.ack <- function(now, ready, inMenu, yaw, pitch)
{
    local errors = (reportedError ? 1 : 0) | (objectError ? 2 : 0) |
        (eq.warned ? 4 : 0) | (eq.visualWarned ? 8 : 0) | (poseError ? 16 : 0) |
        (meleeWarned ? 32 : 0) | (terminalWarned ? 64 : 0) | (noticeWarned ? 128 : 0);
    local hidden = ready && ("bladeHidden" in this) && bladeHidden;
    local ratio = hidden && ("bladeStop" in this) ? bladeStop : 1.0;
    local visible = ratio <= 0 ? 0 : (ratio >= 1 ? 1000 : (ratio * 1000).tointeger());
    local status = (ready ? " 1" : " 0") + " " + shots + " " + contactL + " " + contactR +
        " " + equipped + " " + health + " " + armor + " " + ammo + " " + heldMask +
        " " + lastSelection + " " + errors + " " + modeMask + " " + modeCurrent +
        " " + (hidden ? 1 : 0) + " " + visible + " " + (ready && gunHidden ? 1 : 0) +
        " " + (("ammoFraction" in this) ? ammoFraction : 0) + " " + (("xpFraction" in this) ? xpFraction : 0) +
        " " + (("staminaFraction" in this) ? staminaFraction : 0) +
        " " + skillPoints + " " + terminalState + " " + achievementSerial +
        " " + achievementIndex + " " + achievementStars +
        " " + (inMenu ? 1 : 0) + " " + hl2.index + " " + hl2.reserve +
        " " + hl2.reload + " " + hl2.reloadCount + " " + hl2.emptyCount +
        " " + (hl2.warned ? 1 : 0) + " " + yaw + " " + pitch;
    if (status == lastStatus && now >= lastAck && now - lastAck < 0.20) return;
    gameplay = ready;
    try
    {
        local file = ::QFileWriter("dimobox_xr_ack.txt");
        if (!file.IsInvalid())
        {
            file.Save(seq.tostring() + status);
            lastAck = now;
            lastStatus = status;
        }
    }
    catch (ignored) {}
};

xr.tick <- function()
{
    if (this != ::dimoboxXR) return;
    local world = ::q_World;
    if (!world) return;
    local now = ::QTimer.GetEngineTime();
    local ready = false, inMenu = false, yaw = 0, pitch = 0;
    try
    {
        poll(now);
        if (sample && flatMode != sample.flat) {
            if (flatMode != null) release(world);
            flatMode = sample.flat;
            resetTerminal();
        }
        local pc = player(world);
        ready = pc != null;
        if (!ready) {
            try { inMenu = mainMenu(world); } catch (ignored) {}
        } else if (world.qm_CachedCameraOrientation) {
            local q = ::Quaternion(world.qm_CachedCameraOrientation);
            yaw = ::floor(q.GetYaw() * 5729.577951308232 + 0.5).tointeger();
            pitch = ::floor(q.GetPitch() * 5729.577951308232 + 0.5).tointeger();
        }
        local live = ready && sample != null && sample.enabled;
        if (flatMode != false) {
            if (live && sample.hl2) hl2Game(world,pc,sample,now);
            else hl2Stop(world);
        } else {
            try { observeAchievements(world,now); }
            catch (e) { noticeWarned = true; }
            local machine = ready && world.GetUser().qm_upgradeMachineActive;
            try { updateTerminal(world,machine,live ? sample : null,now); }
            catch (e) {
                terminalState = machine ? 3 : 0;
                if (!terminalWarned) ::print("Dimobox terminal: " + e + "\n");
                terminalWarned = true;
            }
            if (live) {
                try { leanCamera(world,sample); } catch (e) { poseError = true; }
                if (machine) {
                    sample.aim = null;
                    objects(world,null,null,now);
                    releaseFire(world);
                } else if (sample.hl2) {
                    // Keep the free hand for grabbing. Neither the stock
                    // blade nor a second melee sweep may own the main hand.
                    local other = clone sample;
                    other.slot = 1;
                    objects(world,pc,other,now);
                } else objects(world,pc,sample,now);
                if (sample.hl2) hl2Game(world,pc,sample,now);
                else {
                    hl2Stop(world);
                    equipment(world,pc,sample,now);
                }
                apply(world,pc,sample);
            } else release(world);
        }
    }
    catch (error)
    {
        release(world);
        ready = false;
        if (!reportedError) ::print("Dimobox XR update failed: " + error + "\n");
        reportedError = true;
    }
    ack(now, ready, inMenu, yaw, pitch);
    local state = this, token = generation;
    world.AddGlobalEvent(0.001, function() : (state,token) {
        if (state.generation == token) state.tick();
    }, { NotSaveable = true });
};

// Shutdown and loading a checkpoint clear the world's event queue. Reset
// the tracker once at the common warmup boundary without serializing events.
xr.resumeLevel <- function()
{
    resetTerminal();
    resetAchievements();
    generation++;
    owner = -1;
    seq = -1;
    sample = null;
    drift = null;
    lastRead = lastChange = lastAck = -1.0;
    lastStatus = "";
    objectHands = [null,null];
    eq.visual = null;
    hl2Reset();
    eq.pulseId = eq.fireId = -1;
    eq.fireBits = 0;
    eq.selectId = null;
    tick();
};

if ("dimoboxXR" in ::getroottable() && "release" in ::dimoboxXR && "q_World" in ::getroottable())
    ::dimoboxXR.release(::q_World);
::dimoboxXR <- xr;
if ("LoadMapInternalCont3" in ::getroottable() && !("dimoboxWarmup" in ::getroottable()))
{
    try {
        local original = ::LoadMapInternalCont3;
        ::LoadMapInternalCont3 = function() : (original) {
            original();
            if ("dimoboxXR" in ::getroottable() && ::q_World) {
                try { ::dimoboxXR.resumeLevel(); } catch (ignored) {}
            }
        };
        ::dimoboxWarmup <- true;
    } catch (ignored) {}
}
if ("q_World" in ::getroottable() && ::q_World) xr.tick();

