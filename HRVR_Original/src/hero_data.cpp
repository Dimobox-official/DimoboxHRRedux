// CPU subset of the port's SkinnedModel::load and Game VR hand selection.
#include "hero_data.hpp"
#include "archive.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <utility>

// Only the file and inflate adapters from pc/platform_win.cpp are needed.
// Keep the port's application entry point, GL loader and audio out of the add-on.
#ifdef _WIN32
#include <windows.h>
#include <dirent.h>
#include <unistd.h>
#include <zlib.h>
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_ONLY_ZLIB
#define STBI_SUPPORT_ZLIB
#include <third_party/stb/stb_image.h>

extern "C" int __android_log_print(int, const char*, const char*, ...) { return 0; }

ssize_t pread64(int fd, void* data, size_t size, off64_t offset) {
    HANDLE file = reinterpret_cast<HANDLE>(_get_osfhandle(fd));
    if (file == INVALID_HANDLE_VALUE || offset < 0) return -1;
    OVERLAPPED at{};
    at.Offset = DWORD(offset);
    at.OffsetHigh = DWORD(offset >> 32);
    DWORD got = 0;
    if (!ReadFile(file, data, DWORD(std::min<size_t>(size, 1u << 30)), &got, &at))
        return GetLastError() == ERROR_HANDLE_EOF ? 0 : -1;
    return got;
}

struct DIR { HANDLE handle; WIN32_FIND_DATAA file; dirent entry; bool first = true; };
DIR* opendir(const char* path) {
    auto d = new DIR{};
    d->handle = FindFirstFileA((std::string(path) + "/pc_arch_*.bin").c_str(), &d->file);
    if (d->handle == INVALID_HANDLE_VALUE) { delete d; return nullptr; }
    return d;
}
dirent* readdir(DIR* d) {
    if (!d->first && !FindNextFileA(d->handle, &d->file)) return nullptr;
    d->first = false;
    std::memcpy(d->entry.d_name, d->file.cFileName, sizeof(d->entry.d_name));
    return &d->entry;
}
int closedir(DIR* d) {
    if (d) { FindClose(d->handle); delete d; }
    return 0;
}
int inflate(z_stream* z, int) {
    int n = stbi_zlib_decode_buffer(reinterpret_cast<char*>(z->next_out), int(z->avail_out),
                                   reinterpret_cast<const char*>(z->next_in), int(z->avail_in));
    if (n < 0) return Z_DATA_ERROR;
    z->next_out += n;
    z->avail_out -= n;
    z->total_out = n;
    return Z_STREAM_END;
}
#endif

int HeroData::bone(const std::string& name) const {
    auto it = std::find(sk.names.begin(), sk.names.end(), name);
    return it == sk.names.end() ? -1 : int(it - sk.names.begin());
}

