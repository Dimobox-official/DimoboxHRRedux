// Original Redux equipment. Included in the same scope as "local xr".
// Use the normal inventory, no extra items, permanent unlocks or class changes.
xr.shots <- 0;
xr.equipped <- -1;
xr.lastSelection <- 0;
xr.health <- -1;
xr.armor <- -1;
xr.ammo <- -1;
xr.ammoFraction <- 0;
xr.xpFraction <- 0;
xr.staminaFraction <- 0;
xr.skillPoints <- 0;
xr.modeMask <- 0;
xr.modeCurrent <- 0;
xr.bladeHidden <- false;
xr.gunHidden <- false;
xr.eq <- {
    selectId = null, pending = -1, deadline = 0.0, holsterId = -1, modeId = null,
    fireId = -1, fireBits = 0,
    pulseId = -1, releaseAt = 0.0, nextCut = 0.0, lastContact = -1,
    lastCost = null, lastId = -1, lastPool = null, lastPulse = -1.0, nextContact = 0.0,
    visual = null, warned = false, visualWarned = false
};

xr.gauge <- function(value, maximum, scale = 100, empty = -1)
{
    if (maximum <= 0.0) return empty;
    if (value <= 0.0) return 0;
    if (value >= maximum) return scale;
    return (value.tofloat() * scale / maximum + 0.5).tointeger();
};

xr.weaponSlot <- function(weapon)
{
    if (!weapon) return 0;
    local key = weapon.GetSlot();
    if (key == "W1") return 1;
    if (key == "W2") return 2;
    if (key == "W3") return 3;
    return -1;
};

xr.weaponReady <- function(user, weapon)
{
    return weapon && weapon.qm_Equipped && user.qm_WeaponIsUnHolster &&
           !user.IsWeaponHolstered() && !user.qm_WeaponNonvisible;
};

xr.canSwap <- function(weapon)
{
    return !weapon || weapon.CanChangeWeapon() ||
           ::CVar.GetVar("g_player_independent_reload").GetInt() != 0;
};

// Controls sends the normal mouse bindings. Clear held and pending presses on
// loss of tracking without stopping the weapon's continuous mode 2 (idle FX).
xr.releaseFire <- function(world)
{
    local buttons = eq.fireBits, id = eq.fireId;
    eq.fireBits = 0;
    eq.fireId = -1;
    if (!world || !buttons) return;
    local actor = world.GetPC(), weapon = actor ? actor.GetWeapon() : null;
    if (!weapon || weapon.GetId() != id) return;
    local user = world.GetUser();
    if (buttons & 1) user.PCFireStop(1);
    if (buttons & 2) user.PCFireStop(2);
};

