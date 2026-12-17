// Real protocol and event selectors, test-only inventory.
local bridge=::dimoboxXR;
::CAnimatixObject <- { IsNull=function(i){return i==null;} };
local a={
    qm_Activated=true, qm_AnimatixId=11, over="menu_hover_1", hits=0, inside=true, z=1.0,
    choice=null, current=null, menu_items=["menu_hover_0","menu_hover_1","menu_hover_2"],
    state="activated", points=2, unlocked=false, last=null, playing=null, ownerName="upgrade_1",
    GetId=function(){return 111;},
    GetTemplateName=function(){return "animatix_upgrade3d_main";},
    GetPrivateVal=function(name){return this[name];},
    GetCursorPosition=function(){return ::Vector(0,0,z);},
    FindItemVisible=function(name){
        if(name==current) return this;
        return { hit=name==over, owner=ownerName, IsHovered=function(){return hit;},
            GetParentName=function(i){assert(i==2);return owner;} };
    },
    FireEvent=function(name,d){
        assert(name=="OnAnimatixEvent");
        hits++;
        last=d.Sender;
        if(choice!=null) {
            if(d.Param==182 || d.Sender=="choice_yes") {
                assert(points>0);
                points--;
                unlocked=true;
            }
            choice=null;
        } else if(d.Sender=="menu_hover_1") current="upgrade_1";
        else if(d.Sender=="hover_0" && points && !unlocked) choice={Data=d};
    }
};
local w={qm_Objects={[111]=a},GetById=function(id){return qm_Objects[id];}};
local data={hands=[{valid=true},{valid=true}],terminalButton=0};
local click=function(b) : (bridge,w,data){
    data.terminalButton=b;
    bridge.updateTerminal(w,true,data,37.0);
    assert(bridge.terminalState!=0);
};
bridge.resetTerminal();
click(1); assert(!a.hits);
click(0);click(1);click(1);assert(a.hits==1 && a.current=="upgrade_1");
a.over="hover_0";a.playing="upgrade_1";click(0);click(1);assert(a.hits==1);
a.playing=null;a.ownerName="upgrade_2";click(0);click(1);assert(a.hits==1);
a.ownerName="upgrade_1";click(0);click(1);click(1);
assert(a.hits==2 && a.choice && a.points==2 && bridge.terminalState==2);
click(0);click(3);assert(a.hits==3 && !a.choice && a.points==2);
click(0);click(1);click(0);
data.hands[1].valid=false;
click(2);data.hands[1].valid=true;click(2);
assert(a.points==2 && a.choice);
a.z=0;click(0);click(2);assert(bridge.terminalState==3 && a.points==2);
a.z=1.0;click(2);assert(a.points==2);
click(0);click(2);click(2);assert(a.hits==5 && !a.choice && a.points==1 && a.unlocked);
a.over="";click(0);click(1);assert(a.hits==5);
bridge.updateTerminal(w,false,null,38.0);
assert(!bridge.terminalState && !bridge.panelArmed);
::print("XR terminal: native group, prompt, cancel, confirm, off-screen, tracking loss and exit passed\n");
