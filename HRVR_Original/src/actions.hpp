#pragma once

#include <openxr/openxr.h>
#include "vr.h"

// One action set per session. The caller owns the session and calls
// shutdown() before destroying it. poll() only updates VrFrame::hand.
class Actions {
public:
    Actions() = default;
    Actions(const Actions&) = delete;
    Actions& operator=(const Actions&) = delete;

    bool init(XrInstance instance, XrSession session);
    void poll(XrSpace base, XrTime displayTime, VrFrame& frame);
    void haptic(int hand, float amp, float seconds);
    void shutdown();

private:
    struct State {
        XrSession session;
        XrActionSet set;
        XrPath hands[2];
        XrSpace gripSpace[2], aimSpace[2];
        XrAction grip, aim, trigger, squeeze, stick, click;
        XrAction button1, button2, menu, thumbTouch, indexTouch, vibration;
    } state_{};

    bool suggestBindings(XrInstance instance);
};
