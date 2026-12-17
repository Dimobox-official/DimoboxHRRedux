// HR Redux Mobile — архивы pc_arch_*.bin. Автор: dimobox
// Формат: u32 count; count * { u32 nameLen; name; u32 size; u32 packedSize; u64 offset; u64 time }
// После каталога — u32 base; данные файла: base + offset; если packedSize != 0 — zlib.
#include "archive.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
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
#ifndef _WIN32
        if (r < 0 && errno == EINTR) continue;
#endif
        if (r <= 0) return false;
        p += r; n -= (size_t)r; off += (uint64_t)r;
    }
    return true;
}

// Input descriptors are owned by one Archives object, including during validation.
Archives::~Archives() {
    for (int fd : fds) if (fd >= 0) ::close(fd);
}

int Archives::replaceWith(Archives& next) {
    if (next.fds.empty()) return 0;
    fds.swap(next.fds);
    bases.swap(next.bases);
    idx.swap(next.idx);
    byBase.swap(next.byBase);
    ambiguousMeshes.swap(next.ambiguousMeshes);
    mangled.swap(next.mangled);
    return (int)fds.size();
}

int Archives::openFds(std::vector<int> descriptors) {
    Archives next;
    next.fds.swap(descriptors);
    // Mark *all* duplicates before any early return. A descriptor must not be
    // closed twice, even if an earlier archive turns out to be corrupt.
    bool valid = true;
    std::unordered_set<int> seen(fds.begin(), fds.end());
    for (int& fd : next.fds) {
        if (fd < 0 || !seen.insert(fd).second) { fd = -1; valid = false; }
    }
    if (!valid) return 0;
    for (size_t i = 0; i < next.fds.size(); ++i) {
        std::string label = "SAF #" + std::to_string(i + 1);
        if (!next.indexArchive(next.fds[i], label)) {
            LOGI("archive %s: invalid header, size or data range", label.c_str());
            return 0;
        }
    }
    return replaceWith(next);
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
    Archives next;
    next.fds.reserve(names.size());
    for (const auto& n : names) {
        int fd = ::open((dir + "/" + n).c_str(), O_RDONLY);
        if (fd < 0) continue;
        next.fds.push_back(fd);
        if (!next.indexArchive(fd, n)) {
            LOGI("archive %s: invalid header, size or data range; skipped", n.c_str());
            ::close(fd);
            next.fds.pop_back();
        }
    }
    return replaceWith(next);
}

bool Archives::mountExtra(const std::string& path) {
    int flags=O_RDONLY;
#ifdef _WIN32
    flags|=O_BINARY;
#endif
    const int fd=::open(path.c_str(),flags);
    if(fd<0) return false;
    if(!indexArchive(fd,path)){::close(fd);return false;}
    fds.push_back(fd);
    return true;
}

bool Archives::indexArchive(int fd, const std::string& label) {
#ifdef _WIN32
    const auto length = _filelengthi64(fd);
#elif defined(__ANDROID__)
    const auto length = lseek64(fd, 0, SEEK_END);
    if (length < 0 || lseek64(fd, 0, SEEK_SET) != 0) return false;
#else
    struct stat st{};
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) return false;
    const auto length = st.st_size;
#endif
    if (length < 37) return false;
    const uint64_t size = (uint64_t)length;
    // The largest stock directory has 21,257 records in ~2 MiB. Bound both
    // record count and aggregate name storage before allocating an index.
    constexpr uint64_t maxDirectory = 32u << 20;
    const uint64_t limit = std::min(size, maxDirectory);
    std::vector<uint8_t> buf(1 << 16);
    size_t used = 0, end = 0;
    uint64_t pos = 0;
    auto take = [&](void* dst, size_t len) {
        if (len > limit - pos) return false;
        while (len) {
            if (used == end) {
                end = (size_t)std::min<uint64_t>(buf.size(), limit - pos);
                if (!preadAll(fd, buf.data(), end, pos)) return false;
                used = 0;
            }
            size_t k = std::min(len, end - used);
            memcpy(dst, buf.data() + used, k);
            dst = (uint8_t*)dst + k;
            pos += k; used += k; len -= k;
        }
        return true;
    };
    uint32_t cnt = 0;
    if (!take(&cnt, 4) || !cnt || cnt > 262144 || 8 + 29ull * cnt > limit) return false;
    struct Record { uint32_t us, cs; uint64_t off, ft; };
    static_assert(sizeof(Record) == 24, "archive header layout");
    std::vector<std::pair<std::string, Record>> entries;
    entries.reserve(cnt);
    for (uint32_t i = 0; i < cnt; ++i) {
        uint32_t l;
        if (!take(&l, 4) || !l || l > 4096) return false;
        std::string name(l, '\0');
        Record rec;
        if (!take(&name[0], l) || name.find('\0') != std::string::npos ||
            !take(&rec, sizeof(rec))) return false;
        entries.emplace_back(lower(std::move(name)), rec);
    }
    // One absolute data offset follows the complete directory. Entry offsets
    // are relative to it. Validate with subtraction to avoid uint64_t wrap.
    uint32_t base;
    if (!take(&base, 4) || base != pos) return false;
    const uint64_t available = size - pos;
    for (const auto& entry : entries) {
        const auto& rec = entry.second;
        if (rec.off > available || (rec.cs ? rec.cs : rec.us) > available - rec.off) return false;
    }

    int fi = (int)bases.size();
    bases.push_back(base);
    for (const auto& entry : entries) {
        const auto& name = entry.first;
        const auto& rec = entry.second;
        if (!idx.emplace(name, Entry{fi, rec.us, rec.cs, rec.off}).second) continue;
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
    LOGI("archive %s: %u files", label.c_str(), cnt);
    return true;
}

bool Archives::has(const std::string& name) const { return idx.count(lower(name)) != 0; }

bool Archives::locate(const std::string& name, int& fd, uint64_t& offset, uint64_t& size) const {
    auto it = idx.find(lower(name));
    if (it == idx.end() || it->second.cs != 0) return false;
    const Entry& e = it->second;
    fd = fds[e.file]; offset = bases[e.file] + e.off; size = e.us;
    return true;
}

bool Archives::read(const std::string& name, std::vector<uint8_t>& out) const {
    auto it = idx.find(lower(name));
    if (it == idx.end()) return false;
    const Entry& e = it->second;
    // Bound a single in-memory request, including forged decompressed sizes.
    // locate() still permits streaming larger uncompressed media.
    if ((uint64_t)e.us + e.cs > (512u << 20)) return false;
    uint64_t at = bases[e.file] + e.off;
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
    uint8_t empty;
    z.next_out = e.us ? out.data() : &empty;
    z.avail_out = e.us ? e.us : 1;
    int r = inflate(&z, Z_FINISH);
    inflateEnd(&z);
    return r == Z_STREAM_END && z.total_out == e.us;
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
