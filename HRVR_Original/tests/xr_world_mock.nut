const DEG2RAD = 0.017453292519943295
const RAD2DEG = 57.29577951308232
::clock <- 10.0;
::pose <- "1 1 10 0 0 0 1 0";
::ack <- "";
::calls <- 0;
::paused <- false;
::cameraParent <- 18;
::events <- [];
::orientation <- null;
::actualPitch <- null;
::direction <- null;
::QTimer <- { GetEngineTime = function() { return ::clock; } };
::QSystem <- { IsPaused = function() { return ::paused; } };
::QFileSystem <- {
    LoadStringFrom = function(path) {
        assert(path == "data/scriptsbin64/gameplay/debug/dimobox_xr_pose.txt");
        return ::pose;
    }
};
::QFileWriter <- function(path) {
    assert(path == "dimobox_xr_ack.txt");
    return { IsInvalid = function() { return false; }, Save = function(s) { ::ack = s; } };
};
::CPPVec <- {
    GetRotationTo = function(x, y, z) {
        ::direction = ::Vector(x, y, z);
        return ::Vector(0, 0, 0);
    }
};
::CEntity <- {
    GetCamera = function() { return 12; },
    GetParentEntityId = function(cam) { return ::cameraParent; }
};
::behavior <- {
    locked = false, yaw = 0.0,
    IsOrientationLocked = function() { return locked; },
    GetYawOrientation = function() { return yaw; },
    SetAimPitch = function(p) { ::actualPitch = p; }
};
::agent <- {
    GetCreatureBehavior = function() { return ::behavior; },
    SetOrientation = function(w, x, y, z) {
        ::orientation = ::Quaternion(w, x, y, z);
        ::behavior.yaw = ::orientation.GetYaw();
        ::calls++;
    }
};
::CAgent <- {
    GetById = function(id) { return ::agent; },
    IsNull = function(obj) { return obj == null; }
};
::CBehaviorCreature <- { IsNull = function(obj) { return obj == null; } };
::user <- {
    qm_PC = 4, qm_CamNode = 7, qm_FreeCam = false, qm_Cutscene = false,
    qm_InCutscene = false, qm_Dying = false, qm_DeathState = false,
    qm_DisabledControl = 0, qm_HardLandingInProgress = false, qm_UsingSwitch = -1,
    qm_Dialoging = 0, qm_upgradeMachineActive = false, IsCutscenePlaying = function() { return false; }
};
::area <- { qm_WarmupInProgress = false };
::q_World <- {
    qm_CachedCameraOrientation = null,
    GetArea = function() { return ::area; },
    GetUser = function() { return ::user; },
    GetPC = function() { return ::agent; },
    GetById = function(id) { return { GetEntity = function() { return { GetId = function() { return 18; } }; } }; },
    AddGlobalEvent = function(t, fn, info) { assert(info.NotSaveable); ::events.push(fn); }
};
