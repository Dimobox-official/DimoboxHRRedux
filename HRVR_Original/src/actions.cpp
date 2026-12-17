// Dimobox controller layout from HRMOD_port/pc/vr_win.cpp.
#include "actions.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

extern void vrLog(const char* fmt, ...);

namespace {
constexpr const char* hands[] = {"/user/hand/left", "/user/hand/right"};

bool check(XrResult result, const char* operation) {
    if (result == XR_SUCCESS) return true;
    vrLog("OpenXR %s failed (%d)", operation, int(result));
    return false;
}

void readPose(XrSession session, XrActionStateGetInfo& info, XrAction action,
              XrSpace space, XrSpace base, XrTime time, VrPose& out, float* velocity) {
    info.action = action;
    XrActionStatePose state{XR_TYPE_ACTION_STATE_POSE};
    if (xrGetActionStatePose(session, &info, &state) != XR_SUCCESS || !state.isActive) return;
    XrSpaceVelocity speed{XR_TYPE_SPACE_VELOCITY};
    XrSpaceLocation loc{XR_TYPE_SPACE_LOCATION};
    if (velocity) loc.next = &speed;
    constexpr XrSpaceLocationFlags required =
        XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT |
        XR_SPACE_LOCATION_POSITION_TRACKED_BIT | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT;
    if (xrLocateSpace(space, base, time, &loc) != XR_SUCCESS ||
        (loc.locationFlags & required) != required) return;

    const auto& p = loc.pose.position;
    const auto& q = loc.pose.orientation;
    out = VrPose{{p.x,p.y,p.z}, {q.x,q.y,q.z,q.w}, true};
    if (velocity && (speed.velocityFlags & XR_SPACE_VELOCITY_LINEAR_VALID_BIT)) {
        velocity[0] = speed.linearVelocity.x;
        velocity[1] = speed.linearVelocity.y;
        velocity[2] = speed.linearVelocity.z;
    }
}
} // namespace

