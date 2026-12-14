#include "oldoffice.h"

#include <cmath>
#include <cstring>
#include <map>
#include <set>

#include "cfb.h"
#include "util.h"

namespace oldoffice {

using namespace cfb;

namespace {

std::string cp1252(const std::string& s) { return util::to_utf8(s, "windows-1252"); }

std::string utf16(const std::string& d, size_t off, size_t nchars) {
    std::wstring w;
    for (size_t i = 0; i < nchars && off + 2 * i + 2 <= d.size(); i++) w += wchar_t(u16(d, off + 2 * i));
    return util::narrow(w);
}

// toglie i caratteri di controllo, normalizza gli a capo, comprime le righe vuote
std::string tidy(const std::string& s) {
    std::string o;
    int blank = 0;
    for (char c : s) {
        unsigned char u = (unsigned char)c;
        if (c == '\r' || c == '\v' || c == '\f') c = '\n';
        else if (u < 0x20 && c != '\t' && c != '\n') continue;
        if (c == '\n') {
            while (!o.empty() && (o.back() == ' ' || o.back() == '\t')) o.pop_back();
            if (++blank > 2) continue;
        } else blank = 0;
        o += c;
    }
    return util::trim(o);
}

std::string fmt_num(double v) {
    if (std::isnan(v) || std::isinf(v)) return "";
    char b[64];
    if (v == std::floor(v) && std::fabs(v) < 1e15) snprintf(b, sizeof b, "%.0f", v);
    else snprintf(b, sizeof b, "%.15g", v);
    return b;
}

// ---------------------------------------------------------------- Word 97-2003
// Il testo è descritto dalla "piece table" (CLX) nel flusso 0Table/1Table; ogni pezzo è in cp1252 compresso
// o in UTF-16. I campi (0x13 codice 0x14 risultato 0x15) tengono solo il risultato.
std::string doc_text(const Cfb& f, const std::map<std::string, uint32_t>& root) {
    std::string wd = f.stream(root.at("worddocument"));
    if (wd.size() < 0x200 || u16(wd, 0) != 0xA5EC) {
        // Word 6/95: testo continuo tra fcMin e fcMac
        if (wd.size() >= 0x20 && (u16(wd, 0) == 0xA5DC || u16(wd, 0) == 0xA5EC)) {
            uint32_t a = u32(wd, 0x18), b = u32(wd, 0x1C);
            if (a < b && b <= wd.size()) return cp1252(wd.substr(a, b - a));
        }
        throw std::runtime_error("documento Word non riconosciuto");
    }
    uint16_t flags = u16(wd, 0x0A);
    if (flags & 0x0100) throw std::runtime_error("documento Word protetto da password");
    size_t pos = 0x20;
    uint16_t csw = u16(wd, pos);
    pos += 2 + size_t(csw) * 2;
    uint16_t cslw = u16(wd, pos);
    pos += 2 + size_t(cslw) * 4;
    uint16_t cb = u16(wd, pos);
    pos += 2;
    if (cb < 34) throw std::runtime_error("documento Word danneggiato (FIB)");
    uint32_t fcClx = u32(wd, pos + 33 * 8), lcbClx = u32(wd, pos + 33 * 8 + 4);
    std::string tname = (flags & 0x0200) ? "1table" : "0table";
    auto it = root.find(tname);
    if (it == root.end()) throw std::runtime_error("documento Word senza tabella " + tname);
    std::string tb = f.stream(it->second);
    if (size_t(fcClx) + lcbClx > tb.size() || lcbClx == 0) throw std::runtime_error("documento Word danneggiato (CLX)");
    // salta i Prc (0x01) fino al Pcdt (0x02)
    size_t p = fcClx, end = size_t(fcClx) + lcbClx;
    while (p < end && (uint8_t)tb[p] == 0x01) p += 3 + u16(tb, p + 1);
    if (p >= end || (uint8_t)tb[p] != 0x02) throw std::runtime_error("documento Word danneggiato (piece table)");
    uint32_t lcb = u32(tb, p + 1);
    size_t plc = p + 5;
    if (lcb < 4 || plc + lcb > tb.size()) throw std::runtime_error("documento Word danneggiato (piece table)");
    size_t n = (lcb - 4) / 12;
    std::string raw;
    for (size_t i = 0; i < n; i++) {
        uint32_t cp0 = u32(tb, plc + 4 * i), cp1 = u32(tb, plc + 4 * (i + 1));
        if (cp1 <= cp0) continue;
        size_t len = cp1 - cp0;
        uint32_t fc = u32(tb, plc + 4 * (n + 1) + 8 * i + 2);
        if (fc & 0x40000000) {
            size_t o = (fc & 0x3FFFFFFF) / 2;
            if (o < wd.size()) raw += cp1252(wd.substr(o, std::min(len, wd.size() - o)));
        } else {
            raw += utf16(wd, fc, len);
        }
    }
    // campi: 0x13 istruzioni 0x14 risultato 0x15 (annidabili); celle 0x07 -> tabulazione
    std::string out;
    std::vector<bool> in_code;
    for (char c : raw) {
        if (c == 0x13) { in_code.push_back(true); continue; }
        if (c == 0x14) { if (!in_code.empty()) in_code.back() = false; continue; }
        if (c == 0x15) { if (!in_code.empty()) in_code.pop_back(); continue; }
        bool skip = false;
        for (bool b : in_code) skip = skip || b;
        if (skip) continue;
        if (c == 0x07) {
            // fine cella = tabulazione; due marcatori di fila (fine cella + fine riga) = a capo
            if (!out.empty() && out.back() == '\t') out.back() = '\n';
            else out += '\t';
            continue;
        }
        out += c;
    }
    return tidy(out);
}

// ---------------------------------------------------------------- Excel 97-2003 (BIFF8, anche BIFF5)
struct Rec { uint16_t type; std::string data; size_t pos; };

std::vector<Rec> records(const std::string& s) {
    std::vector<Rec> out;
    size_t p = 0;
    while (p + 4 <= s.size()) {
        uint16_t t = u16(s, p), l = u16(s, p + 2);
        if (p + 4 + l > s.size()) break;
        out.push_back({t, s.substr(p + 4, l), p});
        p += 4 + l;
    }
    return out;
}

// Lettore di una stringa Unicode Excel che può continuare nei record CONTINUE successivi
struct Reader {
    std::vector<const std::string*> parts;
    size_t pi = 0, pos = 0;
    bool eof() const { return pi >= parts.size(); }
    void norm() { while (pi < parts.size() && pos >= parts[pi]->size()) { pi++; pos = 0; } }
    uint8_t byte() { norm(); if (eof()) throw std::runtime_error("fine dati"); return (uint8_t)(*parts[pi])[pos++]; }
    uint16_t w16() { uint16_t a = byte(); return uint16_t(a | byte() << 8); }
    uint32_t w32() { uint32_t a = w16(); return a | uint32_t(w16()) << 16; }
    void skip(size_t n) { while (n--) byte(); }
    std::string ustr(bool biff8) {
        uint16_t cch = w16();
        if (!biff8) { std::string s; for (int i = 0; i < cch; i++) s += char(byte()); return cp1252(s); }
        uint8_t fl = byte();
        uint16_t runs = (fl & 0x08) ? w16() : 0;
        uint32_t ext = (fl & 0x04) ? w32() : 0;
        bool hi = fl & 0x01;
        std::wstring w;
        for (uint16_t i = 0; i < cch; i++) {
            if (pos >= parts[pi]->size()) {  // la stringa continua nel CONTINUE successivo con un nuovo byte di opzioni
                pi++; pos = 0;
                if (eof()) break;
                hi = byte() & 0x01;
            }
            w += hi ? wchar_t(w16()) : wchar_t(byte());
        }
        skip(size_t(runs) * 4 + ext);
        return util::narrow(w);
    }
};

double rk_value(uint32_t rk) {
    double v;
    if (rk & 0x02) v = double(int32_t(rk) >> 2);
    else {
        uint64_t b = uint64_t(rk & 0xFFFFFFFC) << 32;
        std::memcpy(&v, &b, 8);
    }
    return (rk & 0x01) ? v / 100 : v;
}

std::string xls_text(const Cfb& f, const std::map<std::string, uint32_t>& root) {
    auto it = root.find("workbook");
    if (it == root.end()) it = root.find("book");
    std::string wb = f.stream(it->second);
    auto recs = records(wb);
    if (recs.empty() || recs[0].type != 0x0809) throw std::runtime_error("cartella Excel non riconosciuta");
    bool biff8 = u16(recs[0].data, 0) == 0x0600;
    std::vector<std::string> sst;
    std::map<size_t, std::string> sheet_at;  // posizione del BOF -> nome del foglio
    struct Sheet { std::string name; std::map<uint32_t, std::map<uint32_t, std::string>> cells; };
    std::vector<Sheet> sheets;
    Sheet* cur = nullptr;
    std::pair<uint32_t, uint32_t> pending_str{0, 0};
    bool want_str = false;
    for (size_t i = 0; i < recs.size(); i++) {
        const Rec& r = recs[i];
        const std::string& d = r.data;
        auto set = [&](uint16_t row, uint16_t col, const std::string& v) { if (cur && !v.empty()) cur->cells[row][col] = v; };
        switch (r.type) {
        case 0x002F: throw std::runtime_error("cartella Excel protetta da password");
        case 0x0085: {  // BOUNDSHEET
            // nome: lunghezza di 1 byte (ShortXLUnicodeString)
            if (d.size() < 8) break;
            uint8_t l = (uint8_t)d[6];
            if (!biff8) sheet_at[u32(d, 0)] = cp1252(d.substr(7, l));
            else if ((uint8_t)d[7] & 0x01) sheet_at[u32(d, 0)] = utf16(d, 8, l);
            else sheet_at[u32(d, 0)] = cp1252(d.substr(8, l));
            break;
        }
        case 0x0809: {  // BOF
            uint16_t dt = u16(d, 2);
            auto sa = sheet_at.find(r.pos);
            if (dt == 0x0010 || sa != sheet_at.end()) {
                sheets.push_back({sa != sheet_at.end() ? sa->second : "Foglio " + std::to_string(sheets.size() + 1), {}});
                cur = &sheets.back();
            } else cur = nullptr;
            break;
        }
        case 0x000A: cur = nullptr; break;  // EOF
        case 0x00FC: {  // SST + CONTINUE
            Reader rd;
            rd.parts.push_back(&d);
            for (size_t j = i + 1; j < recs.size() && recs[j].type == 0x003C; j++) rd.parts.push_back(&recs[j].data);
            rd.pos = 8;
            uint32_t n = u32(d, 4);
            try {
                for (uint32_t k = 0; k < n && !rd.eof(); k++) sst.push_back(rd.ustr(true));
            } catch (...) {}
            break;
        }
        case 0x00FD: {  // LABELSST
            uint32_t k = u32(d, 6);
            if (k < sst.size()) set(u16(d, 0), u16(d, 2), sst[k]);
            break;
        }
        case 0x0204: case 0x00D6: {  // LABEL, RSTRING
            Reader rd;
            rd.parts = {&d};
            rd.pos = 6;
            try { set(u16(d, 0), u16(d, 2), rd.ustr(biff8)); } catch (...) {}
            break;
        }
        case 0x0203: {  // NUMBER
            double v;
            if (d.size() >= 14) { std::memcpy(&v, d.data() + 6, 8); set(u16(d, 0), u16(d, 2), fmt_num(v)); }
            break;
        }
        case 0x027E: set(u16(d, 0), u16(d, 2), fmt_num(rk_value(u32(d, 6)))); break;  // RK
        case 0x00BD: {  // MULRK
            if (d.size() < 12) break;
            uint16_t row = u16(d, 0), col = u16(d, 2);
            for (size_t o = 4; o + 6 <= d.size() - 2; o += 6) set(row, col++, fmt_num(rk_value(u32(d, o + 2))));
            break;
        }
        case 0x0006: {  // FORMULA: valore calcolato
            if (d.size() < 14) break;
            if (u16(d, 12) == 0xFFFF) {
                uint8_t t = (uint8_t)d[6];
                if (t == 0) { pending_str = {u16(d, 0), u16(d, 2)}; want_str = true; }
                else if (t == 1) set(u16(d, 0), u16(d, 2), d[8] ? "VERO" : "FALSO");
            } else {
                double v;
                std::memcpy(&v, d.data() + 6, 8);
                set(u16(d, 0), u16(d, 2), fmt_num(v));
            }
            break;
        }
        case 0x0207: {  // STRING (risultato di formula)
            if (!want_str) break;
            want_str = false;
            Reader rd;
            rd.parts = {&d};
            try { set(uint16_t(pending_str.first), uint16_t(pending_str.second), rd.ustr(biff8)); } catch (...) {}
            break;
        }
        }
    }
    std::string out;
    for (auto& sh : sheets) {
        if (sh.cells.empty()) continue;
        out += "== " + sh.name + " ==\n";
        for (auto& [row, cols] : sh.cells) {
            std::string line;
            uint32_t c0 = 0;
            for (auto& [col, v] : cols) {
                line.append(col > c0 ? std::min<uint32_t>(col - c0, 20) : 0, '\t');
                c0 = col;
                line += v;
            }
            out += line + "\n";
        }
        out += "\n";
    }
    return tidy(out);
}

// ---------------------------------------------------------------- PowerPoint 97-2003
// Il flusso è un albero di record: si raccolgono TextCharsAtom (UTF-16) e TextBytesAtom (8 bit),
// saltando gli schemi (master) con il loro testo segnaposto.
void ppt_walk(const std::string& s, size_t p, size_t end, std::vector<std::string>& out, std::set<std::string>& seen, int depth) {
    while (p + 8 <= end && depth < 64) {
        uint16_t vi = u16(s, p), type = u16(s, p + 2);
        uint32_t len = u32(s, p + 4);
        size_t body = p + 8, next = body + len;
        if (next > end || next < body) break;
        if ((vi & 0x0F) == 0x0F) {
            if (type != 0x03F8 && type != 0x0FC9)  // MainMaster, Handout
                ppt_walk(s, body, next, out, seen, depth + 1);
        } else if (type == 0x0FA0 || type == 0x0FA8) {
            std::string t = type == 0x0FA0 ? utf16(s, body, len / 2) : cp1252(s.substr(body, len));
            t = tidy(t);
            if (t.size() > 1 && seen.insert(t).second) out.push_back(t);  // "*" = numero di pagina
        }
        p = next;
    }
}

std::string ppt_text(const Cfb& f, const std::map<std::string, uint32_t>& root) {
    if (root.count("encryptedsummary")) throw std::runtime_error("presentazione PowerPoint protetta da password");
    std::string s = f.stream(root.at("powerpoint document"));
    std::vector<std::string> parts;
    std::set<std::string> seen;
    ppt_walk(s, 0, s.size(), parts, seen, 0);
    std::string out;
    for (auto& t : parts) out += t + "\n\n";
    return tidy(out);
}

}  // namespace

std::string detect(const std::string& data) {
    if (!is_ole(data)) return "";
    try {
        Cfb f(data);
        auto root = f.children(0);
        if (root.count("worddocument")) return "doc";
        if (root.count("workbook") || root.count("book")) return "xls";
        if (root.count("powerpoint document")) return "ppt";
    } catch (...) {}
    return "";
}

std::string extract(const std::string& data, const std::string& kind) {
    Cfb f(data);
    auto root = f.children(0);
    if (kind == "doc") return doc_text(f, root);
    if (kind == "xls") return xls_text(f, root);
    if (kind == "ppt") return ppt_text(f, root);
    throw std::runtime_error("formato OLE non riconosciuto");
}

}  // namespace oldoffice