namespace {
using Bytes = std::vector<uint8_t>;

struct Reader {
    const Bytes& data;
    size_t pos = 0;
    const uint8_t* take(size_t n) {
        if (n > data.size() - pos) throw std::runtime_error("Truncated RHSM");
        pos += n;
        return data.data() + pos - n;
    }
    uint32_t word() {
        uint32_t v;
        std::memcpy(&v, take(4), 4);
        return v;
    }
    std::string text() {
        auto n = word();
        if (n > 4096) throw std::runtime_error("Invalid RHSM name");
        return {reinterpret_cast<const char*>(take(n)), n};
    }
};

struct Part {
    std::string name, diffuse, normal, emission, specular;
    uint32_t first = 0, count = 0;
};

std::vector<Part> readParts(const Bytes& data, uint32_t& indexCount) {
    Reader r{data};
    if (std::memcmp(r.take(24), "RHSM", 4)) throw std::runtime_error("Invalid RHSM");
    const auto variants = r.word();
    for (auto i = variants; i; --i) r.text();
    if (r.word() != 64) throw std::runtime_error("Invalid RHSM matrix stride");
    r.take(64ull * r.word() + 4);
    const auto count = r.word();
    if (!count || count > 1024) throw std::runtime_error("Invalid RHSM group count");
    std::vector<Part> parts(count);
    for (auto& p : parts) {
        p.name = lower(r.text());
        r.take(28);
        p.first = r.word();
        auto triangles = r.word();
        if (p.first % 3 || p.first + 3ull * triangles > (1u << 24))
            throw std::runtime_error("Invalid RHSM group range");
        p.count = triangles * 3;
        indexCount = std::max(indexCount, p.first + p.count);
        r.take(8);
    }
    // RHSM stores a table per appearance. The sword's "ingame" table is
    // empty, inheriting all maps from "default", the first table.
    const auto materials = r.word();
    if (materials != count && materials != uint64_t(count) * variants)
        throw std::runtime_error("Invalid RHSM materials");
    for (auto& p : parts) {
        for (auto n = r.word(); n; --n) {
            auto k = r.text(), v = r.text();
            if (k == "Diffuse") p.diffuse = v;
            if (k == "Normal") p.normal = v;
            if (k == "Emissive") p.emission = v;
            if (k == "Specular") p.specular = v;
        }
    }
    return parts;
}

float halfFloat(const uint8_t* src) {
    const int bits = src[0] | (src[1] << 8), exp = (bits >> 10) & 31;
    if (exp == 31) throw std::runtime_error("Non-finite RHS vertex");
    const int mantissa = (bits & 1023) + (exp ? 1024 : 0);
    return std::ldexp(float((bits & 32768) ? -mantissa : mantissa), std::max(1, exp) - 25);
}

Bytes texture(const Archives& archives, const std::string& name) {
    Bytes d;
    if (name.empty() || !archives.read(archives.findTexture(name), d) ||
        d.size() < 128 || std::memcmp(d.data(), "DDS ", 4)) return {};
    return d;
}

std::vector<Part> readMesh(const HeroData& out, const Bytes& mesh, const Bytes& meta,
                           std::vector<uint16_t>& idx, std::vector<HeroData::Vertex>& v) {
    uint32_t count = 0;
    const auto parts = readParts(meta, count);
    if (!count || mesh.size() < count * 2ull || (mesh.size() - count * 2ull) % 32)
        throw std::runtime_error("Invalid RHS size");
    size_t n = (mesh.size() - count * 2ull) / 32;
    if (!n || n > 65536) throw std::runtime_error("Invalid RHS vertex count");
    idx.resize(count);
    std::memcpy(idx.data(), mesh.data() + 32 * n, 2ull * count);
    v.resize(n);
    for (size_t i = 0; i < n; ++i) {
        const auto* src = mesh.data() + 32 * i;
        for (int k = 0; k < 3; ++k) v[i].p[k] = halfFloat(src + k * 2);
        for (int k = 0; k < 2; ++k) v[i].uv[k] = halfFloat(src + 20 + k * 2);
        float total = 0;
        for (int k = 0; k < 4; ++k) {
            if (src[28 + k] >= out.sk.names.size()) continue;
            v[i].j[k] = src[28 + k];
            v[i].w[k] = src[24 + k];
            total += v[i].w[k];
        }
        if (total > 0) for (float& w : v[i].w) w /= total;
        else v[i].w[0] = 1.f;
    }
    // Accumulate face normals before filtering to retain the original shading at the cuff.
    for (size_t i = 0; i + 2 < count; i += 3) {
        const auto a = idx[i], b = idx[i+1], c = idx[i+2];
        if (a >= n || b >= n || c >= n) throw std::runtime_error("Invalid RHS index");
        for (int k = 0; k < 3; ++k) {
            const int x = (k + 1) % 3, y = (k + 2) % 3;
            const float normal = (v[b].p[x] - v[a].p[x]) * (v[c].p[y] - v[a].p[y])
                               - (v[b].p[y] - v[a].p[y]) * (v[c].p[x] - v[a].p[x]);
            for (auto j : {a, b, c}) v[j].n[k] += normal;
        }
    }
    for (auto& vert : v) {
        float* p = vert.n;
        const float len = std::sqrt(p[0]*p[0] + p[1]*p[1] + p[2]*p[2]);
        if (len > 1e-9f) for (float& x : vert.n) x /= len;
        else p[2] = 1;
    }

    return parts;
}

void readHands(HeroData& out, const Archives& archives, const Bytes& mesh, const Bytes& meta) {
    std::vector<uint16_t> idx;
    std::vector<HeroData::Vertex> v;
    const auto parts = readMesh(out, mesh, meta, idx, v);
    const size_t n = v.size();
    // Same keep set as game_vr.cpp. Other vertices of a boundary triangle
    // still use the renderer's collapsed forearm transform.
    uint8_t keep[256]{};
    for (int side : {0, 1}) {
        const std::string prefix = side ? "Right" : "Left";
        auto mark = [&](const std::string& name, bool required) {
            int b = out.bone(prefix + name);
            if (b >= 0 && b < 256) keep[b] = uint8_t(1 << side);
            else if (required) throw std::runtime_error("Missing joint " + prefix + name);
        };
        mark("Hand", true);
        mark("HandRoll", false);
        mark("ForeArmAuxRoll2", false);
        for (const char* digit : {"Thumb", "Index", "Middle", "Ring", "Pinky"})
            for (int j = 1; j <= 3; ++j) mark(std::string("Hand") + digit + std::to_string(j), true);
    }
    std::vector<uint8_t> sideMask(n);
    for (size_t i = 0; i < n; ++i)
        for (int k = 0; k < 4; ++k)
            if (v[i].w[k] > 0) sideMask[i] |= keep[v[i].j[k]];

    std::vector<int> remap(n, -1);
    unsigned sides = 0;
    for (const auto& part : parts) {
        if (part.name.rfind("xray", 0) == 0 || part.name.find(':') != std::string::npos) continue;
        const uint32_t textureId = uint32_t(out.dds.size());
        const size_t start = out.indices.size();
        for (int side : {0, 1}) {
            const uint32_t first = uint32_t(out.indices.size());
            for (uint32_t t = part.first; t < part.first + part.count; t += 3) {
                const int mask = sideMask[idx[t]] | sideMask[idx[t+1]] | sideMask[idx[t+2]];
                if (!(mask & (1 << side))) continue;
                for (int k = 0; k < 3; ++k) {
                    auto j = idx[t+k];
                    if (remap[j] < 0) {
                        remap[j] = int(out.vertices.size());
                        out.vertices.push_back(v[j]);
                    }
                    out.indices.push_back(uint16_t(remap[j]));
                }
            }
            if (out.indices.size() != first) {
                out.groups.push_back({first, uint32_t(out.indices.size()) - first, textureId, side});
                sides |= 1u << side;
            }
        }
        if (out.indices.size() == start) continue;
        out.dds.push_back(texture(archives, part.diffuse));
        if (out.dds.back().empty()) throw std::runtime_error("Missing diffuse " + part.diffuse);
        out.normals.push_back(texture(archives, part.normal));
        out.emission.push_back(texture(archives, part.emission));
        out.specular.push_back(texture(archives, part.specular));
    }
    if (sides != 3) throw std::runtime_error("Missing player hand geometry");
}
} // namespace