xr.equipmentStats <- function(user, actor, weapon, slot, data, now)
{
    local hand = data.mainHand;
    local stats = actor.GetStats();
    health = gauge(stats.GetCounter("HP"), stats.GetCounter("HP_max") - stats.GetCounter("HPPickupsReserve"));
    armor = gauge(stats.GetCounter("SP"), stats.GetCounter("SP_max"));
    staminaFraction = gauge(user.qm_StaminaProc, 1.0, 1000, 0);
    skillPoints = stats.GetCounter("SkillPoints").tointeger();
    if (skillPoints < 0) skillPoints = 0;
    // animatix_hud_3d_bars uses the actual level thresholds. XP is cumulative.
    local level = stats.GetCounter("Level").tointeger(), levels = user.qm_LevelExp;
    xpFraction = 0;
    if (levels && level >= 0 && level + 1 < levels.len())
        xpFraction = gauge(stats.GetCounter("XP") - levels[level], levels[level+1] - levels[level], 1000, 0);
    ammoFraction = 0;
    local id = weapon ? weapon.GetId() : -1;
    local amount = null, pool = null, buttons = 0;
    if (slot == 1 || slot == 2)
    {
        // Stock CLN and NRG have NoClipReload and use the game's own reload
        // timers. Clip-based variants instead refill through QWeapon.ChangeClip.
        // Compare the raw values before converting to the integer HUD field.
        local energy = weapon.qm_Template.AmmoType;
        pool = weapon.qm_UseClips ? "Clip" : energy;
        amount = weapon.qm_UseClips ? weapon.GetClip() : stats.GetCounter(pool);
        if (equipped == slot && (energy == "EP1" || energy == "EP2"))
        {
            local reserve = weapon.qm_UseClips ? stats.GetCounter(energy) : amount;
            ammoFraction = gauge(reserve, stats.GetCounter(energy + "_max"), 1000, 0);
        }
        local other = data.hands[1 - hand];
        if (!terminalState && data.slot == slot && eq.pending == -1 && eq.holsterId != id)
        {
            if (data.hands[hand].trigger) buttons = buttons | 1;
            if (other.valid && other.trigger && !other.grab) buttons = buttons | 2;
        }
        if (id == eq.lastId && pool == eq.lastPool && eq.lastCost != null &&
            amount < eq.lastCost - 0.00001 && (buttons || eq.fireBits) &&
            now - eq.lastPulse >= 0.035 && eq.holsterId != id && eq.pending == -1)
        {
            shots++;
            eq.lastPulse = now;
        }
    }
    else if (slot == 3)
    {
        local hit = weapon.GetPrivateVal("LastKatanaCollisionWithObjectTime");
        if (hit != null && hit > 0 && id == eq.lastId && hit != eq.lastContact && now >= eq.nextContact &&
            eq.holsterId != id && eq.pending == -1 && data.slot == 3)
        {
            local physical = ("objectHands" in this) ? objectHands[hand] : null;
            if (physical == null || now >= physical.nextContact)
            {
                if (hand == 0) contactL++; else contactR++;
                eq.nextContact = now + 0.20;
                if (physical != null) physical.nextContact = eq.nextContact;
            }
        }
        eq.lastContact = hit;
    }
    eq.lastPool = pool;
    eq.lastCost = amount;
    eq.lastId = id;
    eq.fireBits = buttons;
    eq.fireId = buttons ? id : -1;
    ammo = amount == null ? -1 : amount.tointeger();
};

// Mirror QUser.PCWeaponCircle without pausing or opening the flat HUD.
// The pose repeats the last confirmation. Consume it even when rejected.
xr.equipmentModes <- function(user, actor, weapon, data)
{
    modeMask = 0;
    modeCurrent = 0;
    local request = ("modeId" in data) ? data.modeId : 0;
    local fresh = eq.modeId != null && request > eq.modeId;
    if (eq.modeId == null || fresh) eq.modeId = request;
    if ((equipped != 1 && equipped != 2) || eq.pending != -1 || !weaponReady(user, weapon)) return;
    local current = weapon.GetCurrentMode();
    if (current >= 1 && current <= 5) modeCurrent = current;
    if (actor.GetPrivateVal("weapons_locked") ||
        !user.AllowChangeWeapon(equipped) || actor.GetInventory().GetItem("W" + equipped) != weapon ||
        !canSwap(weapon)) return;
    local def = weapon.qm_Template;
    if ("DisabledOnEmptyAmmo" in def && def.DisabledOnEmptyAmmo &&
        actor.GetStats().GetCounter(def.AmmoType) <= 0.0) return;

    // Each group contains three internal fire entries. The primary entry
    // controls whether the corresponding 1-based selection is available.
    foreach (entry in user.WEAPON_CIRCLE_SLOT)
    {
        if (entry.Slot != equipped || entry.Mode < 1 || entry.Mode > 5) continue;
        local index = entry.Mode - 1;
        if (weapon.IsModeEnabled(index * 3)) modeMask = modeMask | (1 << index);
    }
    if (!fresh || !("modeChoice" in data) || !("modeSlot" in data) ||
        data.modeSlot != equipped || data.slot != equipped || !data.hands[data.mainHand].valid) return;
    local choice = data.modeChoice;
    if (choice < 1 || choice > 5 || choice == current || !(modeMask & (1 << (choice - 1)))) return;
    // Preserve QWeapon's normal cooldown and animation. Report the actual
    // mode even if it refused or deferred the change.
    weapon.SelectWeaponMode(choice);
    current = weapon.GetCurrentMode();
    modeCurrent = (current >= 1 && current <= 5) ? current : 0;
};

