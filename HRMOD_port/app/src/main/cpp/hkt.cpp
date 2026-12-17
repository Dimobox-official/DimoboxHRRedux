// HR Redux Mobile — тег-файлы Havok. Автор: dimobox
// Формат: magic 1E0DB0CA CEFA11D0, затем теги-числа (varint, знак в младшем бите):
// 1 — версия, 2 — описание класса, 3/4 — объект, 7 — конец. Строки — таблица с обратными ссылками.
#include "hkt.h"
#include <cstring>
#include <stdexcept>

enum { T_VOID, T_BYTE, T_INT, T_REAL, T_VEC4, T_VEC8, T_VEC12, T_VEC16, T_OBJ, T_STRUCT, T_STR };
static const int ARRAY = 0x10, TUPLE = 0x20;

const HkNode* HkNode::get(const char* name) const {
    for (auto& m : mem) if (m.first == name) return &m.second;
    return nullptr;
}
int64_t HkNode::num(const char* name, int64_t def) const {
    const HkNode* v = get(name);
    if (!v) return def;
    if (v->kind == Int || v->kind == Ref) return v->i;
    if (v->kind == Real) return (int64_t)v->f;
    return def;
}
float HkNode::real(const char* name, float def) const {
    const HkNode* v = get(name);
    if (!v) return def;
    if (v->kind == Real) return v->f;
    if (v->kind == Int) return (float)v->i;
    return def;
}

int64_t HkTag::vint() {
    if (o >= n) throw std::runtime_error("eof");
    uint8_t b = d[o++];
    bool neg = b & 1;
    int64_t v = (b >> 1) & 0x3F;
    int sh = 6;
    while (b & 0x80) {
        if (o >= n) throw std::runtime_error("eof");
        b = d[o++];
        v |= (int64_t)(b & 0x7F) << sh; sh += 7;
    }
    return neg ? -v : v;
}

std::string HkTag::str() {
    int64_t l = vint();
    if (l <= 0) {
        if (-l >= (int64_t)strings.size()) throw std::runtime_error("bad string ref");
        return strings[-l];
    }
    if (o + l > n) throw std::runtime_error("eof");
    std::string s((const char*)d + o, l); o += l;
    strings.push_back(s);
    return s;
}

float HkTag::f32() {
    if (o + 4 > n) throw std::runtime_error("eof");
    float f; memcpy(&f, d + o, 4); o += 4;
    return f;
}

std::vector<HkTag::Member> HkTag::members(int ci) const {
    std::vector<Member> out;
    if (classes[ci].parent > 0) out = members(classes[ci].parent);
    out.insert(out.end(), classes[ci].members.begin(), classes[ci].members.end());
    return out;
}

int HkTag::cidx(const std::string& cn) const {
    for (int i = (int)classes.size() - 1; i > 0; i--) if (classes[i].name == cn) return i;
    throw std::runtime_error("no class " + cn);
}

void HkTag::fill(HkNode& obj, int ci) {
    auto mem = members(ci);
    size_t nb = (mem.size() + 7) / 8;
    if (o + nb > n) throw std::runtime_error("eof");
    std::vector<bool> pres(mem.size());
    for (size_t i = 0; i < mem.size(); i++) pres[i] = (d[o + i / 8] >> (i % 8)) & 1;
    o += nb;
    for (size_t i = 0; i < mem.size(); i++)
        if (pres[i]) obj.mem.emplace_back(mem[i].name, value(mem[i].type, mem[i].tup, mem[i].cls));
}

HkNode HkTag::value(int t, int tup, const std::string& cn) {
    if (t & ARRAY) return array(t & ~ARRAY, tup, cn, vint());
    if (t & TUPLE) return array(t & ~TUPLE, 0, cn, tup);
    HkNode r;
    switch (t & 0xF) {
        case T_BYTE: r.kind = HkNode::Int; if (o >= n) throw std::runtime_error("eof"); r.i = d[o++]; break;
        case T_INT: r.kind = HkNode::Int; r.i = vint(); break;
        case T_REAL: r.kind = HkNode::Real; r.f = f32(); break;
        case T_VEC4: case T_VEC8: case T_VEC12: case T_VEC16: {
            int k = ((t & 0xF) - 3) * 4;
            r.kind = HkNode::Floats; r.stride = k;
            for (int i = 0; i < k; i++) r.fl.push_back(f32());
            break;
        }
        case T_OBJ: r.kind = HkNode::Ref; r.i = vint(); break;
        case T_STRUCT: { r.kind = HkNode::Obj; r.s = cn; fill(r, cidx(cn)); break; }
        case T_STR: r.kind = HkNode::Str; r.s = str(); break;
        case T_VOID: break;
        default: throw std::runtime_error("bad type");
    }
    return r;
}

// элемент i из массива-столбца (для массивов структур, которые хранятся по столбцам)
static HkNode element(const HkNode& col, size_t i) {
    HkNode r;
    switch (col.kind) {
        case HkNode::Bytes: r.kind = HkNode::Int; r.i = i < col.bytes.size() ? col.bytes[i] : 0; break;
        case HkNode::Ints: r.kind = col.refList ? HkNode::Ref : HkNode::Int; r.i = i < col.ints.size() ? col.ints[i] : 0; break;
        case HkNode::Floats:
            if (col.stride == 1) { r.kind = HkNode::Real; r.f = i < col.fl.size() ? col.fl[i] : 0; }
            else { r.kind = HkNode::Floats; r.stride = col.stride; if ((i + 1) * col.stride <= col.fl.size()) r.fl.assign(col.fl.begin() + i * col.stride, col.fl.begin() + (i + 1) * col.stride); }
            break;
        case HkNode::List: if (i < col.list.size()) r = col.list[i]; break;
        default: break;
    }
    return r;
}