bool HudData::loadHud(const std::string& dir) {
    try {
        Archives a;
        if (!a.open(dir)) throw std::runtime_error("No game archives");
        const std::string base = "data/items/hud/hud";
        const std::string menu = "data/textures/animatix/output/";
        Bytes mesh, meta, hkt, hat;
        std::vector<Skeleton> skeletons;
        std::vector<Clip> clips;
        if (!a.read(base+".rhs",mesh) || !a.read(base+".rhsm",meta) ||
            !a.read(base+".hkt",hkt) || !loadHkt(hkt,&skeletons,nullptr))
            throw std::runtime_error("Missing HUD mesh or skeleton");
        HudData next;
        for (auto& sk : skeletons) {
            if (std::find(sk.names.begin(),sk.names.end(),"main") != sk.names.end()) {
                next.sk=std::move(sk);
                break;
            }
        }
        if (next.sk.names.empty() || next.sk.names.size()>32)
            throw std::runtime_error("Invalid HUD skeleton");
        if (a.read("data/items/hud/animations/idle.hkt",hkt) && loadHkt(hkt,nullptr,&clips) &&
            !clips.empty() && clips[0].frames>0) next.idle=std::move(clips[0]);
        const auto parts=readMesh(next,mesh,meta,next.indices,next.vertices);
        next.dds.push_back(texture(a,parts.front().diffuse));
        if (next.dds[0].empty() || !a.read(menu+"menu_windows.hat",hat) ||
            !a.read(menu+"_menu_windows_output.dds",next.atlas))
            throw std::runtime_error("Missing HUD texture or sprite atlas");
        next.sprites.assign(hat.begin(),hat.end());
        *this=std::move(next);
        return true;
    } catch (const std::exception& e) {
        error=e.what();
        return false;
    }
}

