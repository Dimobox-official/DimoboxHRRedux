// From HRMOD_port/pc compile with -I../app/src/main/cpp and collision.cpp.
// Run stair_ramp.exe ../../HRMOD_extracted/data/levels/mid1/mid1.mopp
#include "collision.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

struct Point { float xyz[3]; };
struct Group { unsigned offset, size, first, count, material; };
static unsigned u32(std::ifstream& in) {
    unsigned v = 0;
    in.read((char*)&v,4);
    return v;
}
template<class T> static std::vector<T> arrayFrom(std::ifstream& in) {
    unsigned count = u32(in);
    if (count > 16000000) return {};
    std::vector<T> elements(count);
    in.read((char*)elements.data(), count*sizeof(T));
    return elements;
}

int main(int argc, char** argv) {
    if (argc != 2) { puts("Expected path to mid1.mopp"); return 2; }
    std::string path(argv[1]);
    std::ifstream in(path,std::ios::binary), meta(path.substr(0,path.find_last_of('.'))+".metabin",std::ios::binary);
    if (!in || !meta) return 2;
    meta.seekg(36);
    std::vector<bool> skip;
    for (unsigned count=u32(meta); count; --count) {
        unsigned length=u32(meta);
        if (!meta || length>4096) return 2;
        std::string s(length,' ');
        meta.read(s.data(),length); meta.seekg(44,std::ios::cur);
        skip.push_back(s.find("walkmesh")==0 || s.find("shadowcaster")==0 || s.find("occluder")!=std::string::npos);
    }
    in.seekg(8);
    auto groups=arrayFrom<Group>(in);
    auto vertices=arrayFrom<Point>(in);
    auto indices=arrayFrom<uint16_t>(in);
    if (!in || !meta) return 2;
    Collision c;
    size_t base=0;
    for (auto g:groups) {
        size_t end=base;
        if (g.material>=skip.size() || g.first+3ull*g.count>indices.size()) return 2;
        for (unsigned i=0; i<g.count; ++i) {
            const float* p[3];
            for (int j=0; j<3; ++j) {
                size_t id=base+indices[g.first+3*i+j];
                if (id>=vertices.size()) return 2;
                end=std::max(end,id+1); p[j]=vertices[id].xyz;
            }
            if (skip[g.material]) continue;
            if (std::max({p[0][0],p[1][0],p[2][0]}) < -58 || std::min({p[0][0],p[1][0],p[2][0]}) > -35 ||
                std::max({p[0][1],p[1][1],p[2][1]}) < -99 || std::min({p[0][1],p[1][1],p[2][1]}) > -65) continue;
            c.addTriangle(p[0],p[1],p[2]);
        }
        base=end;
    }
    c.build();
    // scene_mid1, entity 9844 blocker_poch_003. Test the imported and fitted orientations.
    float m[]={0,-1,0,0,.83113837f,0,-.55606586f,0,.55606586f,0,.83113825f,0,-46.7491f,-81.215f,-2.048f,1};
    float mn[]={-7,-3,-.05f},mx[]={7,3,.05f};
    int passed[2]={};
    for (int fit=0; fit<2; ++fit) {
        if (fit && (!c.alignStairRamp(m,mn,mx) || c.alignStairRamp(m,mn,mx))) return 1;
        int box=c.addBox(m,mn,mx);
        // Spawn clear of the left rail so the sphere starts outside the wall.
        for (float x:{-49.f,-48.f,-47.f,-46.f,-45.f}) for (int fps:{30,60,144}) {
            Player p; p.pos[0]=x; p.pos[1]=-86.30f; p.onGround=true;
            float nz;
            if (!c.groundBelow(x,p.pos[1],-4.1f,-6.5f,p.pos[2],nz)) return 1;
            float wish[]={0,1};
            for (int frame=0; frame<fps*2.6f; ++frame) p.update(c,1.f/fps,wish,false,false);
            bool ok=p.pos[1]>-75 && std::abs(p.pos[2]-1.8f)<0.15f && p.onGround;
            passed[fit]+=ok;
            if (x==-49.f || (fit && !ok)) printf("fit=%d x=%.2f fps=%d -> %.3f %.3f %.3f\n",fit,x,fps,p.pos[0],p.pos[1],p.pos[2]);
        }
        c.enableBox(box,false);
    }
    printf("mid1 stair routes before %d/15, after %d/15\n",passed[0],passed[1]);
    return passed[0]!=0 || passed[1]!=15;
}
