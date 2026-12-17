#pragma once
#include "gloves.hpp"

// Called after the hands with the camera still bound to VS b0.
class WristHud {
public:
    WristHud();
    ~WristHud();
    bool init(ID3D11Device*,const char* dir);
    void draw(ID3D11DeviceContext*,const VrFrame&,int eye,const GloveInfo&,bool srgb=true);
private:
    struct State;
    std::unique_ptr<State> state_;
};
