// HR Redux Mobile — чтение оригинальных архивов игры pc_arch_*.bin. Автор: dimobox
#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Archives {
public:
    Archives() = default;
    ~Archives();
    Archives(const Archives&) = delete;
    Archives& operator=(const Archives&) = delete;
    // открывает все pc_arch_*.bin в папке; возвращает число архивов
    int open(const std::string& dir);
    bool mountExtra(const std::string& path);
    // Takes ownership of every fd, in filename order. On failure closes the entire
    // batch and returns 0 without replacing the current archive set.
    int openFds(std::vector<int> descriptors);
    bool has(const std::string& name) const;
    bool read(const std::string& name, std::vector<uint8_t>& out) const;
    // поиск по имени файла без пути и расширения (например "concrete_1_d" + ".dds")
    std::string findByBase(const std::string& base, const char* ext) const;
    // в Redux у имён материалов вырезано первое "_d": lukasmgwall_03_d -> текстура lukas_dmgwall_03_d
    std::string resolveMesh(const std::string& path) const;
    std::string findTexture(const std::string& name) const;
    size_t count() const { return idx.size(); }
    std::vector<std::string> list(const char* prefix, const char* ext) const;
    // несжатый файл: дескриптор архива и смещение данных (ролики читаются потоком, без загрузки целиком)
    bool locate(const std::string& name, int& fd, uint64_t& offset, uint64_t& size) const;

private:
    bool indexArchive(int fd, const std::string& label);
    int replaceWith(Archives& next);
    struct Entry { int file; uint32_t us, cs; uint64_t off; };
    std::vector<int> fds;
    std::vector<uint64_t> bases;
    std::unordered_map<std::string, Entry> idx;
    std::unordered_map<std::string, std::string> byBase;  // "name.ext" -> full path
    std::unordered_set<std::string> ambiguousMeshes;
    std::unordered_map<std::string, std::string> mangled; // имя без первого "_d" -> путь .dds
};

std::string lower(std::string s);
