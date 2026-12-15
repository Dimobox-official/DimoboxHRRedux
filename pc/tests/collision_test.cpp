// Standalone. From HRMOD_port/pc:
// clang++ -std=c++17 -O2 -Icompat -I../app/src/main/cpp tests/collision_test.cpp ../app/src/main/cpp/collision.cpp -o collision_test.exe
// Optional arguments: extracted level .mopp files (raw geometry only, no material filters or props).
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <vector>
#include "collision.h"

static int failed;
static void check(bool result, const char* name) {
    if (!result) { std::printf("FAIL %s\n", name); ++failed; }
}
static bool near(float a, float b) { return std::abs(a - b) < 0.0001f; }

static void plane(Collision& c, float x0, float x1, float z, float w = 3.f) {
    float a[] = {x0,-w,z}, b[] = {x1,-w,z}, p[] = {x1,w,z}, q[] = {x0,w,z};
    c.addTriangle(a,b,p); c.addTriangle(a,p,q);
}
static void wall(Collision& c, float x, float bottom, float top) {
    float a[] = {x,-3,bottom}, b[] = {x,3,bottom}, p[] = {x,3,top}, q[] = {x,-3,top};
    c.addTriangle(a,b,p); c.addTriangle(a,p,q);
}
static const float identity[] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
static const float right[] = {1,0,0};

static void rays() {
    Collision c;
    plane(c,0,12,-2,4); // grid boundaries at (4,0)
    float a[] = {4.1f,-0.2f,0}, b[] = {4.1f,-0.01f,0}, e[] = {4.1f,-0.1f,2};
    c.curTag = 10; c.curOwner = 5; c.addTriangle(a,b,e); c.build();
    float o[] = {0.5f,-3.7f,1}, d[] = {0.70710678f,0.70710678f,0}, t;
    check(c.raycast(o,d,10,t) && near(t,3.6f/d[0]), "corner sliver (+)");
    float back[] = {7.7f,3.5f,1}, rev[] = {-d[0],-d[1],0};
    check(c.raycast(back,rev,10,t) && near(t,3.6f/d[0]), "corner sliver (-)");
    float side[] = {0,-0.1f,1};
    check(c.raycast(side,right,4.1f,t) && near(t,4.1f), "inclusive far endpoint");
    check(c.raycast(side,right,10,t) && c.lastTag == 10 && c.lastOwner == 5, "static hit metadata");
    c.setGroupOn(5,false);
    check(!c.raycast(side,right,10,t) && c.lastTag == -1, "hidden surface and metadata");
    c.setGroupOn(5,true);
    float mn[] = {2,-1,0}, mx[] = {2.1f,1,2};
    int id = c.addBox(identity,mn,mx);
    check(c.raycast(side,right,10,t) && near(t,2) && c.lastBox == id &&
          c.lastOwner == -1 && c.lastTag == -1, "box wins over static geometry");
    check(c.rayStatic(side,right,10,t) && near(t,4.1f) && c.lastBox == -1, "static query metadata");
    float z,n;
    check(c.groundBelow(2.05f,0,3,2,z,n) && near(z,2), "box at zMin");
    check(c.groundBelow(2.05f,0,2,1,z,n) && near(z,2), "box at zTop");
    c.enableBox(id,false);
    check(c.raycast(side,right,10,t) && near(t,4.1f), "disabled box");
    c.clear();
    float p0[]={0,0,0}, p1[]={3,3,0}, p2[]={3,0,0}, p3[]={0,3,0};
    c.addTriangle(p0,p1,p2); c.addTriangle(p1,p0,p3); c.build();
    int seams = 0;
    for (int i = 0; i <= 3000; ++i) {
        float u = i / 1000.f;
        if (!c.groundBelow(u,u,1,-1,z,n) || !near(z,0)) ++seams;
    }
    if (seams) std::printf("missed shared-edge samples: %d\n",seams);
    check(!seams,"shared diagonal of adjacent floor triangles");
}

static void motion() {
    Collision c;
    plane(c,-5,5,0);
    c.curOwner = 42; wall(c,1,0,3); c.build();
    Player p; p.onGround = true;
    for (int i=0; i<10; ++i) p.update(c,0.08f,right,true,false);
    check(p.onGround && near(p.pos[0],1-Player::radius), "fast movement against thin wall");
    c.setGroupOn(42,false);
    for (int i=0; i<10; ++i) p.update(c,1.f/60,right,true,false);
    check(p.pos[0]>1.05f, "destroyed wall opens path");
    c.clear(); plane(c,-5,0,0); c.build();
    p = Player{}; p.onGround = true;
    p.update(c,0.08f,right,true,false);
    check(!p.onGround, "no stale support after walking off ledge");
    c.clear(); plane(c,-5,0,0); plane(c,0,4,.4f); wall(c,0,0,.4f); plane(c,-5,4,1.9f); c.build();
    p = Player{}; p.pos[0] = -1; p.onGround = true;
    for (int i=0; i<30; ++i) p.update(c,1.f/60,right,false,false);
    check(p.pos[0] <= 0 && p.pos[2]+1.75f <= 1.901f, "step cannot push head through ceiling");
    c.clear(); plane(c,-5,0,0);
    for (int i=0; i<6; ++i) { wall(c,i*.35f,i*.2f,(i+1)*.2f); plane(c,i*.35f,(i+1)*.35f,(i+1)*.2f); }
    plane(c,2.1f,8.f,1.2f); c.build();
    p = Player{}; p.pos[0] = -1; p.onGround = true;
    for (int i=0; i<45; ++i) p.update(c,1.f/60,right,false,false);
    check(p.pos[0]>2.15f && p.onGround && near(p.pos[2],1.2f), "ordinary stairs");
    p = Player{}; p.pos[0] = 4; p.pos[2] = 4; p.vel[2] = -40;
    float still[] = {0,0,0};
    p.update(c,.1f,still,false,false);
    check(p.onGround && near(p.pos[2],1.2f) && near(p.vel[2],0), "landing at terminal velocity");
}

