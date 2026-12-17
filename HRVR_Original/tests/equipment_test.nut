// Run after xr_world_mock, the game's Vector and Quaternion, and dimobox_xr.
local savedEntity = ::CEntity;
local hadPhysic = ("QPhysic" in ::getroottable());
local savedPhysic = hadPhysic ? ::QPhysic : null;
local hadInvalid = ("TRANSFORM_INVALID_ID" in ::getroottable());
if (!hadInvalid) ::TRANSFORM_INVALID_ID <- -1;
local hadCVar = ("CVar" in ::getroottable());
local savedCVar = hadCVar ? ::CVar : null;
::CVar <- {
    independent = 0,
    GetVar = function(name) { assert(name == "g_player_independent_reload"); return this; },
    GetInt = function() { return independent; }
};
::CEntity = {
    IsNull = function(e) { return e == null; },
    parentId = 45,
    GetParentEntityId = function(e) { return parentId; }
};
::QPhysic <- {
    joint = ::Vector(), jointRot = ::Quaternion(),
    GetWorldPosition = function(id) {
        if (id == 2) return ::Vector(0,0.07919,0.00290);
        if (id == 3) return ::Vector(0,0.85958,0.09104);
        return joint;
    },
    GetWorldRotation = function(id) { return jointRot; }
};
local mock = {
    qm_CachedCameraOrientation = ::Quaternion(),
    qm_CachedCameraPos = ::Vector(0,0,0),
    hp = 42.0, ammo1 = 47.5, ammo2 = 80.0, swordTime = -1,
    max1 = 200.0, max2 = 320.0, level = 1, xp = 1500,
    qm_LevelExp = [0,1000,2000,4000],
    slot = 1, locked = false, katana = false, selected = 0, selects = 0,
    stopped = 0, presses = 0, releases = 0, visible = true, qm_Usable = -1,
    qm_WeaponNonvisible = false, qm_PlayerControlsDevice = -1,
    leftSocket = false, socketUsed = "", holstered = false, writes = 0,
    qm_Equipped = true, qm_UseClips = false, qm_Template = { AmmoType = "EP1" },
    qm_WeaponModeActive = [-1,-1,2], clip = 18, inInventory = true,
    WEAPON_CIRCLE_SLOT = [
        { Slot = 3, Mode = 1 }, { Slot = 1, Mode = 5 },
        { Slot = 2, Mode = 1 }, { Slot = 2, Mode = 2 }, { Slot = 2, Mode = 3 },
        { Slot = 2, Mode = 4 }, { Slot = 2, Mode = 5 }, { Slot = 1, Mode = 1 },
        { Slot = 1, Mode = 2 }, { Slot = 1, Mode = 3 }, { Slot = 1, Mode = 4 }
    ],
    qm_WeaponIsUnHolster = true, reloading = false, cooldown = false,
    mode = 1, modeCalls = 0, unlocked = [true, false, true, false, true],
    GetCurrentMode = function() { return mode; },
    CanChangeWeapon = function() { return !reloading; },
    IsModeEnabled = function(idx) {
        assert(idx >= 0 && idx <= 12 && idx % 3 == 0);
        return unlocked[idx / 3];
    },
    SelectWeaponMode = function(choice) {
        modeCalls++;
        if (cooldown) return false;
        mode = choice;
        return true;
    },
    pos = ::Vector(0,0,0), rot = ::Quaternion(),
    GetUser = function() { return this; }, GetPC = function() { return this; },
    GetWeapon = function() { return this; }, GetInventory = function() { return this; },
    GetItem = function(key) { return inInventory ? this : null; },
    GetSlot = function() { return "W" + slot; }, GetId = function() { return 45; },
    GetStats = function() { return this; }, GetClip = function() { return clip; },
    GetCounter = function(name) {
        switch (name)
        {
            case "HP": return hp;
            case "HP_max": return 120;
            case "HPPickupsReserve": return 20;
            case "SP": return 30;
            case "SP_max": return 60;
            case "EP1": return ammo1;
            case "EP2": return ammo2;
            case "EP1_max": return max1;
            case "EP2_max": return max2;
            case "Level": return level;
            case "XP": return xp;
            case "SkillPoints": return points;
        }
        throw "Unexpected counter " + name;
    },
    GetPrivateVal = function(key) {
        if (key == "weapons_locked") return locked;
        if (key == "LastKatanaCollisionWithObjectTime") return swordTime;
        if (key == "hack_switchFlamerAttachements") return leftSocket;
        throw "Unexpected private key " + key;
    },
    AllowChangeWeapon = function(idx = 0) { return true; },
    IsKatanaEnabled = function() { return katana; },
    PCSelectWeapon = function(idx) { selected = idx; selects++; },
    AllowFire = function() { return true; },
    PCFire = function(button) { assert(button == 1); presses++; qm_WeaponModeActive[0] = 0; },
    PCFireStop = function(button) {
        if (slot == 3) { assert(button == 1); releases++; }
        else stopped++;
        qm_WeaponModeActive[button - 1] = -1;
    },
    IsWeaponHolstered = function() { return holstered; },
    GetEntity = function() { return this; },
    GetPosition = function() { return pos; }, GetOrientation = function() { return rot; },
    GetWorldPosition = function() { return pos; }, GetWorldOrientation = function() { return rot; },
    SetPosition = function(x,y,z) { writes++; pos = ::Vector(x,y,z); },
    SetOrientation = function(w,x,y,z) { writes++; rot = ::Quaternion(w,x,y,z); },
    SetVisible = function(b) { visible = b; },
    GetAttachmentTransformId = function(name) {
        socketUsed = name;
        if (name == "right_weapon" || name == "left_weapon") return 1;
        if (name == "blade_start_attachment") return 2;
        if (name == "blade_end_attachment") return 3;
        throw "Unexpected attachment";
    }
};
local bridge = ::dimoboxXR;
local pc = { id = 4 };
local hand = { valid = true, trigger = true, grab = false, pos = ::Vector(0.1,0.35,-0.2),
               dir = ::Vector(0,1,0), up = ::Vector(0,0,1) };
