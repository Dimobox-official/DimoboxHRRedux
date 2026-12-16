// Standalone CPU animation check. Pass the extracted data/characters/player
// directory as argv[1], and link anim.cpp + hkt.cpp with pc/compat headers.
#include "avatar_rig.h"
#include <fstream>
#include <map>
#include <cstdio>

extern "C" int __android_log_print(int, const char*, const char*, ...) { return 0; }
#define CHECK(x) do { if(!(x)) {std::fprintf(stderr,"avatar:%d: %s\n",__LINE__,#x);return 1;} } while(false)

int main(int argc,char** argv){
    CHECK(argc==2);
    auto read = [&](std::string name){
        std::ifstream f(std::string(argv[1])+"/"+name+".hkt",std::ios::binary);
        return std::vector<uint8_t>(std::istreambuf_iterator<char>(f),{});
    };
    std::vector<Skeleton> skeletons;
    CHECK(loadHkt(read("player"),&skeletons,nullptr));
    auto it=std::find_if(skeletons.begin(),skeletons.end(),[](auto& s){return s.names.size()==73;});
    CHECK(it!=skeletons.end());
    const auto& sk=*it;
    std::map<std::string,Clip> clips;
    hr::AvatarRig rig;
    rig.bind(sk,[&](std::string name)->const Clip*{
        std::vector<Clip> loaded;
        if(!loadHkt(read("animations/"+name),nullptr,&loaded)||loaded.empty())return nullptr;
        return &(clips[name]=std::move(loaded.front()));
    });
    CHECK(rig.idle && rig.seat && rig.jump && rig.land && rig.sprint);
    CHECK(clips.size()==19);
    float hand[16],feet[3]={12,4,0},look[3]={0,1,0},vel[3]={};
    auto step=[&](bool ground, int mode){
        rig.step(sk,feet,vel,look,ground,1.f/60.f,mode,0,nullptr,0,true,hand);
    };
    step(true,2);
    CHECK(rig.palette.size()==73*16);
    CHECK(hand[13]>feet[1]+.2f && hand[14]>1.1f && hand[14]<1.6f);
    CHECK(std::abs(rig.world[16*rig.hand+12])<.3f); // arms no longer in bind pose
    for(int dir=0;dir<8;++dir){
        const float a=dir*.7853981634f;
        vel[0]=5.5f*std::sin(a); vel[1]=5.5f*std::cos(a);
        float lo=10,hi=-10;
        for(int i=0;i<78;++i){
            step(true,2);
            for(auto v:rig.palette)CHECK(std::isfinite(v));
            lo=std::min(lo,rig.world[10*16+14]); hi=std::max(hi,rig.world[10*16+14]);
        }
        CHECK(hi-lo>.12f);
    }
    vel[0]=0;vel[1]=9;
    for(int i=0;i<60;++i) step(true,1);
    CHECK(rig.speed>8.9f);
    for(int i=0;i<16;++i) step(false,2);
    CHECK(rig.world[10*16+14]>.18f && rig.world[14*16+14]>.18f);
    step(true,2); CHECK(rig.contact<.03f);
    for(int i=0;i<35;++i) step(true,3);
    const float h=rig.world[16*rig.hips+14];
    CHECK(h>.48f && h<.65f);
    rig.reset(); CHECK(rig.palette.empty() && rig.pose.empty());
    std::printf("avatar: %zu bones, %zu clips, all 8 directions, sprint/jump/landing/seat ok, hip z %.2fm\n",sk.names.size(),clips.size(),h);
}
