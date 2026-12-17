#include "controls.hpp"
#include <reshade.hpp>
#include <cstdio>
#include <cstdlib>

namespace {
constexpr wchar_t posePath[]=L"data\\scriptsbin64\\gameplay\\debug\\dimobox_xr_pose.txt";
float setting(const wchar_t* name,float fallback,float lo,float hi) {
    wchar_t text[64]{};
    GetPrivateProfileStringW(L"VR",name,L"",text,64,L".\\DimoboxVR.ini");
    wchar_t *end=nullptr;
    float number=wcstof(text,&end);
    return end!=text && !*end && std::isfinite(number)?std::clamp(number,lo,hi):fallback;
}
void moveMouse(int dx,int dy) {
    INPUT event{};
    event.type=INPUT_MOUSE;
    event.mi.dx=dx; event.mi.dy=dy; event.mi.dwFlags=MOUSEEVENTF_MOVE;
    SendInput(1,&event,sizeof event);
}
void pointAt(HWND hwnd,float u,float v) {
    RECT rc{};
    if(!GetClientRect(hwnd,&rc) || rc.right<=0 || rc.bottom<=0) return;
    POINT dest{LONG(u*(rc.right-1)),LONG(v*(rc.bottom-1))};
    if(ClientToScreen(hwnd,&dest) && GetForegroundWindow()==hwnd && WindowFromPoint(dest)==hwnd)
        SetCursorPos(dest.x,dest.y);
}
}
void Settings::load() {
    vfov=setting(L"VerticalFov",95,55,120);
    scale=setting(L"EyeScale",1,.5f,1.3f);
    separation=setting(L"StereoStrength",1,0,1.7f);
    snap=setting(L"SnapDegrees",30,10,90);
    mouse=setting(L"FallbackMouseCountsPerDegree",10,1,150);
    smooth=setting(L"SmoothTurn",0,0,1)!=0;
    point=setting(L"IndependentAim",1,0,1)!=0;
    controllerMove=setting(L"ControllerRelativeMove",1,0,1)!=0;
    markers=setting(L"HandMarkers",0,0,1)!=0;
    gloves=setting(L"Gloves",1,0,1)!=0;
    english=setting(L"EnglishWheel",0,0,1)!=0;
    hipDrop=setting(L"HipDropMeters",.69f,.38f,.9f);
    lean=setting(L"LeanMeters",.28f,0,.4f);
}
void Controls::startMods(ID3D11Device* device,bool isFlat,bool hasModels) {
    flat=motion.flat=motion.info.flat=isFlat;
    motion.info.catalog=&catalog;
    modsEnabled=menu.init(device);
    if(!modsEnabled) { vrLog("Mods UI failed");return; }
    options.assetsHL2=hasModels;
    options.assetsMaps=mods::maps();
    options.hl2=hasModels && mods::option(flat,L"HL2");
    options.sandbox=options.assetsMaps && mods::option(flat,L"Sandbox");
    options.scripts=mods::scripts(flat);
    options.english=settings.english;
    const int defaults[]={0,'3','4','5','6','7','8','9','0',VK_OEM_MINUS,VK_OEM_PLUS,VK_OEM_4,VK_OEM_6,VK_OEM_5};
    for(int id=1;id<=13;id++) {
        const std::string name=mods::names[id];
        int key=GetPrivateProfileIntW(L"Keys",std::wstring(name.begin(),name.end()).c_str(),defaults[id],mods::ini);
        customKeys[id]=(key>=8&&key<255)?key:defaults[id];
    }
    vrLog("Mods PC=%d HL2=%d audio=%d maps=%d scripts=%d",flat,options.assetsHL2,
          hasModels?audio.load():0,options.assetsMaps,int(options.scripts.size()));
}
void Controls::drawMods(reshade::api::effect_runtime* rt,ID3D11Texture2D* color,HWND hwnd){
    if(!modsEnabled)return;
    if(!mainMenu()){
        menu.draw(rt,color,false,!flat,options);
        return;
    }
    auto old=options;
    menu.draw(rt,color,mainMenu(),!flat,options);
    auto save=[&](const std::wstring& key,bool value){
        if(!mods::save(flat,key,value))vrLog("Cannot save mod option, error %lu",GetLastError());
    };
    if(old.hl2!=options.hl2)save(L"HL2",options.hl2);
    if(old.sandbox!=options.sandbox)save(L"Sandbox",options.sandbox);
    for(size_t i=0;i<options.scripts.size();i++)
        if(options.scripts[i].second!=old.scripts[i].second)
            save(L"Script_"+options.scripts[i].first,options.scripts[i].second);
    if(options.map){
        const int map=options.map; options.map=0;
        bool sent=mainMenu() && options.sandbox && mods::requestMap(hwnd,map);
        vrLog("Map request %d sent=%d",map,sent);
    }
}
void Controls::restartScript(bool focused,ULONGLONG now){
    if(!retry || script)retry=now+4000;
    bool send=modsEnabled && focused && !script && now>=retry && !(GetAsyncKeyState(VK_F8)&0x8000);
    if(send){retry=now+5000;vrLog("Reattach game script");}
    setKey(VK_F8,send);
}
void Controls::stepFlat(bool focused,Actions& actions,reshade::api::effect_runtime* rt){
    const auto now=GetTickCount64();
    const float dt=lastTime?std::min(.12f,float(now-lastTime)*.001f):0.f;lastTime=now;
    sampleAck(now,actions);
    restartScript(focused,now);
    bool live=focused && script && playing && options.hl2 && !menu.open();
    active=live;
    auto key=[&](int k){
        if(!focused)return false;
        if(GetAsyncKeyState(k)&0x8000)return true;
        if(!rt)return false;
        if(k==VK_LBUTTON || k==VK_RBUTTON)
            return rt->is_mouse_button_down(k-1) || rt->is_mouse_button_pressed(k-1);
        return rt->is_key_down(k) || rt->is_key_pressed(k);
    };
    if(!live)motion.hl2=0;
    for(int id=1;id<catalog.count();id++){
        bool down=key(customKeys[id]);
        if(live && down && !previousCustom[id]) motion.hl2=id;
        previousCustom[id]=down;
    }
    if(key('1')||key('2'))motion.hl2=0;
    motion.hl2Buttons=live && motion.hl2?int(key(VK_LBUTTON))+2*key(VK_RBUTTON)+4*key('R'):0;
    auto& i=motion.info;
    if(!live)i.hl2Weapon=0;
    i.shotAge=std::min(10.f,i.shotAge+dt);
    const float moving=(key('W')||key('A')||key('S')||key('D'))?(key(VK_SHIFT)?1.f:.65f):0.f;
    i.hl2Speed+=(moving-i.hl2Speed)*std::min(1.f,9.f*dt);
    i.hudTimeMs=now;i.english=settings.english;
    // Keep the handshake alive in menus, but let Redux own all native input.
    if(motion.hl2 || enabled || now-lastPublish>=40){
        publish(live && motion.hl2,0,false,{0,0,-1});
        lastPublish=now;
    }
}
void Controls::setKey(unsigned code,bool on) {
    if(keys[code]==on) return;
    INPUT e{};
    if(code==VK_LBUTTON || code==VK_RBUTTON) {
        e.type=INPUT_MOUSE;
        e.mi.dwFlags=code==VK_LBUTTON?(on?MOUSEEVENTF_LEFTDOWN:MOUSEEVENTF_LEFTUP):
                                      (on?MOUSEEVENTF_RIGHTDOWN:MOUSEEVENTF_RIGHTUP);
    } else {
        e.type=INPUT_KEYBOARD;
        e.ki.wScan=WORD(MapVirtualKeyW(code,MAPVK_VK_TO_VSC));
        e.ki.dwFlags=KEYEVENTF_SCANCODE|(on?0:KEYEVENTF_KEYUP);
        if(code>=VK_LEFT&&code<=VK_DOWN) e.ki.dwFlags|=KEYEVENTF_EXTENDEDKEY;
    }
    if(SendInput(1,&e,sizeof e)==1) keys[code]=on;
}
void Controls::release() {
    for(unsigned i=0;i<256;++i) if(keys[i]) setKey(i,false);
    rightTrigger=leftTrigger=false;
}
void Controls::publish(bool enable,float pitch,bool aiming,tracking::Vec ray) {
    if(!seq) seq=unsigned(GetTickCount64()%10000000)+1;
    // An exclusive write keeps the reader from consuming a partial pose. No executable text.
    HANDLE file=CreateFileW(posePath,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE) return;
    char data[640];
    int length=motion.encode(data,sizeof data,++seq,enable,turning.yaw,pitch,aiming,ray);
    DWORD written=0;
    if(length>0 && length<int(sizeof data) && WriteFile(file,data,DWORD(length),&written,nullptr)
       && written==DWORD(length)) enabled=enable;
    CloseHandle(file);
}
void Controls::sampleAck(ULONGLONG now,Actions& actions) {
    if(now-lastRead<(active?7:35)) return;
    lastRead=now;
    if(options.hl2 && !options.scripts.empty() && (!active || !lastCatalog || now-lastCatalog>=6000) && now-lastCatalog>=600) {
        lastCatalog=now;
        std::ifstream weapons("dimobox_weapons.txt",std::ios::binary|std::ios::ate);
        if(weapons && weapons.tellg()>0 && weapons.tellg()<=1024) {
            weapons.seekg(0);
            if(catalog.extend(weapons)) {
                for(int id=WeaponCatalog::builtin;id<catalog.count();id++){
                    const auto* entry=catalog.get(id);
                    customKeys[id]=entry->key;
                    vrLog("Registered script weapon slot=%d model=%d VK=%d",id,entry->model,entry->key);
                }
            }
        }
    }
    HANDLE file=CreateFileW(L"dimobox_xr_ack.txt",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,
                            nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file!=INVALID_HANDLE_VALUE) {
        char data[256]{}; DWORD got=0;
        if(ReadFile(file,data,sizeof data-1,&got,nullptr)) {
            motion::Feedback next;
            if(next.read(data) && next.seq>ack && next.seq<=seq && seq-next.seq<180) {
                if(hasFeedback && playing && next.game && active && now-lastAck<400){
                    if(next.shots>feedback.shots) {
                        motion.info.shotAge=0;
                        audio.play(catalog.model(next.hl2),false);
                        actions.haptic(motion.info.mainHand,.58f,.040f);
                        if(motion.info.twoHand) actions.haptic(1-motion.info.mainHand,.19f,.025f);
                    }
                    if(next.reloadCount>feedback.reloadCount) audio.play(catalog.model(next.hl2),true);
                    if(next.emptyCount>feedback.emptyCount) actions.haptic(motion.info.mainHand,.15f,.015f);
                    for(int i=0;i<2;++i)
                        if(next.contact[i]>feedback.contact[i]) actions.haptic(i,.48f,.052f);
                }
                if(next.errors!=feedback.errors) vrLog("Script diagnostics %u",next.errors);
                if(next.terminal!=feedback.terminal) vrLog("Upgrade terminal state=%d points=%d",next.terminal,next.skillPoints);
                if(next.achievementIndex && next.achievementSerial!=feedback.achievementSerial)
                    vrLog("Achievement display key=%d tier=%d",next.achievementIndex,next.achievementStars);
                if(!hasFeedback || next.equipped!=feedback.equipped || next.modeCurrent!=feedback.modeCurrent ||
                   next.bladeHidden!=feedback.bladeHidden || next.gunHidden!=feedback.gunHidden)
                    vrLog("Inventory slot=%d mode=%d available=%d VR gun=%d sword=%d",next.equipped,
                          next.modeCurrent,next.modeMask,next.gunHidden,next.bladeHidden);
                if(next.hl2!=feedback.hl2 || next.warned!=feedback.warned)
                    vrLog("Arsenal id=%d clip=%d reserve=%d warning=%d",next.hl2,next.ammo,next.reserve,next.warned);
                feedback=next;
                hasFeedback=true;
                lastAck=now; ack=next.seq; playing=next.game!=0;
                if(playing) motion.accept(next);
            }
        }
        CloseHandle(file);
    }
    bool alive=lastAck && now-lastAck<850;
    if(script!=alive) vrLog("Squirrel heartbeat: %s",alive?"present":"expired");
    script=alive;
}
void Controls::suspend() {
    release();
    mainScreen={};
    if(enabled) publish(false,0,false,{0,0,-1});
    first=true; active=false; lastTime=lastAck=0; script=playing=false;
    motion.suspend(); hasFeedback=ownedWheel=false;
    remainderX=remainderY=0;
}
void Controls::step(HWND hwnd,const VrFrame& f,Actions& actions,float aspect,EyeView& out) {
    using namespace tracking;
    auto now=GetTickCount64();
    float dt=lastTime?float(now-lastTime)*.001f:0;
    lastTime=now;
    sampleAck(now,actions);
    const auto& left=f.hand[0]; const auto& right=f.hand[1];
    const unsigned tracking=(left.grip.ok?1:0)|(right.grip.ok?2:0);
    if(tracking!=trackingMask){
        vrLog("Tracked Touch grips: left=%d right=%d",int(left.grip.ok),int(right.grip.ok));
        trackingMask=tracking;
    }
    auto edge=[&](int i,bool state) {
        bool hit=state && !shortcuts[i]; shortcuts[i]=state;return hit;
    };
    auto down=[](int vk){return (GetAsyncKeyState(vk)&0x8000)!=0;};
    if(edge(0,down(VK_F9)||left.click)) {
        mode=(mode+1)%3;
        vrLog("View mode: %s",mode==0?"auto":mode==1?"game":"screen");
        actions.haptic(0,.35f,.04f);
    }
    if(edge(1,down(VK_F11))) settings.smooth=!settings.smooth;
    bool game=(mode==1 && !script) || (mode!=2 && script && playing);
    if(active!=game) {
        active=game;
        motion.suspend();
        release();
        first=true;
        vrLog("View: %s",active?"game":"menu");
    }
    out.menu=!game;
    auto head=angles(f.head);
    const int terminal=game && script && playing ? feedback.terminal : 0;
    bool arsenalAvailable=options.hl2 && game && script && playing && !terminal;
    bool customPage=arsenalAvailable && right.grip.ok && left.grip.ok && (left.b2 || (motion.hl2 && right.click));
    auto& panel=motion.info;
    if(terminal || motion.terminal.state || customPage) motion.wheel.reset(panel);
    if(customPage){
        if(!ownedWheel)panel.highlighted=motion.hl2;
        panel.arsenal=panel.wheel=true;
        const int next=motion::arsenalSector(right.sx,right.sy,panel.highlighted,catalog.count());
        if(next!=panel.highlighted)actions.haptic(1,.15f,.020f);
        panel.highlighted=next;
    } else if(ownedWheel){
        if(arsenalAvailable && left.grip.ok && right.grip.ok) {
            motion.hl2=panel.highlighted; actions.haptic(1,.32f,.048f);
        }
        panel.arsenal=panel.wheel=false;
        motion.wheel.waitCenter=true;motion.triggerBlock=true;
    }
    ownedWheel=customPage;
    bool clickReleased=!terminal && !customPage && motion.wheel.step(motion.info,f,game && script && playing,dt);
    if(motion.wheel.moved) actions.haptic(motion.info.mainHand,.15f,.02f);
    if(motion.wheel.confirmed) actions.haptic(motion.info.mainHand,.30f,.04f);
    bool recenter=edge(2,down(VK_F10))||clickReleased;
    mainScreen.update(!game && mainMenu(),first || recenter,f.head);
    if(first || recenter) {
        motion.suspend();
        turning.reset(head.yaw);
        lastPitch=head.pitch;
        remainderX=remainderY=0;
        if(recenter) actions.haptic(1,.35f,.035f);
        first=false;
    }
    // Reattach the script only when the heartbeat is missing.
    if(modsEnabled)restartScript(true,now);
    else setKey(VK_F8,recenter && !script && !down(VK_F8));
    bool stickBusy=customPage || right.click || motion.wheel.waitCenter;
    float dx=turning.advance(head.yaw,game&&!stickBusy?right.sx:0,settings.smooth,dt,settings.snap);
    float dy=lastPitch-head.pitch;
    lastPitch=head.pitch;
    out.roll=game?head.roll:0;
    bool live=game && script && playing && !recenter;
    if(game) motion.update(f,dt,live && !terminal,settings.hipDrop,settings.lean);
    if(terminal) motion.triggerBlock=true;
    motion.terminal.update(live ? terminal : 0,right,button(right.trigger,rightTrigger));
    auto& state=motion.info;
    const int main=state.mainHand;
    if(live) {
        if(state.twoHand!=support){
            support=state.twoHand;
            vrLog("Support grip %s, slot=%d",support?"engaged":"released",state.slot);
        }
        for(int i=0;i<2;++i) if(motion.pulseMask&(1<<i)) actions.haptic(i,.28f,.038f);
    }
    Vec ray{0,0,-1};
    const auto& aim=right.aim;
    if(aim.ok) ray=pointerRay(mainScreen.anchor.ok?mainScreen.anchor:f.head,aim,!game,head.roll);
    bool independent=live && !terminal && settings.point && state.slot!=0 && motion.hands[main].valid;
    if(independent) ray=motion.hands[main].dir;
    bool pointer=!state.wheel && ((!game&&aim.ok)||(independent && state.slot!=3)) && project(ray,aspect,settings.vfov,!game,out.cursorX,out.cursorY);
    bool custom=motion.hl2 || state.hl2Weapon;
    motion.hl2Buttons=0;
    if(live && custom && !terminal && !stickBusy && !motion.triggerBlock && motion.hands[main].valid &&
        motion.hl2==state.selectedId)
        motion.hl2Buttons=int(motion.hands[main].trigger)+2*motion.hands[1-main].trigger+4*left.b1;
    publish(game && !recenter,head.pitch,independent,ray);
    if(game && !script && !recenter) {
        // Explicit forced mode only. No desktop mouse movement in auto on a missing heartbeat.
        remainderX+=dx*settings.mouse; remainderY+=dy*settings.mouse;
        int x=int(std::round(remainderX)), y=int(std::round(remainderY));
        if((x||y) && GetForegroundWindow()==hwnd) moveMouse(x,y);
        remainderX-=x;remainderY-=y;
    }
    if(GetForegroundWindow()!=hwnd) {suspend();return;}
    bool old=rightTrigger;
    rightTrigger=button(right.trigger,rightTrigger);
    leftTrigger=button(left.trigger,leftTrigger);
    if(!game && !old && rightTrigger) actions.haptic(1,.22f,.020f);
    if(!game && mainMenu() && modsEnabled){
        menu.navigate(left.sy>.6f,left.sy<-.6f,right.b1,right.b2||left.menu,left.b1);
        bool over=menu.point(pointer?out.cursorX:-1,pointer?out.cursorY:-1,pointer && rightTrigger);
        if(over || menu.open() || left.b1){
            if(rightTrigger)keyLatch=true;
            for(unsigned k=0;k<256;k++)if(keys[k] && k!=VK_F8)setKey(k,false);
            return;
        }
    }
    if(!rightTrigger)keyLatch=false;
    setKey(VK_ESCAPE,left.menu||right.menu||(!game && right.b2));
    if(!game) {
        if(pointer) pointAt(hwnd,out.cursorX,out.cursorY);
        setKey(VK_LBUTTON,pointer && rightTrigger && !keyLatch);
        // A trigger pointed past the world-space panel must not press Enter.
        setKey(VK_RETURN,right.b1||(!mainScreen.anchor.ok && !pointer && right.aim.ok && rightTrigger));
        setKey(VK_UP,left.sy>.6f);setKey(VK_DOWN,left.sy<-.6f);
        setKey(VK_RIGHT,left.sx>.6f);setKey(VK_LEFT,left.sx<-.6f);
        return;
    }
    float x=left.sx,y=left.sy;
    if(settings.controllerMove && left.aim.ok) {
        float a=(angles(left.aim).yaw-head.yaw)/deg;
        float c=std::cos(a), s=std::sin(a);
        x=left.sx*c+left.sy*s; y=left.sy*c-left.sx*s;
    }
    if(stickBusy && state.mainHand==0) x=y=0;
    setKey('W',y>.32f); setKey('S',y<-.32f);
    setKey('A',x<-.32f); setKey('D',x>.32f);
    setKey(VK_SHIFT,!terminal && (y>.9f || (!live && left.squeeze>.6f)));
    setKey(VK_SPACE,!terminal && !motion.terminal.blocked && right.b1);
    setKey(VK_CONTROL,!terminal && !motion.terminal.blocked && right.b2);
    setKey('E',!terminal && !custom && left.b1);setKey('Q',!terminal && !arsenalAvailable && left.b2);
    if(terminal || custom || customPage) {
        setKey(VK_LBUTTON,false);
        setKey(VK_RBUTTON,false);
        return;
    }
    if(live) {
        bool ready=state.slot>0 && state.slot<3 && !motion.triggerBlock && !stickBusy &&
            feedback.equipped==state.slot && feedback.lastSelection==motion.selectId &&
            !state.nearSlot[main] && motion.hands[main].valid;
        setKey(VK_LBUTTON,ready && motion.hands[main].trigger);
        setKey(VK_RBUTTON,ready && motion.hands[1-main].trigger &&
            !motion.hands[1-main].grab && !(state.heldMask&(1<<(1-main))));
        return;
    }
    // Forced view without an active game script retains the keyboard mappings.
    setKey(VK_LBUTTON,!recenter && right.grip.ok && rightTrigger);
    setKey(VK_RBUTTON,!recenter && left.grip.ok && leftTrigger);
    bool squeeze=button(right.squeeze,stickWasDown);
    if(squeeze && !stickWasDown) {
        INPUT e{};e.type=INPUT_MOUSE;e.mi.dwFlags=MOUSEEVENTF_WHEEL;e.mi.mouseData=WHEEL_DELTA;
        SendInput(1,&e,sizeof e);
    }
    stickWasDown=squeeze;
}