HkNode HkTag::array(int t, int tup, const std::string& cn, int64_t cnt) {
    if (cnt < 0 || cnt > 50000000) throw std::runtime_error("bad array size");
    HkNode r;
    int b = t & 0xF;
    if (t & TUPLE) {
        r.kind = HkNode::List;
        for (int64_t i = 0; i < cnt; i++) r.list.push_back(array(t & ~TUPLE, 0, cn, tup));
        return r;
    }
    switch (b) {
        case T_BYTE:
            if (o + cnt > n) throw std::runtime_error("eof");
            r.kind = HkNode::Bytes; r.bytes.assign(d + o, d + o + cnt); o += cnt; return r;
        case T_INT:
            r.kind = HkNode::Ints;
            if (version >= 4 && cnt) vint();   // ширина хранения
            r.ints.resize(cnt);
            for (auto& x : r.ints) x = vint();
            return r;
        case T_REAL:
            r.kind = HkNode::Floats; r.stride = 1; r.fl.resize(cnt);
            for (auto& x : r.fl) x = f32();
            return r;
        case T_VEC4: case T_VEC8: case T_VEC12: case T_VEC16: {
            int k = (b - 3) * 4;
            if (b == T_VEC4 && version >= 4 && cnt) k = (int)vint();
            r.kind = HkNode::Floats; r.stride = k > 0 ? k : 4;
            if (k == 0) { r.fl.assign(cnt * 4, 0.f); return r; }
            if (o + 4ull * cnt * k > n) throw std::runtime_error("eof");
            r.fl.resize(cnt * k);
            memcpy(r.fl.data(), d + o, 4ull * cnt * k); o += 4ull * cnt * k;
            return r;
        }
        case T_OBJ:
            r.kind = HkNode::Ints; r.refList = true; r.ints.resize(cnt);
            for (auto& x : r.ints) x = vint();
            return r;
        case T_STR:
            r.kind = HkNode::List;
            for (int64_t i = 0; i < cnt; i++) { HkNode s; s.kind = HkNode::Str; s.s = str(); r.list.push_back(std::move(s)); }
            return r;
        case T_STRUCT: {
            int ci = cidx(cn);
            auto mem = members(ci);
            size_t nb = (mem.size() + 7) / 8;
            if (o + nb > n) throw std::runtime_error("eof");
            std::vector<bool> pres(mem.size());
            for (size_t i = 0; i < mem.size(); i++) pres[i] = (d[o + i / 8] >> (i % 8)) & 1;
            o += nb;
            r.kind = HkNode::List;
            r.list.resize(cnt);
            for (auto& x : r.list) { x.kind = HkNode::Obj; x.s = cn; }
            for (size_t m = 0; m < mem.size(); m++) {
                if (!pres[m]) continue;
                const Member& mm = mem[m];
                if (mm.type & ARRAY) {
                    for (int64_t i = 0; i < cnt; i++) r.list[i].mem.emplace_back(mm.name, value(mm.type, mm.tup, mm.cls));
                } else {
                    HkNode col = array(mm.type, mm.tup, mm.cls, cnt);
                    for (int64_t i = 0; i < cnt; i++) r.list[i].mem.emplace_back(mm.name, element(col, i));
                }
            }
            return r;
        }
        case T_VOID:
            r.kind = HkNode::List; r.list.resize(cnt); return r;
    }
    throw std::runtime_error("bad array type");
}

bool HkTag::parse(const std::vector<uint8_t>& data) {
    static const uint8_t magic[8] = {0x1E, 0x0D, 0xB0, 0xCA, 0xCE, 0xFA, 0x11, 0xD0};
    if (data.size() < 8 || memcmp(data.data(), magic, 8) != 0) { error = "not a tagfile"; return false; }
    d = data.data(); n = data.size(); o = 8;
    strings = {"", ""};
    classes.clear(); classes.push_back({});
    objs.clear(); objs.emplace_back(nullptr);
    try {
        while (o < n) {
            int64_t tag = vint();
            if (tag == 1) { version = (int)vint(); if (version >= 3) str(); }
            else if (tag == 2) {
                Class c; c.name = str(); vint(); c.parent = (int)vint();
                int64_t nm = vint();
                for (int64_t i = 0; i < nm; i++) {
                    Member m; m.name = str(); m.type = (int)vint();
                    m.tup = (m.type & TUPLE) ? (int)vint() : 0;
                    if ((m.type & 0xF) == T_OBJ || (m.type & 0xF) == T_STRUCT) m.cls = str();
                    c.members.push_back(m);
                }
                classes.push_back(std::move(c));
            } else if (tag == 3 || tag == 4) {
                int ci = (int)vint();
                if (ci <= 0 || ci >= (int)classes.size()) throw std::runtime_error("bad class index");
                objs.emplace_back(new HkNode());
                HkNode& ob = *objs.back();
                ob.kind = HkNode::Obj; ob.s = classes[ci].name;
                fill(ob, ci);
            } else if (tag == 5) { vint(); break; }
            else if (tag == 6 || tag == 7) break;
            else throw std::runtime_error("bad tag");
        }
    } catch (std::exception& e) {
        error = e.what();
        return objs.size() > 1;
    }
    return true;
}

std::vector<const HkNode*> HkTag::find(const char* cls) const {
    std::vector<const HkNode*> r;
    for (size_t i = 1; i < objs.size(); i++) if (objs[i] && objs[i]->s == cls) r.push_back(objs[i].get());
    return r;
}
