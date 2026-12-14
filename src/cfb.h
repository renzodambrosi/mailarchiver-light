// Lettore di file OLE "Compound File Binary" (Outlook .msg, Word .doc, Excel .xls, PowerPoint .ppt)
#pragma once
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include "util.h"

namespace cfb {

inline bool is_ole(const std::string& d) { return d.size() >= 512 && d.compare(0, 8, "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1") == 0; }

inline uint16_t u16(const std::string& d, size_t o) { return o + 2 <= d.size() ? uint16_t((uint8_t)d[o] | (uint8_t)d[o + 1] << 8) : 0; }
inline uint32_t u32(const std::string& d, size_t o) {
    return o + 4 <= d.size() ? uint32_t((uint8_t)d[o]) | uint32_t((uint8_t)d[o + 1]) << 8 | uint32_t((uint8_t)d[o + 2]) << 16 |
                                   uint32_t((uint8_t)d[o + 3]) << 24
                             : 0;
}
inline uint64_t u64(const std::string& d, size_t o) { return uint64_t(u32(d, o)) | uint64_t(u32(d, o + 4)) << 32; }

inline const uint32_t ENDOFCHAIN = 0xFFFFFFFE, FREESECT = 0xFFFFFFFF, NOSTREAM = 0xFFFFFFFF;

// ---------------------------------------------------------------- Compound File Binary
struct Entry {
    std::string name;
    int type = 0;  // 1 storage, 2 stream, 5 root
    uint32_t left = NOSTREAM, right = NOSTREAM, child = NOSTREAM, start = 0;
    uint64_t size = 0;
};

class Cfb {
public:
    explicit Cfb(const std::string& d) : d_(d) {
        if (d.size() < 512 || u64(d, 0) != 0xE11AB1A1E011CFD0ULL) throw std::runtime_error("non è un file OLE (Compound File)");
        shift_ = u16(d, 0x1E);
        mshift_ = u16(d, 0x20);
        if (shift_ < 7 || shift_ > 16 || mshift_ > shift_) throw std::runtime_error("file OLE danneggiato");
        ssize_ = size_t(1) << shift_;
        cutoff_ = u32(d, 0x38);
        // DIFAT -> settori della FAT
        std::vector<uint32_t> fat_sectors;
        for (int i = 0; i < 109; i++) {
            uint32_t s = u32(d, 0x4C + 4 * i);
            if (s != FREESECT && s != ENDOFCHAIN) fat_sectors.push_back(s);
        }
        uint32_t dif = u32(d, 0x44);
        for (int guard = 0; dif != ENDOFCHAIN && dif != FREESECT && guard < 100000; guard++) {
            size_t off = sec_off(dif);
            for (size_t i = 0; i + 1 < ssize_ / 4; i++) {
                uint32_t s = u32(d, off + 4 * i);
                if (s != FREESECT && s != ENDOFCHAIN) fat_sectors.push_back(s);
            }
            dif = u32(d, off + ssize_ - 4);
        }
        for (uint32_t s : fat_sectors) {
            size_t off = sec_off(s);
            for (size_t i = 0; i < ssize_ / 4; i++) fat_.push_back(u32(d, off + 4 * i));
        }
        // directory
        std::string dir = chain(u32(d, 0x30), 0, false);
        for (size_t o = 0; o + 128 <= dir.size(); o += 128) {
            Entry e;
            uint16_t nl = u16(dir, o + 64);
            std::wstring w;
            for (size_t k = 0; k + 2 <= nl && k < 64; k += 2) {
                wchar_t c = wchar_t(u16(dir, o + k));
                if (c) w += c;
            }
            e.name = util::narrow(w);
            e.type = (uint8_t)dir[o + 66];
            e.left = u32(dir, o + 68);
            e.right = u32(dir, o + 72);
            e.child = u32(dir, o + 76);
            e.start = u32(dir, o + 116);
            e.size = u64(dir, o + 120);
            if (shift_ == 9) e.size &= 0xFFFFFFFF;
            entries_.push_back(e);
        }
        if (entries_.empty()) throw std::runtime_error("file OLE senza directory");
        // mini stream e mini FAT
        ministream_ = chain(entries_[0].start, entries_[0].size, false);
        std::string mf = chain(u32(d, 0x3C), 0, false);
        for (size_t o = 0; o + 4 <= mf.size(); o += 4) minifat_.push_back(u32(mf, o));
    }

    // figli diretti di una storage: nome -> indice
    std::map<std::string, uint32_t> children(uint32_t idx) const {
        std::map<std::string, uint32_t> out;
        if (idx >= entries_.size()) return out;
        std::vector<uint32_t> stack;
        if (entries_[idx].child != NOSTREAM) stack.push_back(entries_[idx].child);
        int guard = 0;
        while (!stack.empty() && guard++ < 100000) {
            uint32_t i = stack.back();
            stack.pop_back();
            if (i >= entries_.size()) continue;
            out[util::lower(entries_[i].name)] = i;
            if (entries_[i].left != NOSTREAM) stack.push_back(entries_[i].left);
            if (entries_[i].right != NOSTREAM) stack.push_back(entries_[i].right);
        }
        return out;
    }
    const Entry& entry(uint32_t i) const { return entries_.at(i); }
    std::string stream(uint32_t i) const {
        const Entry& e = entries_.at(i);
        if (e.size < cutoff_) return chain(e.start, e.size, true);
        return chain(e.start, e.size, false);
    }

private:
    const std::string& d_;
    unsigned shift_, mshift_;
    size_t ssize_;
    uint32_t cutoff_;
    std::vector<uint32_t> fat_, minifat_;
    std::vector<Entry> entries_;
    std::string ministream_;

    size_t sec_off(uint32_t s) const { return (size_t(s) + 1) << shift_; }

    std::string chain(uint32_t start, uint64_t size, bool mini) const {
        std::string out;
        uint32_t s = start;
        size_t unit = mini ? (size_t(1) << mshift_) : ssize_;
        const auto& tab = mini ? minifat_ : fat_;
        size_t guard = 0, limit = (mini ? ministream_.size() : d_.size()) / unit + 2;
        while (s != ENDOFCHAIN && s != FREESECT && guard++ < limit) {
            if (mini) {
                size_t off = size_t(s) * unit;
                if (off >= ministream_.size()) break;
                out.append(ministream_, off, unit);
            } else {
                size_t off = sec_off(s);
                if (off >= d_.size()) break;
                out.append(d_, off, std::min(unit, d_.size() - off));
            }
            if (s >= tab.size()) break;
            s = tab[s];
            if (size && out.size() >= size) break;
        }
        if (size && out.size() > size) out.resize(size_t(size));
        return out;
    }
};

}  // namespace cfb
