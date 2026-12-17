#pragma once
#include "gloves.hpp"

// Reuses the port's player mesh, rest skeleton, finger rotations and wrist offsets.
// The scene and these two first-person meshes do not share a depth buffer.
class Hero {
public:
    Hero();
    ~Hero();
    bool init(ID3D11Device* device,const char* dir);
    void draw(ID3D11DeviceContext*,const VrFrame&,int side,const GloveInfo&,bool srgb);
private:
    struct State;
    std::unique_ptr<State> state_;
};