// Redux rotations compose child * parent. Build an orthonormal local frame
// from direction and controller up, including roll around local +Y.
xr.gripOrientation <- function(forward, up)
{
    local deg = 57.29577951308232;
    local yaw = ::atan2(forward.X, forward.Y) * deg;
    local pitch = ::atan2(-forward.Z, ::sqrt(forward.X*forward.X + forward.Y*forward.Y)) * deg;
    local look = ::Quaternion(yaw, pitch, 0);
    local localUp = look.UnitInversed().MulByVector(up);
    if (localUp.X*localUp.X + localUp.Z*localUp.Z < 0.0001) return look;
    return ::Quaternion(0, 0, ::atan2(-localUp.X, localUp.Z)*deg) * look;
};

xr.releaseVisual <- function(world)
{
    bladeHidden = false;
    gunHidden = false;
    local old = eq.visual;
    eq.visual = null;
    if (old == null || !world) return;
    local actor = world.GetPC();
    local current = actor ? actor.GetWeapon() : null;
    if (!current || current.GetId() != old.id || !current.qm_Equipped) return;
    local entity = current.GetEntity();
    if (::CEntity.IsNull(entity) || entity.GetId() != old.entity) return;
    if (old.hidden) entity.SetVisible(true);
    if (old.pos == null || ::CEntity.GetParentEntityId(entity) != old.parentId) return;
    entity.SetPosition(old.pos.X, old.pos.Y, old.pos.Z);
    local q = old.rot;
    entity.SetOrientation(q.W, q.X, q.Y, q.Z);
};

