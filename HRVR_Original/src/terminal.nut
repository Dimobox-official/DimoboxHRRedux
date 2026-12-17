// The native 3D Animatix surface does its own cursor projection and hit tests.
// Pass only distinct presses to the hovered widget. Never send a weapon click
// or modify points, upgrades, achievements or the confirmation dialog here.
xr.terminalWarned <- false;
xr.terminalState <- 0; // 1 screen, 2 confirmation, 3 cursor outside panel
xr.panelId <- -1;
xr.panelScan <- -1.0;
xr.panelArmed <- false;
xr.resetTerminal <- function()
{
    terminalState = 0;
    panelId = -1;
    panelScan = -1.0;
    panelArmed = false;
};

xr.validPanel <- function(a)
{
    return a && ("qm_AnimatixId" in a) && a.qm_Activated &&
        a.GetTemplateName() == "animatix_upgrade3d_main" &&
        a.GetPrivateVal("inside") && a.GetPrivateVal("state") == "activated";
};

xr.terminalPanel <- function(world,now)
{
    if (panelId != -1) {
        local a = world.GetById(panelId);
        if (validPanel(a)) return a;
        panelId = -1;
        panelArmed = false;
    }
    if (now >= panelScan && now - panelScan < 0.25) return null;
    panelScan = now;
    foreach (a in world.qm_Objects)
        if (validPanel(a)) {
            panelId = a.GetId();
            return a;
        }
    return null;
};

xr.terminalClick <- function(a,button)
{
    if (!a || !button || a.GetCursorPosition().Z == 0.0) return false;
    local choice = a.GetPrivateVal("choice");
    local root = a;
    local ids = [];
    if (choice != null) {
        if (button == 2 || button == 3) {
            // The native handler maps 182/183 to confirm/cancel on this prompt.
            a.FireEvent("OnAnimatixEvent",{Type="key_down",Param=button==2?182:183,
                Sender=choice.Data.Sender, SenderObject=choice.Data.SenderObject});
            return true;
        }
        ids = ["choice_no","choice_yes"];
    } else {
        if (button == 3) return false;
        local current = a.GetPrivateVal("current");
        if (current != null && a.GetPrivateVal("playing")==null) {
            local item = a.FindItemVisible(current);
            if (item && !::CAnimatixObject.IsNull(item)) {
                root = item;
                ids = ["hover_0","hover_1","hover_2"];
            }
        }
    }
    for (local pass=0; pass<2; ++pass) {
        foreach (name in ids) {
            local target = root.FindItemVisible(name);
            if (!target || ::CAnimatixObject.IsNull(target) || !target.IsHovered()) continue;
            if (pass==0 && choice==null && target.GetParentName(2)!=a.GetPrivateVal("current")) continue;
            local event = {Type="mouse_down",Sender=name,SenderObject=target,Param=0};
            a.FireEvent("OnAnimatixEvent",event);
            return true;
        }
        if (choice != null) break;
        root = a;
        ids = a.GetPrivateVal("menu_items");
    }
    return false;
};

xr.updateTerminal <- function(world,active,data,now)
{
    if (!active) {
        if (terminalState) resetTerminal();
        return;
    }
    terminalState = 3;
    local a = terminalPanel(world,now);
    if (!a || a.GetCursorPosition().Z == 0.0) { panelArmed = false; return; }
    terminalState = a.GetPrivateVal("choice") != null ? 2 : 1;
    if (!data || !("terminalButton" in data) || !data.hands[1].valid) {
        panelArmed = false;
        return;
    }
    if (!data.terminalButton) { panelArmed = true; return; }
    if (!panelArmed) return;
    panelArmed = false;
    if (terminalClick(a,data.terminalButton)) contactR++;
};
