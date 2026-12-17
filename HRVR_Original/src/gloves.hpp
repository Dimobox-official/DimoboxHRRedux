#pragma once
#include <d3d11.h>
#include <memory>
#include <cstdint>
#include "vr.h"
#include "weapon_catalog.hpp"

struct GloveInfo {
    int health = -1, armor = -1, ammo = -1, slot = 0, mainHand = 1;
    bool twoHand = false;
    int heldMask = 0;
    int nearSlot[2]{};
    float hipDrop = .69f;
    float bladeFraction = 1.f;
    bool drawBlade = false;
    float shotAge = 10.f;
    bool drawGun = false;
    bool wheel = false, english = false;
    int modeMask = 0, modeCurrent = 0, modeSelected = 0;
    float ammoFraction = 0.f, xpFraction = 0.f, staminaFraction = 1.f;
    int skillPoints = 0;
    uint64_t hudTimeMs = 0;
    int achievementIndex = 0, achievementStars = 0;
    float achievementAge = 0.f;
    int terminal = 0;
    int hl2Weapon = 0, selectedId = 0;
    const WeaponCatalog* catalog = nullptr;
    bool flat = false, arsenal = false;
    int highlighted = 0, reserve = 0;
    float reloadProgress = -1.f, hl2Speed = 0.f, hl2Yaw = 0.f, hl2Pitch = 0.f;
};

// Render after the scene has been projected into an XR eye. No compositor
// resource is retained after this call and no color is cleared.
class Gloves {
public:
    Gloves();
    ~Gloves();
    Gloves(const Gloves&) = delete;
    Gloves& operator=(const Gloves&) = delete;
    bool init(ID3D11Device* device,const char* archives=".",bool flatOnly=false);
    bool hasHero() const;
    bool hasKatana() const;
    bool hasFirearms() const;
    bool hasHl2() const;
    bool draw(ID3D11Texture2D* dest, DXGI_FORMAT fmt, const VrFrame& f, int eye, const GloveInfo& info);
    void shutdown();
private:
    struct State;
    std::unique_ptr<State> state_;
};
