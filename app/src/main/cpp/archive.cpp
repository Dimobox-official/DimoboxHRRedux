// HR Redux Mobile — архивы pc_arch_*.bin. Автор: dimobox
// Формат: u32 count; count * { u32 nameLen; name; u32 size; u32 packedSize; u64 offset; u64 time }
// Данные файла: base + offset + 4; если packedSize != 0 — zlib.
#include "archive.h"
#include <algorithm>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <zlib.h>
#include <android/log.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HRMobile", __VA_ARGS__)

std::string lower(std::string s) {
    for (auto& c : s) c = c == '\\' ? '/' : (char)tolower((unsigned char)c);   // в скриптах пути бывают через обратную черту
    return s;
}

static bool preadAll(int fd, void* buf, size_t n, uint64_t off) {
    uint8_t* p = (uint8_t*)buf;
    while (n) {
        ssize_t r = pread64(fd, p, n, (off64_t)off);
        if (r <= 0) return false;
        p += r; n -= (size_t)r; off += (uint64_t)r;
    }
    return true;
}

int Archives::open(const std::string& dir) {
    DIR* d = opendir(dir.c_str());
    if (!d) return 0;
    std::vector<std::string> names;
    while (dirent* e = readdir(d)) {
        std::string n = e->d_name;
        if (n.rfind("pc_arch_", 0) == 0 && n.size() > 4 && n.substr(n.size() - 4) == ".bin") names.push_back(n);
    }
    closedir(d);
    std::sort(names.begin(), names.end());
    for (auto& n : names) {
        int fd = ::open((dir + "/" + n).c_str(), O_RDONLY);
        if (fd < 0) continue;
        uint32_t cnt = 0;
        if (!preadAll(fd, &cnt, 4, 0)) { close(fd); continue; }
        // читаем каталог целиком: он маленький по сравнению с архивом
        uint64_t pos = 4;
        int fi = (int)fds.size();
        std::vector<uint8_t> buf(1 << 16);
        // Stream the catalogue in blocks instead of three system calls per file.
        // Validate it before adding entries that would refer to a closed fd.
        struct Record { uint32_t us, cs; uint64_t off, ft; };
        static_assert(sizeof(Record)==24, "archive header layout");
        std::vector<std::pair<std::string, Record>> entries;
        size_t used=0, end=0;
        auto take = [&](void* dst,size_t len) {
            while (len) {
                if (used==end) {
                    ssize_t got = pread64(fd,buf.data(),buf.size(),(off64_t)pos);
                    if (got<=0) return false;
                    used=0; end=(size_t)got;
                }
                size_t k = std::min(len,end-used);
                memcpy(dst,buf.data()+used,k);
                dst=(uint8_t*)dst+k; pos+=k; used+=k; len-=k;
            }
            return true;
        };
        bool ok = true;
        for (uint32_t i = 0; i < cnt && ok; i++) {
            uint32_t l;
            if (!take(&l,4) || l > 4096) { ok = false; break; }
            std::string name(l, '\0');
            Record rec;
            if (!take(&name[0],l) || !take(&rec,24)) { ok=false; break; }
            entries.emplace_back(lower(std::move(name)), rec);
        }
        if (!ok) { close(fd); continue; }
        for (const auto& entry : entries) {
            const auto& name=entry.first;
            const auto& rec=entry.second;
            if (!idx.count(name)) {
                idx[name] = Entry{fi, rec.us, rec.cs, rec.off};
                size_t sl = name.find_last_of('/');
                std::string b = sl == std::string::npos ? name : name.substr(sl + 1);
                const auto added = byBase.emplace(b, name);
                if (!added.second && b.size() > 4 && b.compare(b.size() - 4, 4, ".rhm") == 0) ambiguousMeshes.insert(b);
                if (b.size() > 4 && b.compare(b.size() - 4, 4, ".dds") == 0) {
                    std::string m = b.substr(0, b.size() - 4);
                    size_t k = m.find("_d");
                    if (k != std::string::npos) { m.erase(k, 2); mangled.emplace(m, name); }
                }
            }
        }
        fds.push_back(fd);
        bases.push_back(pos);
        LOGI("archive %s: %u files", n.c_str(), cnt);
    }
    return (int)fds.size();
}

bool Archives::has(const std::string& name) const { return idx.count(lower(name)) != 0; }

bool Archives::locate(const std::string& name, int& fd, uint64_t& offset, uint64_t& size) const {
    auto it = idx.find(lower(name));
    if (it == idx.end() || it->second.cs != 0) return false;
    const Entry& e = it->second;
    fd = fds[e.file]; offset = bases[e.file] + e.off + 4; size = e.us;
    return true;
}

bool Archives::read(const std::string& name, std::vector<uint8_t>& out) const {
    auto it = idx.find(lower(name));
    if (it == idx.end()) return false;
    const Entry& e = it->second;
    uint64_t at = bases[e.file] + e.off + 4;
    if (e.cs == 0) {
        out.resize(e.us);
        return preadAll(fds[e.file], out.data(), e.us, at);
    }
    std::vector<uint8_t> packed(e.cs);
    if (!preadAll(fds[e.file], packed.data(), e.cs, at)) return false;
    out.resize(e.us);
    z_stream z{};
    if (inflateInit(&z) != Z_OK) return false;
    z.next_in = packed.data(); z.avail_in = e.cs;
    z.next_out = out.data(); z.avail_out = e.us;
    int r = inflate(&z, Z_FINISH);
    inflateEnd(&z);
    return r == Z_STREAM_END || z.avail_out == 0;
}

std::string Archives::findByBase(const std::string& base, const char* ext) const {
    auto it = byBase.find(lower(base) + ext);
    return it == byBase.end() ? std::string() : it->second;
}

std::string Archives::resolveMesh(const std::string& name) const {
    std::string path = lower(name);
    if (path.empty()) return {};
    if (path.size() < 4 || path.compare(path.size() - 4, 4, ".rhm") != 0) path += ".rhm";
    if (has(path)) return path;
    const auto slash = path.find_last_of('/');
    const std::string file = slash == std::string::npos ? path : path.substr(slash + 1);
    const auto it = byBase.find(file);
    return it != byBase.end() && !ambiguousMeshes.count(file) ? it->second : std::string();
}

std::string Archives::findTexture(const std::string& name) const {
    std::string n = lower(name);
    if (n.empty()) return {};
    const bool hasExt = n.size() >= 4 && n.compare(n.size() - 4, 4, ".dds") == 0;
    if (n.find('/') != std::string::npos) {
        const std::string path = hasExt ? n : n + ".dds";
        if (has(path)) return path;
        if (path.rfind("textures/", 0) == 0 && has("data/" + path)) return "data/" + path;
        n.erase(0, n.find_last_of('/') + 1);
    }
    if (hasExt) n.resize(n.size() - 4);
    std::string p = findByBase(n, ".dds");
    if (!p.empty()) return p;
    auto it = mangled.find(n);
    return it == mangled.end() ? std::string() : it->second;
}

std::vector<std::string> Archives::list(const char* prefix, const char* ext) const {
    std::vector<std::string> r;
    std::string p = prefix, x = ext;
    for (auto& kv : idx) {
        const std::string& n = kv.first;
        if (n.rfind(p, 0) == 0 && n.size() >= x.size() && n.compare(n.size() - x.size(), x.size(), x) == 0) r.push_back(n);
    }
    std::sort(r.begin(), r.end());
    return r;
}
