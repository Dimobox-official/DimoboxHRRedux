// Standalone. Uses an exclusively-created temporary directory, never the game save directory.
#include "checkpoint_store.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>

int main(){
    namespace fs=std::filesystem;
    auto stamp=std::chrono::steady_clock::now().time_since_epoch().count();
    auto root=fs::temp_directory_path()/("hr_checkpoint_test_"+std::to_string(stamp));
    if(!fs::create_directory(root))return 1;
    hr::CheckpointFile f{root.string()+"/"};
    assert(f.latest().seq==0);
    const std::string first("a\0b\0c",5);
    assert(f.write(2,0xffff1234u,first));
    auto old=f.latest();
    assert(old.seq==1&&old.chapter==2&&old.map==0xffff1234u&&old.bytes==first);
    assert(f.write(3,8,"second"));
    assert(f.latest().chapter==3);
    std::ofstream(f.path(2),std::ios::binary|std::ios::trunc)<<"HRC1";
    assert(f.latest().bytes==first);
    assert(f.write(4,9,"payload"));
    std::fstream(f.path(2),std::ios::in|std::ios::out|std::ios::binary).seekp(24).put('x');
    assert(f.latest().seq==1);
    assert(!f.write(hr::chapterCount,1,"bad"));
    assert(!f.write(1,1,""));
    assert(!f.write(-1,1,"bad"));
    assert(!f.write(1,1,std::string(f.limit+1,'x')));
    assert(f.write(-1,0,{}));
    assert(f.latest().seq==2&&f.latest().chapter==-1);
    assert(f.write(0,0,"fresh"));
    assert(f.latest().bytes=="fresh");
    fs::remove(f.path(1));fs::remove(f.path(2));fs::remove(root);
    std::puts("checkpoint file: round-trip, truncated/corrupt fallback, bounds and invalidation OK");
}