xr.equipmentModel <- function(world, actor, weapon, slot, data)
{
    bladeHidden = false;
    gunHidden = false;
    local hand = data.hands[data.mainHand];
    if (slot < 1 || !weaponReady(world.GetUser(), weapon) || !hand.valid ||
        eq.pending != -1 || (equipped > 0 && data.slot != equipped))
    {
        releaseVisual(world);
        return;
    }
    local entity = weapon.GetEntity(), parentEntity = actor.GetEntity();
    if (::CEntity.IsNull(entity) || ::CEntity.IsNull(parentEntity))
    {
        releaseVisual(world);
        return;
    }
    local id = weapon.GetId();
    local parentId = ::CEntity.GetParentEntityId(entity);
    // A skeleton transform can have no corresponding CEntity. In that case
    // GetParentEntityId returns zero even for the stock right_weapon socket.
    // Trust visibility only for this equipped inventory instance. Never
    // assume a local transform basis when the parent entity is unknown.
    if (id <= 0 || entity.GetId() <= 0 || (parentId > 0 && parentId != parentEntity.GetId()) ||
        actor.GetWeapon() != weapon || actor.GetInventory().GetItem("W" + slot) != weapon)
    {
        releaseVisual(world);
        return;
    }
    local confirmed = slot == equipped && data.slot == equipped && lastSelection == data.selectId;
    local replaceBlade = confirmed && equipped == 3 && ("overlay" in data) && data.overlay;
    // modeMask can temporarily be zero during a reload. Check the actual
    // upgrade instead, otherwise a burst alternates both renderers.
    local replaceGun = confirmed && (slot == 1 || slot == 2) && ("gunOverlay" in data) &&
                       data.gunOverlay && modeCurrent > 0 && modeCurrent <= 5 &&
                       weapon.IsModeEnabled((modeCurrent - 1) * 3);
    if (eq.visual != null && (eq.visual.id != id || eq.visual.entity != entity.GetId() ||
        eq.visual.parentId != parentId))
        releaseVisual(world);
    if (eq.visual == null)
    {
        eq.visual = {
            id = id, entity = entity.GetId(), parentId = parentId,
            pos = parentId > 0 ? ::Vector(entity.GetPosition()) : null,
            rot = parentId > 0 ? ::Quaternion(entity.GetOrientation()) : null,
            hidden = false
        };
    }
    // QWeapon.PostEquip can re-enable visibility after the equip event.
    // Hide only the live weapon entity. The original upper-body chunk also
    // contains the player's torso and has no readback for previous visibility.
    if (equipped == 0 || parentId <= 0)
    {
        local hide = equipped == 0 || replaceBlade || replaceGun;
        if (hide || eq.visual.hidden) entity.SetVisible(!hide);
        eq.visual.hidden = hide;
        bladeHidden = replaceBlade;
        gunHidden = replaceGun;
        return;
    }
    local camera = ::Quaternion(world.qm_CachedCameraOrientation);
    local socket = weapon.GetPrivateVal("hack_switchFlamerAttachements") ? "left_weapon" : "right_weapon";
    local joint = parentEntity.GetAttachmentTransformId(socket);
    if (joint == null || joint < 0 || joint == TRANSFORM_INVALID_ID)
    {
        releaseVisual(world);
        eq.visualWarned = true;
        return;
    }
    local origin = ::Vector(::QPhysic.GetWorldPosition(joint));
    local inverse = ::Quaternion(::QPhysic.GetWorldRotation(joint)).UnitInversed();
    // Same +Y axis and model-space grip points as HRMOD_port/vrplay.inc.
    // Never bake the animated draw/reload pose into the controller basis.
    local rot = gripOrientation(hand.dir, hand.up) * camera;
    local grip = ::Vector(world.qm_CachedCameraPos) + camera.MulByVector(hand.pos);
    local pivot = slot == 1 ? ::Vector(0, 0.13, 0.11) :
                 (slot == 2 ? ::Vector(0, 0.16, 0.10) : ::Vector(0, -swordGuard(data), 0));
    local pos = inverse.MulByVector(grip - rot.MulByVector(pivot) - origin);
    if (pos.LengthSq() > 6.25) { releaseVisual(world); return; }
    local q = rot * inverse;
    entity.SetPosition(pos.X, pos.Y, pos.Z);
    entity.SetOrientation(q.W, q.X, q.Y, q.Z);
    if (replaceBlade || replaceGun) entity.SetVisible(false);
    else if (eq.visual.hidden) entity.SetVisible(true);
    eq.visual.hidden = replaceBlade || replaceGun;
    // Set only after successful hide and transform. An invalid attachment
    // restores stock rendering and leaves the overlay unacknowledged.
    bladeHidden = replaceBlade;
    gunHidden = replaceGun;
};

xr.finishCut <- function(world)
{
    if (eq.pulseId == -1) return;
    local actor = world ? world.GetPC() : null;
    local current = actor ? actor.GetWeapon() : null;
    local id = eq.pulseId;
    eq.pulseId = -1;
    if (current && current.GetId() == id && weaponSlot(current) == 3)
        world.GetUser().PCFireStop(1);
};

// Physical contact owns damage. objects.nut calls this only for an enemy
// contact for which it could not prepare the native damage request.
xr.fallbackSlash <- function(world,data,now)
{
    if (!world || !data || equipped != 3 || data.slot != 3 || !data.hands[data.mainHand].valid ||
        eq.pending != -1 || eq.pulseId != -1 || now < eq.nextCut) return false;
    local actor = world.GetPC(), user = world.GetUser();
    local weapon = actor ? actor.GetWeapon() : null;
    if (weaponSlot(weapon) != 3 || !weaponReady(user, weapon) || eq.holsterId == weapon.GetId() ||
        !user.AllowFire() || user.qm_Usable != -1 || weapon.qm_WeaponModeActive[0] != -1 ||
        weapon.qm_WeaponModeActive[1] != -1) return false;
    eq.pulseId = weapon.GetId();
    eq.releaseAt = now + 0.055;
    eq.nextCut = now + 0.22;
    user.PCFire(1);
    return true;
};

