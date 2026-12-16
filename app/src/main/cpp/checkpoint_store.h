#pragma once
#include "campaign_progress.h"
#include <cstdint>
#include <cstring>

// Two independently checksummed slots. No pointers, handles, asset paths or
// raw engine structures in the file. The latest valid generation wins across
// ALL chapters, so an old checkpoint cannot resurrect after a new game.
namespace hr {
struct CheckpointFile {
    static constexpr size_t limit = 6 * 1024 * 1024;
    std::string base;
    struct Record {
        uint32_t seq=0, map=0;
        int chapter=-1;
        std::string bytes;
    };
    static void put(std::string& bytes,uint32_t n) {
        for(int i=0;i<4;i++)bytes.push_back(char((n>>(8*i))&255));
    }
    static uint32_t word(const char* p) {
        auto b=reinterpret_cast<const unsigned char*>(p);
        return unsigned(b[0]) | unsigned(b[1])<<8 | unsigned(b[2])<<16 | unsigned(b[3])<<24;
    }
    std::string path(unsigned slot) const {
        return base+(slot&1?"checkpoint_a.hrc":"checkpoint_b.hrc");
    }
    Record latest() const {
        Record result;
        if(base.empty())return result;
        for(unsigned slot=0;slot<2;slot++){
            FILE* f=std::fopen(path(slot).c_str(),"rb");
            if(!f)continue;
            char header[24]{};
            const bool read=std::fread(header,1,sizeof header,f)==sizeof header;
            const auto length=word(header+16),seq=word(header+4),chapter=word(header+8);
            if(!read||std::memcmp(header,"HRC1",4)||length>limit||seq<=result.seq||
               (seq&1)!=slot||chapter>unsigned(chapterCount)||(!chapter)!=(!length)){
                std::fclose(f);continue;
            }
            std::string data(header,20);
            data.resize(20+length);
            const bool ok=std::fread(data.data()+20,1,length,f)==length&&std::fgetc(f)==EOF&&!std::ferror(f);
            std::fclose(f);
            if(!ok||ProgressStore::checksum(data)!=word(header+20))continue;
            result={seq,word(header+12),int(chapter)-1,data.substr(20)};
        }
        return result;
    }
    bool write(int chapter,uint32_t map,const std::string& bytes) const {
        if(base.empty()||chapter< -1||chapter>=chapterCount||bytes.size()>limit||
           (chapter<0)!=bytes.empty())return false;
        const unsigned seq=latest().seq+1;
        if(!seq)return false;
        std::string s="HRC1";
        put(s,seq);put(s,unsigned(chapter+1));put(s,map);put(s,unsigned(bytes.size()));
        const auto digest=ProgressStore::checksum(s+bytes);
        put(s,digest);s+=bytes;
        FILE* f=std::fopen(path(seq).c_str(),"wb");
        if(!f)return false;
        const bool ok=std::fwrite(s.data(),1,s.size(),f)==s.size();
        return !std::fclose(f)&&ok;
    }
};
}
