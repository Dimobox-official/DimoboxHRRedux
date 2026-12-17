#pragma once
#include "gloves.hpp"

// Draw in the existing hand pass with its VS b0 camera and depth buffer.
// Flat mode draws the complete local viewmodel. XR keeps only the weapon.
class Hl2Models {
public:
    Hl2Models();
    ~Hl2Models();
    bool init(ID3D11Device*,const char* archives);
    bool has(int id) const;
    static float muzzle(int id);
    void draw(ID3D11DeviceContext*,const VrFrame&,const GloveInfo&,bool srgb);
private:
    struct State;
    std::unique_ptr<State> state_;
};