xr.updateEquipment <- function(world,pc,data,now)
{
    local actor = world.GetPC(), user = world.GetUser();
    local weapon = actor.GetWeapon(), slot = weaponSlot(weapon);
    local id = weapon ? weapon.GetId() : -1;
    if (eq.pulseId != -1 && (now >= eq.releaseAt || id != eq.pulseId || data.slot != 3 ||
        !weaponReady(user, weapon)))
        finishCut(world);
    if (id != eq.holsterId) eq.holsterId = -1;
    // The sender survives script reloads and repeats its last selection.
    // Baseline on the first tracked sample, including after a pause.
    if (eq.selectId == null) eq.selectId = data.selectId;
    if (data.selectId > eq.selectId)
    {
        eq.selectId = data.selectId;
        local wanted = data.slot;
        local allowed = !terminalState && eq.pending == -1 && !actor.GetPrivateVal("weapons_locked") &&
            user.qm_PlayerControlsDevice == -1 && user.AllowChangeWeapon(wanted) && canSwap(weapon);
        if (allowed && wanted == 0 && slot > 0 && weaponReady(user, weapon))
        {
            releaseFire(world);
            eq.holsterId = id;
        }
        else if (allowed && wanted >= 1 && wanted <= 3 && (wanted != 3 || user.IsKatanaEnabled()))
        {
            local item = actor.GetInventory().GetItem("W" + wanted);
            if (item && slot == wanted) eq.holsterId = -1;
            else if (item && !("DisabledOnEmptyAmmo" in item.qm_Template && item.qm_Template.DisabledOnEmptyAmmo &&
                     actor.GetStats().GetCounter(item.qm_Template.AmmoType) <= 0.0))
            {
                releaseFire(world);
                releaseVisual(world);
                user.PCSelectWeapon(wanted);
                eq.pending = wanted;
                eq.deadline = now + 1.5;
            }
        }
    }
    local ready = weaponReady(user, weapon);
    if (eq.pending != -1 && ((slot == eq.pending && ready) || now >= eq.deadline))
    {
        if (slot == eq.pending) eq.holsterId = -1;
        eq.pending = -1;
    }
    if (eq.pending == -1) lastSelection = eq.selectId;
    equipped = !ready ? -1 : (id == eq.holsterId ? 0 : slot);
    if (!ready) releaseFire(world);
    equipmentStats(user, actor, weapon, ready ? slot : -1, data, now);
    if (equipped <= 0) ammo = -1;
    if (!terminalState) equipmentModes(user, actor, weapon, data);
    else {
        modeMask = 0;
        if ("modeId" in data) eq.modeId = data.modeId;
        if (slot == 1 || slot == 2) modeCurrent = weapon.GetCurrentMode();
    }
    try { equipmentModel(world, actor, weapon, slot, data); }
    catch (error)
    {
        if (!eq.visualWarned) ::print("Dimobox XR view model: " + error + "\n");
        eq.visualWarned = true;
        releaseVisual(world);
    }
};

xr.equipment <- function(world,pc,data,now)
{
    if (world && pc && data && "hands" in data && data.hands[data.mainHand].valid)
    {
        try { updateEquipment(world,pc,data,now); return; }
        catch (error)
        {
            if (!eq.warned) ::print("Dimobox XR equipment: " + error + "\n");
            eq.warned = true;
        }
    }
    try { releaseFire(world); } catch (ignored) {}
    try { finishCut(world); } catch (ignored) {}
    try { releaseVisual(world); } catch (ignored) {}
    eq.lastCost = null;
    eq.lastPool = null;
    eq.lastId = -1;
    eq.lastContact = -1;
    eq.lastPulse = -1.0;
    eq.nextCut = 0.0;
    eq.nextContact = 0.0;
    eq.releaseAt = 0.0;
    eq.deadline = 0.0;
    eq.pending = -1;
    eq.selectId = null;
    eq.modeId = null;
    eq.holsterId = -1;
    lastSelection = 0;
    bladeHidden = false;
    gunHidden = false;
    equipped = -1;
    health = -1;
    armor = -1;
    ammo = -1;
    ammoFraction = 0;
    xpFraction = 0;
    staminaFraction = 0;
    skillPoints = 0;
    modeMask = 0;
    modeCurrent = 0;
};