local offhand = clone hand; offhand.trigger = false;
local d = { slot = 1, hands = [offhand,hand], mainHand = 1, twoHand = false,
            aim = null, selectId = 0, swingId = 0 };
local tick = function(t) : (bridge,mock,pc,d) {
    bridge.equipment(mock,pc,d,t);
    assert(!bridge.eq.warned && !bridge.eq.visualWarned);
};
if (!("contactR" in bridge)) bridge.contactR <- 0;
local contacts = bridge.contactR;
mock.qm_StaminaProc <- 0.375;
mock.points <- 12;
tick(1.0);
assert(bridge.skillPoints == 12);
assert(bridge.eq.fireBits == 1);
bridge.terminalState=1;
tick(1.00001);
assert(!bridge.eq.fireBits && !bridge.modeMask);
bridge.terminalState=0;
assert(bridge.staminaFraction == 375);
assert(bridge.health == 42 && bridge.armor == 50 && bridge.ammo == 47);
assert(bridge.ammoFraction == 238 && bridge.xpFraction == 500);
mock.level = 2; mock.xp = 2000; mock.max1 = 0;
mock.qm_StaminaProc = 1.04;
mock.points = 0;
tick(1.0001);
assert(bridge.skillPoints == 0);
assert(bridge.staminaFraction == 1000);
assert(bridge.ammoFraction == 0 && bridge.xpFraction == 0);
mock.xp = 2500; mock.max1 = 95;
tick(1.0002);
assert(bridge.ammoFraction == 500 && bridge.xpFraction == 250);
mock.xp = 6000; mock.max1 = 25;
tick(1.0003);
assert(bridge.ammoFraction == 1000 && bridge.xpFraction == 1000);
mock.xp = 1500; mock.level = 1; mock.max1 = 200;
assert(bridge.equipped == 1 && bridge.shots == 0);
assert(bridge.modeMask == 21 && bridge.modeCurrent == 1);
local checkGun = function(pivot) : (mock,hand) {
    local worldRot = mock.rot * ::QPhysic.jointRot;
    local worldPos = ::QPhysic.joint + ::QPhysic.jointRot.Rotate(mock.pos);
    local camera = mock.qm_CachedCameraOrientation;
    local palm = mock.qm_CachedCameraPos + camera.Rotate(hand.pos);
    assert((worldPos + worldRot.Rotate(pivot)).Distance(palm) < 0.0001);
    assert(worldRot.Rotate(::Vector(0,1,0)).Distance(camera.Rotate(hand.dir)) < 0.0001);
    assert(worldRot.Rotate(::Vector(0,0,1)).Distance(camera.Rotate(hand.up)) < 0.0001);
};
checkGun(::Vector(0,0.13,0.11));
d.gunOverlay <- true;
tick(1.001);
assert(bridge.gunHidden && !bridge.bladeHidden && !mock.visible);
mock.visible = true; // delayed PostEquip
tick(1.002);
assert(bridge.gunHidden && !mock.visible);
mock.unlocked[0] = false;
tick(1.003);
assert(!bridge.gunHidden && mock.visible);
mock.unlocked[0] = true;
mock.inInventory = false;
tick(1.004);
assert(!bridge.gunHidden && mock.visible && bridge.modeMask == 0);
mock.inInventory = true; mock.mode = 0;
tick(1.005);
assert(!bridge.gunHidden && mock.visible && bridge.modeCurrent == 0);
mock.mode = 1;
tick(1.006);
assert(bridge.gunHidden && !mock.visible);
::CEntity.parentId = 91;
tick(1.007);
assert(!bridge.gunHidden && mock.visible);
::CEntity.parentId = 0;
local beforeWrites = mock.writes;
tick(1.0071);
assert(bridge.gunHidden && !mock.visible && mock.writes == beforeWrites);
mock.inInventory = false;
tick(1.0072);
assert(!bridge.gunHidden && mock.visible && mock.writes == beforeWrites);
mock.inInventory = true; d.gunOverlay = false;
tick(1.0073);
assert(!bridge.gunHidden && mock.visible && mock.writes == beforeWrites);
mock.qm_Equipped = false; d.gunOverlay = true;
tick(1.0074);
assert(!bridge.gunHidden && mock.visible && mock.writes == beforeWrites);
mock.qm_Equipped = true;
::CEntity.parentId = 45;
mock.pos = ::Vector(); // reattached by stock QWeapon.AttachModel
::QPhysic.joint = ::Vector(5,0,0);
tick(1.008);
assert(!bridge.gunHidden && mock.visible);
::QPhysic.joint = ::Vector();
d.gunOverlay = false;
tick(1.009);
assert(!bridge.gunHidden && mock.visible);
d.modeId <- 1; d.modeSlot <- 1; d.modeChoice <- 5;
tick(1.01);
assert(mock.modeCalls == 1 && bridge.modeCurrent == 5);
d.modeChoice = 3;
tick(1.02);
assert(mock.modeCalls == 1 && bridge.modeCurrent == 5);
d.modeId++; d.modeChoice = 2;
tick(1.03);
mock.unlocked[1] = true;
tick(1.04);
assert(bridge.modeMask == 23 && mock.modeCalls == 1);
d.modeId++; d.modeSlot = 2;
tick(1.05);
d.modeSlot = 1;
tick(1.06);
assert(mock.modeCalls == 1);
d.modeId++; mock.cooldown = true;
tick(1.07);
mock.cooldown = false;
tick(1.08);
assert(bridge.modeCurrent == 5 && mock.modeCalls == 2);
d.modeId++; d.modeChoice = 5;
tick(1.09);
assert(mock.modeCalls == 2);
hand.dir = ::Vector(1,0,0);
hand.up = ::Vector(0,1,0);
tick(1.1);
assert(bridge.shots == 0);
assert(mock.rot.Rotate(::Vector(0,1,0)).Distance(hand.dir) < 0.0001);
assert(mock.rot.Rotate(::Vector(0,0,1)).Distance(hand.up) < 0.0001);
checkGun(::Vector(0,0.13,0.11));
hand.dir = ::Vector(0,1,0);
hand.up = ::Vector(0,0,1);
mock.ammo1 -= 0.5;
tick(1.2);
assert(bridge.shots == 1 && bridge.ammo == 47);
mock.ammo1 += 1.0;
tick(1.3);
assert(bridge.shots == 1);
d.selectId++; d.slot = 3;
tick(1.4);
assert(bridge.equipped == 1 && bridge.lastSelection == 1 && mock.selects == 0);
d.selectId++; d.slot = 0;
tick(1.5);
assert(bridge.equipped == 0 && !mock.visible && mock.qm_WeaponModeActive[2] == 2);
assert(bridge.ammoFraction == 0 && bridge.xpFraction == 500);
assert(bridge.modeMask == 0 && bridge.modeCurrent == 0);
d.selectId++; d.slot = 2;
d.modeId++; d.modeSlot = 2; d.modeChoice = 4;
tick(1.6);
assert(mock.visible && mock.selected == 2 && mock.selects == 1 && bridge.lastSelection == 2);
assert(bridge.modeMask == 0);
mock.slot = 2; mock.qm_Template.AmmoType = "EP2";
mock.unlocked = [true, false, false, true, false]; mock.mode = 1;
mock.qm_WeaponIsUnHolster = false;
tick(1.65);
assert(bridge.equipped == -1 && bridge.lastSelection == 2 && bridge.modeMask == 0);
mock.qm_WeaponIsUnHolster = true;
mock.rot = ::Quaternion(31,17,-23);
tick(1.7);
assert(bridge.lastSelection == 3 && bridge.equipped == 2 && bridge.ammo == 80);
assert(bridge.ammoFraction == 250 && bridge.xpFraction == 500);
assert(bridge.modeMask == 9 && bridge.modeCurrent == 1 && mock.modeCalls == 2);
checkGun(::Vector(0,0.16,0.10));
mock.leftSocket = true;
tick(1.705);
assert(mock.socketUsed == "left_weapon");
mock.leftSocket = false;
d.gunOverlay = true;
mock.reloading = true; d.modeId++;
tick(1.71);
assert(bridge.modeMask == 0 && mock.modeCalls == 2);
assert(bridge.gunHidden && !mock.visible);
::CVar.independent = 1;
tick(1.72);
assert(bridge.modeMask == 9 && mock.modeCalls == 2);
d.modeId++;
tick(1.73);
assert(mock.modeCalls == 3 && bridge.modeCurrent == 4);
mock.reloading = false; mock.qm_UseClips = true;
mock.qm_Template.DisabledOnEmptyAmmo <- true; mock.ammo2 = 0;
d.modeId++; d.modeChoice = 1;
tick(1.74);
assert(bridge.modeMask == 0 && mock.modeCalls == 3);
mock.ammo2 = 80;
local beforeStop = mock.stopped;
bridge.equipment(mock,null,null,1.75);
assert(bridge.ammoFraction == 0 && bridge.xpFraction == 0);
assert(bridge.modeMask == 0 && bridge.modeCurrent == 0);
assert(mock.stopped == beforeStop + 1 && mock.visible && !bridge.gunHidden);
bridge.equipment(mock,null,null,1.751);
assert(mock.stopped == beforeStop + 1);
d.modeId++;
tick(1.76);
assert(bridge.modeMask == 9 && bridge.modeCurrent == 4 && mock.modeCalls == 3);
tick(1.8);
mock.clip--;
tick(1.9);
assert(bridge.shots == 2 && bridge.ammo == 17);
mock.clip = 18;
tick(1.91);
assert(bridge.shots == 2 && bridge.ammo == 18);
mock.holstered = true;
tick(1.92);
assert(mock.visible && !bridge.gunHidden && bridge.modeMask == 0);
mock.holstered = false;
tick(1.93);
assert(!mock.visible && bridge.gunHidden);
d.selectId++; d.slot = 1; mock.inInventory = false;
tick(1.94);
assert(mock.visible && !bridge.gunHidden && bridge.eq.pending == -1 && mock.selects == 1);
mock.inInventory = true; mock.qm_PlayerControlsDevice = 10;
d.selectId++;
tick(1.95);
assert(bridge.eq.pending == -1 && mock.selects == 1);
mock.qm_PlayerControlsDevice = -1;
mock.locked = true;
d.selectId++; d.slot = 1;
tick(2.0);
assert(mock.selects == 1 && bridge.equipped == 2);
assert(bridge.modeMask == 0);
mock.locked = false; mock.katana = true;
d.selectId++; d.slot = 3;
tick(2.1);
assert(mock.selected == 3 && mock.selects == 2);
mock.slot = 3;
mock.rot = ::Quaternion(31,17,-23);
tick(2.2);
assert(bridge.equipped == 3 && bridge.ammo == -1);
assert(bridge.ammoFraction == 0 && bridge.xpFraction == 500);
assert(bridge.modeMask == 0 && bridge.modeCurrent == 0);
// The handle must ignore both the authored draw pose and the bend of
// the FX attachments. Rebuild the parent-to-world transform explicitly.
local checkSword = function(offset) : (mock,hand) {
    local worldRot = mock.rot * ::QPhysic.jointRot;
    local worldPos = ::QPhysic.joint + ::QPhysic.jointRot.Rotate(mock.pos);
    local camera = mock.qm_CachedCameraOrientation;
    local palm = mock.qm_CachedCameraPos + camera.Rotate(hand.pos);
    assert(worldRot.Rotate(::Vector(0,1,0)).Distance(camera.Rotate(hand.dir)) < 0.0001);
    assert(worldRot.Rotate(::Vector(0,0,1)).Distance(camera.Rotate(hand.up)) < 0.0001);
    assert((worldPos + worldRot.Rotate(::Vector(0,-offset,0))).Distance(palm) < 0.0001);
};
checkSword(0.12);
::QPhysic.joint = ::Vector(0.12,0.04,-0.16);
::QPhysic.jointRot = ::Quaternion(22,11,45);
mock.qm_CachedCameraOrientation = ::Quaternion(90,17,-13);
hand.dir = ::Vector(1,0,0); hand.up = ::Vector(0,1,0);
local support = clone hand;
d.hands[0] = support;
d.twoHand = true; d.aim = ::Vector(0,1,0);
support.pos = hand.pos - hand.dir * 0.14;
tick(2.21); checkSword(0.05);
support.pos = hand.pos + hand.dir * 0.12;
tick(2.22); checkSword(0.18);
d.mainHand = 0; d.hands = [hand,support];
tick(2.23); checkSword(0.18);
d.twoHand = false;
tick(2.24); checkSword(0.12);
d.mainHand = 1; d.hands = [support,hand];
d.swingId++; tick(2.3); tick(2.32);
assert(mock.presses == 0 && mock.visible && !bridge.bladeHidden);
assert(bridge.fallbackSlash(mock,d,2.32));
assert(!bridge.fallbackSlash(mock,d,2.33));
assert(mock.presses == 1 && !mock.releases);
mock.swordTime = 2.4;
tick(2.4);tick(2.45);
assert(mock.releases == 1 && bridge.contactR == contacts + 1);
d.overlay <- true;
tick(2.46);
assert(!mock.visible && bridge.bladeHidden);
mock.visible = true; // delayed QWeapon.PostEquip
tick(2.47);
assert(!mock.visible && bridge.bladeHidden);
d.overlay = false;
tick(2.48);
assert(mock.visible && !bridge.bladeHidden);
d.overlay = true;
tick(2.49);
assert(!mock.visible && bridge.bladeHidden);
::CEntity.parentId = 0;
mock.pos = ::Vector();
beforeWrites = mock.writes;
tick(2.495);
assert(!mock.visible && bridge.bladeHidden && !bridge.gunHidden && mock.writes == beforeWrites);
hand.valid = false;
tick(2.50);
assert(mock.visible && !bridge.bladeHidden && bridge.equipped == -1 && bridge.modeMask == 0);
assert(mock.writes == beforeWrites);
::CEntity.parentId = 45;
hand.valid = true;
d.selectId++; d.slot = 1;
tick(2.51);
assert(mock.selects == 2 && bridge.equipped == 3 && !bridge.bladeHidden);
d.slot = 3;
d.swingId++; tick(2.7);
assert(bridge.fallbackSlash(mock,d,2.7));
assert(mock.presses == 2);
bridge.equipment(mock,null,null,2.71);
assert(mock.releases == 2 && mock.visible && mock.pos.LengthSq() < 0.000001);
assert(bridge.equipped == -1 && bridge.ammo == -1 && !bridge.bladeHidden);
d.swingId++;
tick(3.0);
assert(mock.presses == 2);
bridge.equipment(mock,null,null,3.01);
// Both fire buttons held through a tracking loss must be released once.
// Ignore an old holster request after resuming and reset the ammo baseline.
mock.slot = 2; d.slot = 2; d.modeSlot = 2;
mock.qm_UseClips = false; mock.ammo2 = 60;
support.trigger = true;
tick(3.1);
assert(bridge.eq.fireBits == 3 && bridge.shots == 2 && bridge.gunHidden);
beforeStop = mock.stopped;
hand.valid = false;
tick(3.2);
tick(3.21);
assert(mock.stopped == beforeStop+2 && mock.visible && !bridge.gunHidden);
assert(bridge.eq.fireBits == 0 && bridge.lastSelection == 0 && bridge.eq.pending == -1);
mock.ammo2 = 29;
d.selectId++; d.slot = 0; hand.valid = true;
tick(3.3);
assert(bridge.shots == 2 && bridge.equipped == 2 && bridge.ammo == 29 && mock.visible);
d.slot = 2; hand.trigger = false;
tick(3.4);
assert(bridge.eq.fireBits == 2);
mock.ammo2 -= 0.25;
tick(3.5);
assert(bridge.shots == 3);
d.selectId++; d.slot = 0;
tick(3.6);
assert(bridge.equipped == 0 && !bridge.gunHidden && !mock.visible && mock.stopped == beforeStop+3);
d.selectId++; d.slot = 2;
tick(3.7);
assert(bridge.equipped == 2 && bridge.gunHidden && !mock.visible);
d.selectId++; d.slot = 1;
tick(3.8);
assert(bridge.eq.pending == 1 && !bridge.gunHidden && mock.visible);
local selectedCount = mock.selects;
bridge.equipment(mock,null,null,3.81);
tick(3.9);
assert(bridge.eq.pending == -1 && bridge.equipped == 2 && mock.selects == selectedCount);
bridge.equipment(mock,null,null,4.0);
::CEntity = savedEntity;
if (hadCVar) ::CVar = savedCVar; else delete ::CVar;
if (hadPhysic) ::QPhysic = savedPhysic; else delete ::QPhysic;
if (!hadInvalid) delete ::TRANSFORM_INVALID_ID;
::print("Squirrel equipment, HUD, holsters, mode wheel, transforms, pulses and katana passed\n");