bool FirearmData::loadFirearm(const std::string& dir,int slot) {
    try {
        if (slot != 1 && slot != 2) throw std::runtime_error("Invalid firearm slot");
        Archives a;
        if (!a.open(dir)) throw std::runtime_error("No game archives");
        const std::string name = slot==1 ? "gun_kinetic" : "gun_energetic";
        const std::string folder = "data/items/" + name + "/", base = folder + name;
        Bytes mesh, meta, hkt;
        std::vector<Skeleton> skeletons;
        if (!a.read(base+".rhs",mesh) || !a.read(base+".rhsm",meta) ||
            !a.read(base+".hkt",hkt) || !loadHkt(hkt,&skeletons,nullptr))
            throw std::runtime_error("Missing mesh or skeleton for " + name);
        FirearmData next;
        for (auto& s : skeletons)
            if (lower(s.name).rfind("ragdoll",0)!=0 && s.names.size()>next.sk.names.size())
                next.sk=std::move(s);
        if (next.sk.names.empty() || next.sk.names.size()>96)
            throw std::runtime_error("Unexpected " + name + " skeleton");
        std::vector<uint16_t> src;
        const auto parts=readMesh(next,mesh,meta,src,next.vertices);
        auto clip=[&](const std::string& key,Clip& dest) {
            std::vector<Clip> clips;
            if (a.read(folder+"animations/"+key+".hkt",hkt) && loadHkt(hkt,nullptr,&clips) &&
                !clips.empty() && clips[0].frames>0) dest=std::move(clips[0]);
        };
        auto copyPart=[&](const Part& p) {
            next.indices.insert(next.indices.end(),src.begin()+p.first,src.begin()+p.first+p.count);
        };
        // All solid groups share the same four DDS atlases.
        const auto& body=parts.front();
        next.dds.push_back(texture(a,body.diffuse));
        next.normals.push_back(texture(a,body.normal));
        next.specular.push_back(texture(a,body.specular));
        next.emission.push_back(texture(a,body.emission));
        if (next.dds[0].empty() || next.normals[0].empty() || next.specular[0].empty())
            throw std::runtime_error("Missing " + name + " material");
        // Match Game::initModes, with one pre-batched solid range per mode.
        const char* names[][5]={{"automatic","shotgun","granatnik","rakietnica","sticky"},
                                {"plasma","electric","grenade","laser","x-ray"}};
        const char* effects[]={"fx_1_","fx_2_","fx_4_","fx_3_","fx_5_"};
        for (int m=0;m<5;m++) {
            auto& out=next.mode[m];
            std::string key=names[slot-1][m];
            clip(key+"_idle",out.idle);
            clip(key+(key=="automatic"?"_fire_barrel":"_fire"),out.fire);
            if (m==0) clip(key+"_after_fire",out.recovery);
            else if (slot==1) clip(key+"_reload",out.recovery);
            else if (key=="laser") clip("laser_load",out.recovery);
            if (!out.idle.frames || !out.fire.frames)
                throw std::runtime_error("Missing " + key + " animation");
            out.first=uint32_t(next.indices.size());
            for (auto& p:parts) {
                const auto& n=p.name;
                if (n.rfind("fx",0)==0) continue;
                if (slot==1) {
                    if (m!=1 && n.rfind("02_shotgun_",0)==0) continue;
                    if (m!=0 && n.rfind("01_rifle_",0)==0 && (n!="01_rifle_2" || m==1 || m==3)) continue;
                    if (m!=0 && m!=3 && n.rfind("05_rocket_launcher_",0)==0) continue;
                    if (m!=3 && n.rfind("00_body_new",0)==0) continue;
                    if ((m==1 || m==3) && n.rfind("03b_sticky_grenade_",0)==0) continue;
                    if ((m==0 || m==1 || m==3) && n.rfind("04_grenade_laucher_",0)==0 && n.back()>='3') continue;
                }
                copyPart(p);
            }
            out.count=uint32_t(next.indices.size())-out.first;
            if (slot==2) for (auto& p:parts) if (p.name.rfind(effects[m],0)==0) {
                out.effectFirst=uint32_t(next.indices.size());
                out.effectCount=p.count;
                copyPart(p);
                break;
            }
        }
        if (slot==2) {
            // The authored FX materials use FX_3_e with scrolling UVs.
            next.emission.push_back(texture(a,"fx_3_e"));
            for (auto& p:parts) if (p.name.find("refraction")!=std::string::npos) {
                next.glassFirst=uint32_t(next.indices.size());
                next.glassCount=p.count;
                copyPart(p);
                break;
            }
        }
        *this=std::move(next);
        return true;
    } catch (const std::exception& e) {
        error=e.what();
        return false;
    }
}

