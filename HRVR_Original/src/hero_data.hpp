#pragma once
#include "anim.h"
#include <cstdint>
#include <string>
#include <vector>

// CPU data only. Coordinates, UVs and joint indices match the port's SkinnedModel.
struct HeroData {
    struct Vertex {
        float p[3]{}, n[3]{}, uv[2]{}, w[4]{};
        uint8_t j[4]{};
    };
    struct Group {
        uint32_t first, count, texture;  // index range and diffuse DDS index
        int side;                       // 0 left, 1 right, -1 rigid
        enum Surface { Solid, Core, Edge, Gradient } surface = Solid;
    };
    Skeleton sk;
    std::vector<Vertex> vertices;
    std::vector<uint16_t> indices;
    std::vector<Group> groups;
    // All four arrays use Group::texture. Missing optional maps are empty.
    std::vector<std::vector<uint8_t>> dds, normals, emission, specular;
    std::string error;
    bool load(const std::string& dir);
    bool loadKatana(const std::string& dir);
    int bone(const std::string& name) const;
};

struct FirearmData : HeroData {
    struct Mode {
        Clip idle, fire, recovery;
        uint32_t first=0, count=0, effectFirst=0, effectCount=0;
    } mode[5];
    uint32_t glassFirst=0, glassCount=0;
    bool loadFirearm(const std::string& dir,int slot);
};

struct HudData : HeroData {
    Clip idle;
    std::vector<uint8_t> atlas;
    std::string sprites;
    bool loadHud(const std::string& dir);
};
