#pragma once
#include "headset.hpp"
#include "tracking.hpp"
#include "stereo.hpp"
#include "motion.hpp"
#include "mod_menu.hpp"
#include "mod_config.hpp"
#include "mod_audio.hpp"

struct Settings {
    float vfov=95, scale=1, separation=1, snap=30, mouse=10;
    float hipDrop=.69f,lean=.28f;
    bool smooth=false, point=true, controllerMove=true, markers=true, gloves=true, english=false;
    void load();
};
class Controls {
    tracking::Turn turning;
    mods::Audio audio;
    bool ownedWheel=false,previousCustom[WeaponCatalog::limit]{},keyLatch=false;
    int customKeys[WeaponCatalog::limit]{};
    WeaponCatalog catalog;
    ULONGLONG lastCatalog=0;
    ULONGLONG retry=0,lastPublish=0;
    void restartScript(bool focused,ULONGLONG now);
    bool keys[256]{}, shortcuts[4]{};
    bool first=true, active=false, enabled=false, script=false, playing=false;
    bool rightTrigger=false,leftTrigger=false, stickWasDown=false;
    unsigned seq=0, ack=0;
    motion::Feedback feedback{};
    bool hasFeedback=false;
    unsigned trackingMask=4;
    bool support=false;
    ULONGLONG lastTime=0, lastRead=0, lastAck=0;
    float lastPitch=0, remainderX=0,remainderY=0;
    void setKey(unsigned code,bool on);
    void sampleAck(ULONGLONG now,Actions& actions);
    void publish(bool enable,float pitch,bool aiming,tracking::Vec ray);
    void release();
public:
    tracking::MenuPlane mainScreen;
    ModMenu menu;
    ModOptions options;
    bool modsEnabled=false,flat=false;
    bool mainMenu() const { return script && hasFeedback && feedback.mainMenu; }
    void startMods(ID3D11Device* device,bool isFlat,bool hasModels);
    void stepFlat(bool focused,Actions& actions,reshade::api::effect_runtime* rt);
    void drawMods(reshade::api::effect_runtime* rt,ID3D11Texture2D* color,HWND hwnd);
    motion::Motion motion;
    Settings settings;
    // Auto, forced gameplay (mouse fallback), forced screen.
    int mode=0;
    void step(HWND hwnd,const VrFrame& f,Actions& actions,float aspect, EyeView& out);
    void suspend();
};
