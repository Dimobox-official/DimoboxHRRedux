// HR Redux Mobile — архивы pc_arch_*.bin. Автор: dimobox
// Формат: u32 count; count * { u32 nameLen; name; u32 size; u32 packedSize; u64 offset; u64 time }
// Данные файла: base + offset + 4; если packedSize != 0 — zlib.
#include "archive.h"
#include <algorithm>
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
        std::vector<uint8_t> hdr;
        uint64_t pos = 4;
        int fi = (int)fds.size();
        std::vector<uint8_t> buf(1 << 16);
        bool ok = true;
        for (uint32_t i = 0; i < cnt && ok; i++) {
            uint32_t l;
            if (!preadAll(fd, &l, 4, pos) || l > 4096) { ok = false; break; }
            std::string name(l, '\0');
            preadAll(fd, &name[0], l, pos + 4);
            struct { uint32_t us, cs; uint64_t off, ft; } __attribute__((packed)) rec;
            if (!preadAll(fd, &rec, 24, pos + 4 + l)) { ok = false; break; }
            pos += 4 + l + 24;
            name = lower(name);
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
        if (!ok) { close(fd); continue; }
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