// Reference in double, independent of the grid and the engine intersection test.
// On near-parallel faces a rounded float origin can move the ray outside the triangle.
struct Vec {
    double x,y,z;
    Vec(const float* p):x(p[0]),y(p[1]),z(p[2]) {}
    Vec(double a,double b,double c):x(a),y(b),z(c) {}
    Vec operator-(Vec b) const { return {x-b.x,y-b.y,z-b.z}; }
    Vec operator*(double t) const { return {x*t,y*t,z*t}; }
    Vec cross(Vec b) const { return {y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x}; }
    double dot(Vec b) const { return x*b.x+y*b.y+z*b.z; }
};
static bool reference(Vec a, Vec b, Vec c, Vec origin, Vec d, double& t) {
    Vec n=(b-a).cross(c-a);
    if (std::abs(n.dot(d)) <= .01) return false;
    t=(a-origin).dot(n)/d.dot(n);
    if (!(t>.001 && t<7)) return false;
    Vec p=origin-d*(-t);
    return (b-a).cross(p-a).dot(n)>=0 && (c-b).cross(p-b).dot(n)>=0 && (a-c).cross(p-c).dot(n)>=0;
}

// Check grid traversal against known points inside thousands of actual level triangles.
static void mapTest(const char* path) {
    std::ifstream in(path,std::ios::binary);
    if (!in) { check(false,path); return; }
    auto read = [&](void* out, size_t n) { return bool(in.read((char*)out,n)); };
    auto count = [&]() { uint32_t v=0; return read(&v,sizeof(v)) && v<50000000 ? v : 0u; };
    in.seekg(8);
    struct Group { uint32_t a,b,first,triangles,material; };
    struct Point { float xyz[3]; };
    std::vector<Group> groups(count());
    if (groups.empty() || !read(groups.data(),groups.size()*sizeof(Group))) { check(false,path); return; }
    std::vector<Point> verts(count());
    if (verts.empty() || !read(verts.data(),verts.size()*sizeof(Point))) { check(false,path); return; }
    std::vector<uint16_t> indices(count());
    if (indices.empty() || !read(indices.data(),indices.size()*2)) { check(false,path); return; }
    Collision c;
    size_t base = 0, raw = 0;
    struct Probe { Point origin; double t; };
    std::vector<Probe> points;
    const float d[] = {.6f,.8f,0};
    for (auto g:groups) {
        size_t end = base;
        if (g.first + 3ull*g.triangles > indices.size()) { check(false,path); return; }
        for (size_t j=0; j<g.triangles; ++j) {
            const float* p[3];
            for (int k=0; k<3; ++k) {
                size_t id=base+indices[g.first+3*j+k]; end=std::max(end,id+1);
                if (id>=verts.size()) { check(false,path); return; }
                p[k]=verts[id].xyz;
            }
            c.addTriangle(p[0],p[1],p[2]);
            if ((++raw % 131) == 0) {
                Probe probe;
                for (int k=0;k<3;++k)
                    probe.origin.xyz[k]=(p[0][k]+p[1][k]+p[2][k])/3.f - d[k]*3;
                if (reference(p[0],p[1],p[2],probe.origin.xyz,d,probe.t)) points.push_back(probe);
            }
        }
        base=end;
    }
    c.build();
    int misses=0;
    auto start=std::chrono::steady_clock::now();
    for (auto p:points) {
        const auto o = p.origin.xyz; float t;
        if (!c.rayStatic(o,d,7.f,t) || t>p.t+.01) {
            if (misses<10) std::printf("  origin (%.6f %.6f %.6f), expected <= %.6f, got %.6f\n",o[0],o[1],o[2],p.t,t);
            ++misses;
        }
    }
    auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    std::printf("%s: %zu tris, %d/%zu missed, %.1f ms\n",path,c.triCount(),misses,points.size(),ms);
    check(base==verts.size() && !points.empty() && misses==0,path);
}

int main(int argc, char** argv) {
    rays(); motion();
    for (int i=1;i<argc;++i) mapTest(argv[i]);
    std::printf("%d failures\n",failed);
    return failed?1:0;
}
