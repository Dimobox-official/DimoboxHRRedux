// Chapter-level progress. Never serialize live entities, debug overrides or asset paths.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace hr {
inline constexpr const char* chapterIds[] = {
    "level2","low3","low3b","low4","level11","mid1","mid3",
    "dlc1_crusher","dlc1_junkyard","dlc1_factory","dlc1_factory_inside","dlc1_boss_arena"
};
inline constexpr int chapterCount=sizeof(chapterIds)/sizeof(*chapterIds);

inline std::string chapterId(const std::string& path) {
    auto end=path.find_last_of('/');
    if (end==std::string::npos || end==0) return path;
    auto b=path.find_last_of('/',end-1);
    return path.substr(b==std::string::npos ? 0 : b+1,end-(b==std::string::npos ? 0 : b+1));
}
inline int chapterIndex(const std::string& id) {
    for(int i=0;i<chapterCount;i++) if(id==chapterIds[i])return i;
    return chapterCount;
}

struct Progress {
    int chapter=-1;
    unsigned completed=0;
    int xp=0;
    std::array<int,3> tier{};
    bool valid() const {
        if(chapter < -1 || chapter>=chapterCount || completed>=(1u<<chapterCount) || xp<0 || xp>100000000) return false;
        for(auto v:tier) if(v<0 || v>4) return false;
        return true;
    }
    bool operator==(const Progress& o) const {
        return chapter==o.chapter && completed==o.completed && xp==o.xp && tier==o.tier;
    }
};

// Write alternate slots. The last confirmed one remains readable if power is lost during a write.
struct ProgressStore {
    std::string base;
    Progress last{};
    unsigned generation=0;
    static uint32_t checksum(const std::string& s) {
        uint32_t hash=2166136261u;
        for(unsigned char c:s) hash=(hash^c)*16777619u;
        return hash;
    }
    std::string filename(unsigned rev) const { return base+(rev%2 ? "progress_a.sav":"progress_b.sav"); }
    static std::string encode(unsigned rev, const Progress& p) {
        char buf[192];
        std::snprintf(buf,sizeof buf,"HRP1 %u %d %u %d %d %d %d",rev,p.chapter,p.completed,p.xp,p.tier[0],p.tier[1],p.tier[2]);
        std::string prefix(buf);
        std::snprintf(buf,sizeof buf," %08x\n",unsigned(checksum(prefix)));
        return prefix+buf;
    }
    bool open(const std::string& directory) {
        generation=0; last={}; base=directory;
        if(base.empty())return false;
        if(base.back()!='/' && base.back()!='\\') base+='/';
        for(unsigned slot=0;slot<2;slot++){
            FILE* file=std::fopen(filename(slot).c_str(),"rb");
            if(!file) continue;
            char buf[193]{};
            size_t len=std::fread(buf,1,192,file);
            std::fclose(file);
            Progress p; unsigned rev=0;
            if(len>=192 || std::sscanf(buf,"HRP1 %u %d %u %d %d %d %d",&rev,&p.chapter,&p.completed,&p.xp,&p.tier[0],&p.tier[1],&p.tier[2])!=7) continue;
            if(rev%2!=slot || !p.valid() || rev<=generation || rev>=0x7fffffffu || encode(rev,p)!=std::string(buf,len)) continue;
            last=p; generation=rev;
        }
        return generation!=0;
    }
    bool save(const Progress& p) {
        if(base.empty() || !p.valid() || generation>=0x7ffffffeu) return false;
        if(generation && p==last)return true;
        auto raw=encode(generation+1,p);
        FILE* file=std::fopen(filename(generation+1).c_str(),"wb");
        if(!file)return false;
        bool ok=std::fwrite(raw.data(),1,raw.size(),file)==raw.size();
        if(std::fclose(file)!=0 || !ok)return false;
        ++generation; last=p; return true;
    }
};
}
