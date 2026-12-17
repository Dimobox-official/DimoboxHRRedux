#pragma once
#include <windows.h>
#include <mmsystem.h>
#include "archive.h"
#include <cstring>
namespace mods {
inline constexpr const char* names[]={"","pistol","357","smg1","ar2","shotgun","crossbow","rpg","grenade",
                                     "crowbar","physcannon","bugbait","stunstick","slam"};
class Audio {
    struct Clip {
        std::vector<uint8_t> data;
        WAVEFORMATEX fmt{};
        bool load(const Archives& arch,const std::string& path){
            int fd;uint64_t at,len;
            std::vector<uint8_t> v;
            if(!arch.locate(path,fd,at,len)||len<44||len>8*1024*1024||!arch.read(path,v)||v.size()!=len||
               memcmp(v.data(),"RIFF",4)||memcmp(v.data()+8,"WAVE",4))return false;
            for(size_t p=12;p+8<=v.size();){
                unsigned size=0;memcpy(&size,&v[p+4],4);
                if(size>v.size()-p-8)return false;
                if(!memcmp(&v[p],"fmt ",4)&&size>=16)memcpy(&fmt,&v[p+8],16);
                if(!memcmp(&v[p],"data",4)&&size&&fmt.wFormatTag==1&&fmt.nChannels>=1&&fmt.nChannels<=2&&
                   fmt.nSamplesPerSec>=8000&&fmt.nSamplesPerSec<=192000&&(fmt.wBitsPerSample==8||fmt.wBitsPerSample==16)&&
                   fmt.nBlockAlign==fmt.wBitsPerSample*fmt.nChannels/8 && !(size%fmt.nBlockAlign)){
                    data.assign(v.begin()+p+8,v.begin()+p+8+size);
                    return true;
                }
                p+=8+size+(size&1);
            }
            return false;
        }
    } clips[14][2];
    struct Voice {
        HWAVEOUT out{};WAVEHDR hdr{};WAVEFORMATEX fmt{};
        ~Voice(){if(out){ waveOutReset(out);waveOutUnprepareHeader(out,&hdr,sizeof hdr);waveOutClose(out); }}
        bool play(Clip& clip) {
            if(out && (hdr.dwFlags&WHDR_INQUEUE)) return false;
            if(out) {
                waveOutUnprepareHeader(out,&hdr,sizeof hdr);
                if(memcmp(&fmt,&clip.fmt,sizeof fmt)) {waveOutClose(out);out=nullptr;}
            }
            fmt=clip.fmt;
            if(!out && waveOutOpen(&out,WAVE_MAPPER,&fmt,0,0,CALLBACK_NULL)!=MMSYSERR_NOERROR)return false;
            hdr={};hdr.lpData=(char*)clip.data.data();hdr.dwBufferLength=DWORD(clip.data.size());
            return waveOutPrepareHeader(out,&hdr,sizeof hdr)==0 && waveOutWrite(out,&hdr,sizeof hdr)==0;
        }
    } voices[8];
public:
    int load(){
        Archives arch;int count=0;
        if(!arch.mountExtra("pc_arch_hl2view.bin"))return 0;
        for(int i=1;i<=13;i++)for(int j=0;j<2;j++)
            count+=clips[i][j].load(arch,std::string("data/local/hl2/")+names[i]+(j?"_reload.wav":"_fire.wav"));
        return count;
    }
    void play(int id,bool reload){
        if(id<=0||id>13||clips[id][reload].data.empty())return;
        for(auto& voice:voices)if(voice.play(clips[id][reload]))break;
    }
};
}
