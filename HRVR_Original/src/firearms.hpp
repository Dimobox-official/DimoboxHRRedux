#pragma once
#include "gloves.hpp"

// Called inside the same eye pass as the hands. The outer renderer owns
// the eye camera (VS b0), depth attachment, target and viewport.
class Firearms {
public:
    Firearms();
    ~Firearms();
    Firearms(const Firearms&) = delete;
    Firearms& operator=(const Firearms&) = delete;
    bool init(ID3D11Device*,const char* dir);
    void draw(ID3D11DeviceContext*,const VrFrame&,const GloveInfo&,bool srgb);
private:
    struct State;
    std::unique_ptr<State> state_;
};