bool HeroData::loadKatana(const std::string& dir) {
    try {
        Archives archives;
        if (!archives.open(dir)) throw std::runtime_error("No game archives");
        const std::string base = "data/weapon/player/sword/sword_energetic";
        Bytes mesh, meta;
        if (!archives.read(base + ".rhs", mesh) || !archives.read(base + ".rhsm", meta))
            throw std::runtime_error("Missing sword_energetic mesh");
        HeroData next;
        const auto parts = readMesh(next, mesh, meta, next.indices, next.vertices);
        // The sword has one rigid bind pose. Draw opaque layers first.
        // ingame_blood_energetic.mat explicitly disables the decal groups.
        auto layer = [&](const char* name, Group::Surface surface, uint32_t map) -> const Part& {
            for (const auto& p : parts) if (p.name == name && p.count) {
                next.groups.push_back({p.first, p.count, map, -1, surface});
                return p;
            }
            throw std::runtime_error(std::string("Missing sword layer ") + name);
        };
        const auto& metal = layer("katana_energetic", Group::Solid, 0);
        const auto& gradient = layer("katana_energy03", Group::Gradient, 1);
        layer("katana_energy", Group::Core, 0);
        layer("katana_energy02", Group::Edge, 2);
        for (auto part : {&metal, &gradient}) {
            next.dds.push_back(texture(archives, part->diffuse));
            next.normals.push_back(texture(archives, part->normal));
            next.emission.push_back(texture(archives, part->emission));
            next.specular.push_back(texture(archives, part->specular));
        }
        // ingame_katana_enery.mat overrides the RHSM binding with a scrolling
        // additive sprite. No normal texture needed at fRefractionScale = 0.
        next.dds.emplace_back();
        next.normals.emplace_back();
        next.specular.emplace_back();
        next.emission.push_back(texture(archives, "orb_01_d_d"));
        if (next.dds[0].empty() || next.dds[1].empty() || next.emission[0].empty() || next.emission[2].empty() ||
            next.normals[0].empty() || next.specular[0].empty())
            throw std::runtime_error("Missing sword material");
        *this = std::move(next);
        return true;
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
}

bool HeroData::load(const std::string& dir) {
    try {
        Archives archives;
        if (!archives.open(dir)) throw std::runtime_error("No game archives");
        const std::string base = "data/characters/player/player";
        Bytes mesh, meta, hkt;
        if (!archives.read(base + ".rhs", mesh) || !archives.read(base + ".rhsm", meta))
            throw std::runtime_error("Missing player mesh");
        HeroData next;
        for (const char* name : {".hkt", "_skeleton.hkt"}) {
            std::vector<Skeleton> skeletons;
            if (!archives.read(base + name, hkt) || !loadHkt(hkt, &skeletons, nullptr)) continue;
            for (auto& s : skeletons)
                if (lower(s.name).rfind("ragdoll", 0) != 0 && s.names.size() > next.sk.names.size())
                    next.sk = std::move(s);
            if (!next.sk.names.empty()) break;
        }
        if (next.sk.names.empty()) throw std::runtime_error("Missing player skeleton");
        readHands(next, archives, mesh, meta);
        *this = std::move(next);
        return true;
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
}
