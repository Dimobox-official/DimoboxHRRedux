// Standalone C++17 regression test, no graphics or game data.
#include "campaign_progress.h"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;
using namespace hr;
#define CHECK(test) do { if (!(test)) { std::fprintf(stderr,"campaign:%d failed: %s\n",__LINE__,#test); return 1; } } while (false)

struct TestDirectory {
    fs::path dir;
    ~TestDirectory() {
        std::error_code ec;
        for (auto file : {"progress_a.sav","progress_b.sav"}) fs::remove(dir / file,ec);
        fs::remove(dir,ec);
    }
};
static bool overwrite(const std::string& path, const std::string& bytes) {
    std::ofstream out(path,std::ios::binary | std::ios::trunc);
    out.write(bytes.data(),bytes.size());
    out.close();
    return bool(out);
}

int main() {
    constexpr const char* ids[] = {
        "level2","low3","low3b","low4","level11","mid1","mid3",
        "dlc1_crusher","dlc1_junkyard","dlc1_factory","dlc1_factory_inside","dlc1_boss_arena"
    };
    static_assert(chapterCount == sizeof(ids)/sizeof(*ids));
    for (int i=0; i<chapterCount; ++i) {
        const std::string id = ids[i];
        CHECK(chapterIndex(id) == i);
        CHECK(chapterId("data/levels/"+id+"/scene.rhm") == id);
        CHECK(chapterId(id) == id);
    }
    CHECK(chapterIndex("other") == chapterCount && chapterIndex("") == chapterCount);

    auto temp = fs::temp_directory_path() / ("hr-campaign-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    CHECK(fs::create_directory(temp));
    TestDirectory cleanup{temp};
    const std::string dir = temp.string();
    ProgressStore s;
    Progress one{0,1,125,{0,1,2}}, two{5,0x1f,735,{4,2,1}}, three{11,0xfff,100000000,{4,4,4}};
    CHECK(!s.open("") && !s.save(one));
    CHECK(!s.open(dir) && s.generation == 0 && s.last == Progress{});
    CHECK(s.save(one) && s.generation == 1 && s.save(one) && s.generation == 1);
    CHECK(s.save(two) && s.generation == 2);
    CHECK(s.open(dir+"/") && s.generation == 2 && s.last == two);

    Progress bad = two;
    bad.chapter = chapterCount;
    CHECK(!s.save(bad));
    bad = two; bad.completed = 1u << chapterCount;
    CHECK(!s.save(bad));
    bad = two; bad.xp = -1;
    CHECK(!s.save(bad));
    bad = two; bad.tier[2] = 5;
    CHECK(!s.save(bad) && s.generation == 2);

    // Every damaged newer slot must select the previous, valid save.
    auto data = ProgressStore::encode(2,two);
    auto altered = data;
    altered.at(altered.find("735")) = '8';
    for (const auto& corrupt : {altered, data.substr(0,10), data+"junk", std::string(220,'X'),
                               ProgressStore::encode(3,two), ProgressStore::encode(2,bad)}) {
        CHECK(overwrite(s.filename(2),corrupt));
        CHECK(s.open(dir) && s.generation == 1 && s.last == one);
    }
    CHECK(s.save(two) && s.save(three));
    CHECK(s.open(dir) && s.generation == 3 && s.last == three);
    CHECK(overwrite(s.filename(3),"") && s.open(dir) && s.last == two);
    CHECK(overwrite(s.filename(2),"garbage"));
    CHECK(!s.open(dir) && s.generation == 0 && s.last == Progress{});
    CHECK(s.save(one) && s.open(dir) && s.generation == 1 && s.last == one);
    std::puts("campaign: chapter order, validation, slot rotation, checksum and fallback passed");
}