bool Actions::suggestBindings(XrInstance instance) {
    enum Profile { Touch, Index, Vive, Simple };
    const auto& s = state_;
    auto suggest = [&](Profile profile, const char* name) {
        XrInteractionProfileSuggestedBinding info{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
        if (!check(xrStringToPath(instance, name, &info.interactionProfile), name)) return false;
        XrActionSuggestedBinding bindings[40]{};
        unsigned count = 0;
        for (int h = 0; h < 2; ++h) {
            auto bind = [&](XrAction action, const char* suffix) {
                char path[XR_MAX_PATH_LENGTH];
                std::snprintf(path, sizeof path, "%s%s", hands[h], suffix);
                XrPath id = XR_NULL_PATH;
                if (check(xrStringToPath(instance, path, &id), path))
                    bindings[count++] = {action,id};
            };
            bind(s.grip, "/input/grip/pose");
            bind(s.aim, "/input/aim/pose");
            bind(s.vibration, "/output/haptic");
            bind(s.trigger, profile == Simple ? "/input/select/click" : "/input/trigger/value");
            if (profile == Simple || profile == Vive || (profile == Touch && h == 0))
                bind(s.menu, "/input/menu/click");
            if (profile == Simple) continue;

            bind(s.squeeze, profile == Vive ? "/input/squeeze/click" : "/input/squeeze/value");
            bind(s.stick, profile == Vive ? "/input/trackpad" : "/input/thumbstick");
            bind(s.click, profile == Vive ? "/input/trackpad/click" : "/input/thumbstick/click");
            if (profile == Vive) continue;

            const bool xy = profile == Touch && h == 0;
            bind(s.button1, xy ? "/input/x/click" : "/input/a/click");
            bind(s.button2, xy ? "/input/y/click" : "/input/b/click");
            bind(s.indexTouch, "/input/trigger/touch");
            bind(s.thumbTouch, "/input/thumbstick/touch");
            if (profile == Touch) {
                bind(s.thumbTouch, "/input/thumbrest/touch");
                bind(s.thumbTouch, xy ? "/input/x/touch" : "/input/a/touch");
                bind(s.thumbTouch, xy ? "/input/y/touch" : "/input/b/touch");
            }
        }
        info.suggestedBindings = bindings;
        info.countSuggestedBindings = count;
        return count && check(xrSuggestInteractionProfileBindings(instance, &info), name);
    };
    // Runtimes may support only a subset. Always submit every profile.
    bool any = suggest(Touch, "/interaction_profiles/oculus/touch_controller");
    any |= suggest(Index, "/interaction_profiles/valve/index_controller");
    any |= suggest(Vive, "/interaction_profiles/htc/vive_controller");
    any |= suggest(Simple, "/interaction_profiles/khr/simple_controller");
    return any;
}

bool Actions::init(XrInstance instance, XrSession session) {
    auto& s = state_;
    if (!instance || !session) return false;
    if (s.session) return s.session == session;
    auto fail = [&]() { shutdown(); return false; };
    for (int h = 0; h < 2; ++h) {
        if (!check(xrStringToPath(instance, hands[h], &s.hands[h]), hands[h])) return fail();
    }
    XrActionSetCreateInfo set{XR_TYPE_ACTION_SET_CREATE_INFO};
    std::strcpy(set.actionSetName, "gameplay");
    std::strcpy(set.localizedActionSetName, "Gameplay");
    if (!check(xrCreateActionSet(instance, &set, &s.set), "xrCreateActionSet")) return fail();

    auto create = [&](XrAction& action, const char* name, const char* label, XrActionType type) {
        XrActionCreateInfo info{XR_TYPE_ACTION_CREATE_INFO};
        std::snprintf(info.actionName, sizeof info.actionName, "%s", name);
        std::snprintf(info.localizedActionName, sizeof info.localizedActionName, "%s", label);
        info.actionType = type;
        info.countSubactionPaths = 2;
        info.subactionPaths = s.hands;
        return check(xrCreateAction(s.set, &info, &action), name);
    };
    if (!create(s.grip, "grip_pose", "Grip", XR_ACTION_TYPE_POSE_INPUT) ||
        !create(s.aim, "aim_pose", "Aim", XR_ACTION_TYPE_POSE_INPUT) ||
        !create(s.trigger, "trigger", "Trigger", XR_ACTION_TYPE_FLOAT_INPUT) ||
        !create(s.squeeze, "squeeze", "Squeeze", XR_ACTION_TYPE_FLOAT_INPUT) ||
        !create(s.stick, "stick", "Stick", XR_ACTION_TYPE_VECTOR2F_INPUT) ||
        !create(s.click, "stick_click", "Stick click", XR_ACTION_TYPE_BOOLEAN_INPUT) ||
        !create(s.button1, "button1", "A / X", XR_ACTION_TYPE_BOOLEAN_INPUT) ||
        !create(s.button2, "button2", "B / Y", XR_ACTION_TYPE_BOOLEAN_INPUT) ||
        !create(s.menu, "menu", "Menu", XR_ACTION_TYPE_BOOLEAN_INPUT) ||
        !create(s.thumbTouch, "thumb_touch", "Thumb touch", XR_ACTION_TYPE_BOOLEAN_INPUT) ||
        !create(s.indexTouch, "index_touch", "Index touch", XR_ACTION_TYPE_BOOLEAN_INPUT) ||
        !create(s.vibration, "haptic", "Haptic", XR_ACTION_TYPE_VIBRATION_OUTPUT) ||
        !suggestBindings(instance)) return fail();

    for (int h = 0; h < 2; ++h) {
        XrActionSpaceCreateInfo space{XR_TYPE_ACTION_SPACE_CREATE_INFO};
        space.subactionPath = s.hands[h];
        space.poseInActionSpace.orientation.w = 1.f;
        space.action = s.grip;
        if (!check(xrCreateActionSpace(session, &space, &s.gripSpace[h]), "grip space")) return fail();
        space.action = s.aim;
        if (!check(xrCreateActionSpace(session, &space, &s.aimSpace[h]), "aim space")) return fail();
    }
    XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    attach.countActionSets = 1;
    attach.actionSets = &s.set;
    if (!check(xrAttachSessionActionSets(session, &attach), "xrAttachSessionActionSets")) return fail();
    s.session = session;
    return true;
}

void Actions::poll(XrSpace base, XrTime displayTime, VrFrame& frame) {
    for (auto& hand : frame.hand) hand = VrHand{};
    const auto& s = state_;
    if (!s.session || !base) return;
    const XrActiveActionSet active{s.set, XR_NULL_PATH};
    XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};
    sync.countActiveActionSets = 1;
    sync.activeActionSets = &active;
    // XR_SESSION_NOT_FOCUSED is a positive result, but inputs must stay neutral.
    if (xrSyncActions(s.session, &sync) != XR_SUCCESS) return;
    for (int h = 0; h < 2; ++h) {
        VrHand& hand = frame.hand[h];
        XrActionStateGetInfo info{XR_TYPE_ACTION_STATE_GET_INFO};
        info.subactionPath = s.hands[h];
        readPose(s.session, info, s.grip, s.gripSpace[h], base, displayTime, hand.grip, hand.vel);
        readPose(s.session, info, s.aim, s.aimSpace[h], base, displayTime, hand.aim, nullptr);
        auto analog = [&](XrAction action) {
            info.action = action;
            XrActionStateFloat value{XR_TYPE_ACTION_STATE_FLOAT};
            return xrGetActionStateFloat(s.session, &info, &value) == XR_SUCCESS && value.isActive
                   ? value.currentState : 0.f;
        };
        auto pressed = [&](XrAction action) {
            info.action = action;
            XrActionStateBoolean value{XR_TYPE_ACTION_STATE_BOOLEAN};
            return xrGetActionStateBoolean(s.session, &info, &value) == XR_SUCCESS &&
                   value.isActive && value.currentState;
        };
        info.action = s.stick;
        XrActionStateVector2f stick{XR_TYPE_ACTION_STATE_VECTOR2F};
        if (xrGetActionStateVector2f(s.session, &info, &stick) == XR_SUCCESS && stick.isActive) {
            hand.sx = stick.currentState.x;
            hand.sy = stick.currentState.y;
        }
        hand.trigger = analog(s.trigger);
        hand.squeeze = analog(s.squeeze);
        hand.click = pressed(s.click);
        hand.b1 = pressed(s.button1);
        hand.b2 = pressed(s.button2);
        hand.menu = pressed(s.menu);
        hand.thumbTouch = pressed(s.thumbTouch);
        hand.idxTouch = pressed(s.indexTouch);
    }
}

