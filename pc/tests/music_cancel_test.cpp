// Standalone PC test. Link only with combatmusic.cpp and pc/compat headers.
// The stub decoder waits for cancellation, without requiring audio hardware.
#include "combatmusic.h"
#include "music.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <sys/resource.h>
#include <unistd.h>

#ifdef NDEBUG
#error Build this test without NDEBUG
#endif
using namespace std::chrono;
static std::atomic<int> stage{0};
static int blockAt;
static int reads;
static bool cancelled;
static bool fromFd;
static std::atomic<bool> stopFile{false};

extern "C" int __android_log_print(int, const char*, const char*, ...) { return 0; }
int setpriority(int,int,int) { return 0; }
int gettid() { return 0; }
void Mixer::stopVoice(int,float) {}
int Mixer::play(const Pcm*,float,float,bool,float) { return 0; }
void Mixer::setVolume(int,float) {}
Archives::~Archives()=default;
std::string lower(std::string s) {
    for(char& c:s) if(c>='A'&&c<='Z') c+='a'-'A';
    return s;
}
static std::vector<uint8_t> bank;
static void singleTrack(const std::string& name, size_t bytes) {
    uint32_t names=5+(uint32_t)name.size();
    bank.assign(60+8+names+bytes,0);
    std::memcpy(bank.data(),"FSB5",4);
    bank[4]=1; bank[8]=1; bank[12]=8; bank[16]=(uint8_t)names;
    bank[24]=15; bank[68]=4;
    uint32_t length=(uint32_t)bytes;
    std::memcpy(&bank[20],&length,4);
    std::memcpy(&bank[72],name.data(),name.size());
}
bool Archives::locate(const std::string&,int& fd,uint64_t& offset,uint64_t& size) const {
    if (!fromFd) return false;
    fd=1; offset=0; size=bank.size(); return true;
}
bool Archives::read(const std::string&,std::vector<uint8_t>& out) const {
    const char* names[]={"Ambient 1","walka1","Walka 1-KN"};
    assert(reads<3);
    singleTrack(names[reads++],128);
    out=bank;
    return true;
}
ssize_t pread64(int,void* out,size_t n,off64_t offset) {
    assert(n<=256*1024 && offset>=0 && offset+n<=bank.size());
    std::memcpy(out,bank.data()+offset,n);
    if (++reads==3) stopFile=true;
    return (ssize_t)n;
}
bool decodeFsbVorbis(const std::vector<uint8_t>&,const std::string&,Pcm&,
                     const std::function<void(size_t)>&,const std::atomic<bool>* flag) {
    assert(flag);
    if (++stage!=blockAt) return true;
    const auto deadline=steady_clock::now()+seconds(3);
    while (!flag->load() && steady_clock::now()<deadline) std::this_thread::yield();
    cancelled=flag->load();
    return false;
}
int main() {
    Archives archives;
    Mixer mixer;
    CombatMusic music;
    for (int repeat=0;repeat<10;++repeat) for(int target=1;target<=3;++target) {
        stage=0; reads=0; blockAt=target; cancelled=false;
        music.start(archives,&mixer,{"combat1"},"level1amb");
        const auto deadline=steady_clock::now()+seconds(3);
        while (stage<target && steady_clock::now()<deadline) std::this_thread::yield();
        assert(stage==target);
        music.stop();
        assert(cancelled && reads==target);
    }
    singleTrack("test",1024*1024);
    fromFd=true;
    reads=0; Pcm p;
    assert(!decodeFsbSampleFromArchive(archives,"test","test",p,false,nullptr,&stopFile));
    assert(stopFile && reads==3);
    assert(!decodeFsbSampleFromArchive(archives,"test","test",p,false,nullptr,&stopFile));
    assert(reads==3);
    std::puts("30 cancelled workers (ambient, combat, ending) and partial archive reads OK");
}