void Actions::haptic(int hand, float amp, float seconds) {
    const auto& s = state_;
    if (!s.session || hand < 0 || hand > 1 || !std::isfinite(amp) || !std::isfinite(seconds)) return;
    XrHapticActionInfo info{XR_TYPE_HAPTIC_ACTION_INFO};
    info.action = s.vibration;
    info.subactionPath = s.hands[hand];
    if (amp <= 0 || seconds <= 0) {
        xrStopHapticFeedback(s.session, &info);
        return;
    }
    XrHapticVibration pulse{XR_TYPE_HAPTIC_VIBRATION};
    pulse.amplitude = std::min(amp, 1.f);
    pulse.duration = XrDuration(std::clamp(double(seconds)*1e9, 1.0, 9.0e18));
    pulse.frequency = XR_FREQUENCY_UNSPECIFIED;
    xrApplyHapticFeedback(s.session, &info, reinterpret_cast<const XrHapticBaseHeader*>(&pulse));
}

void Actions::shutdown() {
    auto& s = state_;
    for (int h = 0; h < 2; ++h) {
        if (s.aimSpace[h]) xrDestroySpace(s.aimSpace[h]);
        if (s.gripSpace[h]) xrDestroySpace(s.gripSpace[h]);
    }
    if (s.set) xrDestroyActionSet(s.set); // Also destroys the set's actions.
    s = {};
}
