#include <mutex>
#ifndef _WIN32
#include "config.h"
#include <iconv.h>
#include <codecvt>
#include <sys/wait.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <poll.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif
#include "platform.h"
#include "util.h"

#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <fstream>
#include <map>
#include <random>
#include <thread>

#include "miniz.h"

namespace util {

// ============================================================ stringhe
std::string lower(std::string_view s) {
    std::string r(s);
    for (auto& c : r) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return r;
}

std::string trim(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && (unsigned char)s[a] <= ' ') a++;
    while (b > a && (unsigned char)s[b - 1] <= ' ') b--;
    return std::string(s.substr(a, b - a));
}

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = char(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = char(y - 'A' + 'a');
        if (x != y) return false;
    }
    return true;
}

bool istarts(std::string_view s, std::string_view p) { return s.size() >= p.size() && iequals(s.substr(0, p.size()), p); }
bool iends(std::string_view s, std::string_view p) { return s.size() >= p.size() && iequals(s.substr(s.size() - p.size()), p); }

std::vector<std::string> split(std::string_view s, char sep) {
    std::vector<std::string> out;
    size_t start = 0;
    for (size_t i = 0; i <= s.size(); i++) {
        if (i == s.size() || s[i] == sep) {
            out.emplace_back(s.substr(start, i - start));
            start = i + 1;
        }
    }
    return out;
}

std::string replace_all(std::string s, std::string_view from, std::string_view to) {
    if (from.empty()) return s;
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}

std::string join(const std::vector<std::string>& v, std::string_view sep) {
    std::string r;
    for (size_t i = 0; i < v.size(); i++) {
        if (i) r += sep;
        r += v[i];
    }
    return r;
}

std::string collapse_ws(std::string_view s) {
    std::string r;
    bool sp = false;
    for (char c : s) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            sp = true;
        } else {
            if (sp && !r.empty()) r += ' ';
            sp = false;
            r += c;
        }
    }
    return r;
}

bool valid_utf8(std::string_view s) {
    size_t i = 0, n = s.size();
    while (i < n) {
        unsigned char c = s[i];
        if (c < 0x80) { i++; continue; }
        int len = (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        if (!len || i + len > n) return false;
        for (int k = 1; k < len; k++) if (((unsigned char)s[i + k] >> 6) != 2) return false;
        if (len == 2 && c < 0xC2) return false;
        i += len;
    }
    return true;
}

std::string sanitize_utf8(std::string_view s) {
    std::string r;
    r.reserve(s.size());
    size_t i = 0, n = s.size();
    while (i < n) {
        unsigned char c = s[i];
        if (c < 0x80) { r += char(c); i++; continue; }
        int len = (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        bool ok = len && i + len <= n && !(len == 2 && c < 0xC2);
        for (int k = 1; ok && k < len; k++) if (((unsigned char)s[i + k] >> 6) != 2) ok = false;
        if (ok) { r.append(s.substr(i, len)); i += len; }
        else { r += "\xEF\xBF\xBD"; i++; }
    }
    return r;
}

std::string truncate_utf8(const std::string& s, size_t max_bytes) {
    if (s.size() <= max_bytes) return s;
    size_t n = max_bytes;
    while (n > 0 && ((unsigned char)s[n] >> 6) == 2) n--;
    return s.substr(0, n);
}

std::string strip_nul(std::string s) {
    s.erase(std::remove(s.begin(), s.end(), '\0'), s.end());
    return s;
}

// ============================================================ codifiche
static const char* B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string b64_encode(std::string_view d) {
    std::string r;
    r.reserve((d.size() + 2) / 3 * 4);
    size_t i = 0;
    for (; i + 2 < d.size(); i += 3) {
        uint32_t v = (uint8_t)d[i] << 16 | (uint8_t)d[i + 1] << 8 | (uint8_t)d[i + 2];
        r += B64[v >> 18]; r += B64[(v >> 12) & 63]; r += B64[(v >> 6) & 63]; r += B64[v & 63];
    }
    if (i < d.size()) {
        uint32_t v = (uint8_t)d[i] << 16;
        if (i + 1 < d.size()) v |= (uint8_t)d[i + 1] << 8;
        r += B64[v >> 18]; r += B64[(v >> 12) & 63];
        r += i + 1 < d.size() ? B64[(v >> 6) & 63] : '=';
        r += '=';
    }
    return r;
}

std::string b64_decode(std::string_view d) {
    static int8_t T[256];
    static bool init = false;
    if (!init) {
        memset(T, -1, sizeof T);
        for (int i = 0; i < 64; i++) T[(uint8_t)B64[i]] = int8_t(i);
        T[(uint8_t)'-'] = 62; T[(uint8_t)'_'] = 63;  // base64url
        init = true;
    }
    std::string r;
    r.reserve(d.size() * 3 / 4);
    uint32_t v = 0; int bits = 0;
    for (char ch : d) {
        if (ch == '=') break;
        int8_t x = T[(uint8_t)ch];
        if (x < 0) continue;
        v = (v << 6) | uint32_t(x); bits += 6;
        if (bits >= 8) { bits -= 8; r += char((v >> bits) & 0xFF); }
    }
    return r;
}

static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::string qp_decode(std::string_view d, bool header) {
    std::string r;
    r.reserve(d.size());
    const size_t n = d.size();
    for (size_t i = 0; i < n; i++) {
        char c = d[i];
        if (header && c == '_') { r += ' '; continue; }
        if (c != '=') { r += c; continue; }
        // "=XX": byte esadecimale
        if (i + 2 < n && hexval(d[i + 1]) >= 0 && hexval(d[i + 2]) >= 0) {
            r += char(hexval(d[i + 1]) * 16 + hexval(d[i + 2]));
            i += 2;
            continue;
        }
        // "=" seguito da eventuali spazi e fine riga: a capo "morbido"
        size_t j = i + 1;
        while (j < n && (d[j] == ' ' || d[j] == '\t')) j++;
        if (j == n) { i = j; continue; }
        if (d[j] == '\n') { i = j; continue; }
        if (d[j] == '\r' && j + 1 < n && d[j + 1] == '\n') { i = j + 1; continue; }
        r += c;  // "=" non valido: lasciato com'è
    }
    return r;
}

std::string uu_decode(std::string_view d) {
    std::string r;
    for (auto& line : split(d, '\n')) {
        std::string l = line;
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (l.empty() || istarts(l, "begin ") || l == "end" || l == "`") continue;
        int n = (l[0] - 32) & 63;
        if (n == 0) continue;
        std::string out;
        for (size_t i = 1; i + 3 < l.size() + 1 && (int)out.size() < n; i += 4) {
            auto g = [&](size_t k) { return k < l.size() ? ((l[k] - 32) & 63) : 0; };
            int a = g(i), b = g(i + 1), c = g(i + 2), e = g(i + 3);
            out += char((a << 2) | (b >> 4));
            out += char(((b & 15) << 4) | (c >> 2));
            out += char(((c & 3) << 6) | e);
        }
        out.resize(std::min<size_t>(out.size(), n));
        r += out;
    }
    return r;
}

std::string hex(const unsigned char* p, size_t n) {
    static const char* H = "0123456789abcdef";
    std::string r(n * 2, '0');
    for (size_t i = 0; i < n; i++) { r[2 * i] = H[p[i] >> 4]; r[2 * i + 1] = H[p[i] & 15]; }
    return r;
}

std::string url_decode(std::string_view s) {
    std::string r;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size() && hexval(s[i + 1]) >= 0 && hexval(s[i + 2]) >= 0) {
            r += char(hexval(s[i + 1]) * 16 + hexval(s[i + 2]));
            i += 2;
        } else if (s[i] == '+') {
            r += ' ';
        } else {
            r += s[i];
        }
    }
    return r;
}

std::string url_encode(std::string_view s) {
    static const char* H = "0123456789ABCDEF";
    std::string r;
    for (unsigned char c : s) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') r += char(c);
        else { r += '%'; r += H[c >> 4]; r += H[c & 15]; }
    }
    return r;
}

// ============================================================ set di caratteri
#ifdef _WIN32
static UINT codepage_for(std::string cs) {
    cs = lower(trim(cs));
    if (cs.size() >= 2 && cs.front() == '"' && cs.back() == '"') cs = cs.substr(1, cs.size() - 2);
    static const std::map<std::string, UINT> M = {
        {"utf-8", 65001}, {"utf8", 65001}, {"us-ascii", 20127}, {"ascii", 20127},
        {"iso-8859-1", 28591}, {"latin1", 28591}, {"latin-1", 28591}, {"iso8859-1", 28591}, {"l1", 28591},
        {"iso-8859-2", 28592}, {"iso-8859-3", 28593}, {"iso-8859-4", 28594}, {"iso-8859-5", 28595},
        {"iso-8859-6", 28596}, {"iso-8859-7", 28597}, {"iso-8859-8", 28598}, {"iso-8859-8-i", 38598},
        {"iso-8859-9", 28599}, {"iso-8859-13", 28603}, {"iso-8859-15", 28605}, {"latin9", 28605},
        {"windows-1250", 1250}, {"windows-1251", 1251}, {"windows-1252", 1252}, {"windows-1253", 1253},
        {"windows-1254", 1254}, {"windows-1255", 1255}, {"windows-1256", 1256}, {"windows-1257", 1257},
        {"windows-1258", 1258}, {"cp1250", 1250}, {"cp1251", 1251}, {"cp1252", 1252}, {"cp850", 850},
        {"cp437", 437}, {"ibm850", 850}, {"ibm437", 437}, {"koi8-r", 20866}, {"koi8-u", 21866},
        {"shift_jis", 932}, {"shift-jis", 932}, {"sjis", 932}, {"x-sjis", 932}, {"windows-31j", 932},
        {"euc-jp", 51932}, {"iso-2022-jp", 50220}, {"gb2312", 936}, {"gbk", 936}, {"gb18030", 54936},
        {"cp936", 936}, {"big5", 950}, {"euc-kr", 949}, {"ks_c_5601-1987", 949}, {"iso-2022-kr", 50225},
        {"tis-620", 874}, {"windows-874", 874}, {"utf-7", 65000}, {"macintosh", 10000}, {"x-mac-roman", 10000},
    };
    auto it = M.find(cs);
    if (it != M.end()) return it->second;
    if (istarts(cs, "windows-")) return UINT(atoi(cs.c_str() + 8));
    if (istarts(cs, "cp")) return UINT(atoi(cs.c_str() + 2));
    return 0;
}

static std::string mb_to_utf8(std::string_view d, UINT cp, bool strict) {
    if (d.empty()) return {};
    DWORD flags = strict && cp != 65000 && cp != 50220 && cp != 50225 && cp < 57002 ? MB_ERR_INVALID_CHARS : 0;
    int n = MultiByteToWideChar(cp, flags, d.data(), (int)d.size(), nullptr, 0);
    if (n <= 0) return std::string();
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(cp, flags, d.data(), (int)d.size(), w.data(), n);
    return narrow(w);
}

std::string to_utf8(std::string_view d, std::string_view charset) {
    if (d.empty()) return {};
    UINT cp = codepage_for(std::string(charset));
    if (cp == 65001 || cp == 20127 || cp == 0) {
        if (valid_utf8(d)) return std::string(d);
        if (cp == 65001) {
            // utf-8 dichiarato ma non valido: spesso è windows-1252
            return mb_to_utf8(d, 1252, false);
        }
        return mb_to_utf8(d, 1252, false);
    }
    if (cp == 28591) cp = 1252;  // in pratica latin-1 è quasi sempre windows-1252
    std::string r = mb_to_utf8(d, cp, true);
    if (r.empty()) r = mb_to_utf8(d, cp, false);
    if (r.empty()) r = valid_utf8(d) ? std::string(d) : mb_to_utf8(d, 1252, false);
    return r;
}

#else
#include "charset_posix.inc"
#endif
// ============================================================ SHA-256
namespace {
struct Sha256 {
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    unsigned char buf[64];
    size_t blen = 0;
    uint64_t total = 0;
    static uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
    void block(const unsigned char* p) {
        static const uint32_t K[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
            0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
            0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
            0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
            0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
            0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
            0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
            0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        uint32_t w[64];
        for (int i = 0; i < 16; i++) w[i] = uint32_t(p[4 * i]) << 24 | uint32_t(p[4 * i + 1]) << 16 | uint32_t(p[4 * i + 2]) << 8 | p[4 * i + 3];
        for (int i = 16; i < 64; i++) {
            uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; i++) {
            uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            uint32_t ch = (e & f) ^ (~e & g);
            uint32_t t1 = hh + S1 + ch + K[i] + w[i];
            uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + mj;
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    void update(const unsigned char* p, size_t n) {
        total += n;
        if (blen) {
            size_t k = std::min(n, 64 - blen);
            memcpy(buf + blen, p, k); blen += k; p += k; n -= k;
            if (blen == 64) { block(buf); blen = 0; }
        }
        while (n >= 64) { block(p); p += 64; n -= 64; }
        if (n) { memcpy(buf, p, n); blen = n; }
    }
    std::string final_hex() {
        uint64_t bits = total * 8;
        unsigned char pad = 0x80;
        update(&pad, 1);
        unsigned char z = 0;
        while (blen != 56) update(&z, 1);
        unsigned char L[8];
        for (int i = 0; i < 8; i++) L[i] = (unsigned char)(bits >> (56 - 8 * i));
        update(L, 8);
        unsigned char out[32];
        for (int i = 0; i < 8; i++) { out[4 * i] = h[i] >> 24; out[4 * i + 1] = h[i] >> 16; out[4 * i + 2] = h[i] >> 8; out[4 * i + 3] = h[i]; }
        return hex(out, 32);
    }
};
}  // namespace

std::string sha256_hex(std::string_view d) {
    Sha256 s;
    s.update((const unsigned char*)d.data(), d.size());
    return s.final_hex();
}

// ============================================================ HTML
static void append_cp(std::string& r, uint32_t cp) {
    if (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) cp = 0xFFFD;
    if (cp < 0x80) r += char(cp);
    else if (cp < 0x800) { r += char(0xC0 | (cp >> 6)); r += char(0x80 | (cp & 63)); }
    else if (cp < 0x10000) { r += char(0xE0 | (cp >> 12)); r += char(0x80 | ((cp >> 6) & 63)); r += char(0x80 | (cp & 63)); }
    else { r += char(0xF0 | (cp >> 18)); r += char(0x80 | ((cp >> 12) & 63)); r += char(0x80 | ((cp >> 6) & 63)); r += char(0x80 | (cp & 63)); }
}

std::string decode_entities(std::string_view s) {
    static const std::map<std::string, uint32_t> E = {
        {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}, {"nbsp", 0xA0},
        {"agrave", 0xE0}, {"aacute", 0xE1}, {"egrave", 0xE8}, {"eacute", 0xE9}, {"igrave", 0xEC}, {"iacute", 0xED},
        {"ograve", 0xF2}, {"oacute", 0xF3}, {"ugrave", 0xF9}, {"uacute", 0xFA}, {"Agrave", 0xC0}, {"Egrave", 0xC8},
        {"Eacute", 0xC9}, {"Igrave", 0xCC}, {"Ograve", 0xD2}, {"Ugrave", 0xD9}, {"ccedil", 0xE7}, {"Ccedil", 0xC7},
        {"ntilde", 0xF1}, {"Ntilde", 0xD1}, {"auml", 0xE4}, {"ouml", 0xF6}, {"uuml", 0xFC}, {"Auml", 0xC4},
        {"Ouml", 0xD6}, {"Uuml", 0xDC}, {"szlig", 0xDF}, {"euro", 0x20AC}, {"copy", 0xA9}, {"reg", 0xAE},
        {"trade", 0x2122}, {"hellip", 0x2026}, {"mdash", 0x2014}, {"ndash", 0x2013}, {"laquo", 0xAB},
        {"raquo", 0xBB}, {"ldquo", 0x201C}, {"rdquo", 0x201D}, {"lsquo", 0x2018}, {"rsquo", 0x2019},
        {"bull", 0x2022}, {"middot", 0xB7}, {"deg", 0xB0}, {"acirc", 0xE2}, {"ecirc", 0xEA}, {"icirc", 0xEE},
        {"ocirc", 0xF4}, {"ucirc", 0xFB}, {"euml", 0xEB}, {"iuml", 0xEF}, {"shy", 0xAD}, {"zwnj", 0x200C},
        {"times", 0xD7}, {"pound", 0xA3}, {"sect", 0xA7}, {"para", 0xB6}, {"ordm", 0xBA}, {"ordf", 0xAA},
    };
    std::string r;
    r.reserve(s.size());
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] != '&') { r += s[i]; continue; }
        size_t semi = s.find(';', i + 1);
        if (semi == std::string_view::npos || semi - i > 12) { r += '&'; continue; }
        std::string_view name = s.substr(i + 1, semi - i - 1);
        if (!name.empty() && name[0] == '#') {
            uint32_t cp = 0;
            bool ok = name.size() > 1;
            if (ok && (name[1] == 'x' || name[1] == 'X')) {
                for (size_t k = 2; k < name.size(); k++) { int v = hexval(name[k]); if (v < 0) { ok = false; break; } cp = cp * 16 + v; }
            } else {
                for (size_t k = 1; k < name.size(); k++) { if (!isdigit((unsigned char)name[k])) { ok = false; break; } cp = cp * 10 + (name[k] - '0'); }
            }
            if (ok) { append_cp(r, cp); i = semi; continue; }
        } else {
            auto it = E.find(std::string(name));
            if (it != E.end()) { append_cp(r, it->second == 0xA0 ? ' ' : it->second); i = semi; continue; }
        }
        r += '&';
    }
    return r;
}

std::string html_to_text(std::string_view h) {
    std::string out;
    out.reserve(h.size() / 2);
    size_t i = 0, n = h.size();
    auto tagname = [&](size_t p, size_t e) {
        size_t a = p + 1;
        if (a < e && h[a] == '/') a++;
        size_t b = a;
        while (b < e && (isalnum((unsigned char)h[b]))) b++;
        return lower(h.substr(a, b - a));
    };
    while (i < n) {
        if (h[i] == '<') {
            if (h.compare(i, 4, "<!--") == 0) {
                size_t e = h.find("-->", i + 4);
                i = e == std::string_view::npos ? n : e + 3;
                continue;
            }
            size_t e = h.find('>', i);
            if (e == std::string_view::npos) break;
            std::string t = tagname(i, e);
            bool closing = i + 1 < n && h[i + 1] == '/';
            if (!closing && (t == "script" || t == "style" || t == "head" || t == "title")) {
                std::string endtag = "</" + t;
                size_t p = e;
                while (true) {
                    p = h.find("</", p);
                    if (p == std::string_view::npos) { p = n; break; }
                    if (istarts(h.substr(p), endtag)) break;
                    p += 2;
                }
                size_t ee = p < n ? h.find('>', p) : n;
                i = ee == std::string_view::npos ? n : ee + 1;
                continue;
            }
            static const char* blocks[] = {"br", "p", "div", "tr", "li", "h1", "h2", "h3", "h4", "h5", "h6", "table",
                                           "ul", "ol", "blockquote", "pre", "hr", "dt", "dd", "section", "article"};
            for (auto b : blocks) if (t == b) { out += '\n'; break; }
            if (t == "td" || t == "th") out += '\t';
            i = e + 1;
            continue;
        }
        size_t e = h.find('<', i);
        if (e == std::string_view::npos) e = n;
        out += decode_entities(h.substr(i, e - i));
        i = e;
    }
    // normalizzazione spazi
    std::string r;
    r.reserve(out.size());
    int nl = 0;
    bool sp = false;
    for (char c : out) {
        if (c == '\r') continue;
        if (c == '\n') { nl++; sp = false; continue; }
        if (c == ' ' || c == '\t' || c == '\f' || c == '\v') { sp = true; continue; }
        if (nl) { r += nl > 1 ? "\n\n" : "\n"; nl = 0; sp = false; }
        else if (sp && !r.empty()) r += ' ';
        sp = false;
        r += c;
    }
    return trim(r);
}

std::string html_escape(std::string_view s) {
    std::string r;
    r.reserve(s.size() + 16);
    for (char c : s) {
        switch (c) {
            case '&': r += "&amp;"; break;
            case '<': r += "&lt;"; break;
            case '>': r += "&gt;"; break;
            case '"': r += "&quot;"; break;
            case '\'': r += "&#39;"; break;
            default: r += c;
        }
    }
    return r;
}

// ============================================================ tempo
int64_t now() { return (int64_t)std::time(nullptr); }

int64_t days_from_civil(int64_t y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = unsigned(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + int64_t(doe) - 719468;
}

bool parse_rfc2822_date(std::string_view s0, int64_t& out) {
    std::string s = collapse_ws(s0);
    // togli commenti tra parentesi
    std::string t;
    int depth = 0;
    for (char c : s) {
        if (c == '(') depth++;
        else if (c == ')') { if (depth) depth--; }
        else if (!depth) t += c;
    }
    for (auto& c : t) if (c == ',') c = ' ';
    std::vector<std::string> tok;
    for (auto& x : split(collapse_ws(t), ' ')) if (!x.empty()) tok.push_back(x);
    static const char* MON[] = {"jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"};
    int day = -1, mon = -1, year = -1, hh = 0, mm = 0, ss = 0, tz = 0;
    bool havetime = false, havetz = false;
    for (auto& w : tok) {
        std::string lw = lower(w);
        if (mon < 0) {
            bool found = false;
            for (int k = 0; k < 12; k++) if (lw.compare(0, 3, MON[k]) == 0 && lw.size() <= 9 && isalpha((unsigned char)lw[0])) { mon = k + 1; found = true; break; }
            if (found) continue;
        }
        if (!havetime && w.find(':') != std::string::npos) {
            auto p = split(w, ':');
            if (p.size() >= 2) {
                hh = atoi(p[0].c_str()); mm = atoi(p[1].c_str()); ss = p.size() > 2 ? atoi(p[2].c_str()) : 0;
                havetime = true;
                continue;
            }
        }
        if ((w[0] == '+' || w[0] == '-') && w.size() >= 5 && isdigit((unsigned char)w[1])) {
            int v = atoi(w.c_str() + 1);
            tz = (v / 100) * 60 + v % 100;
            if (w[0] == '-') tz = -tz;
            havetz = true;
            continue;
        }
        if (isdigit((unsigned char)w[0])) {
            int v = atoi(w.c_str());
            if (day < 0 && v >= 1 && v <= 31 && w.size() <= 2) { day = v; continue; }
            if (year < 0) { year = v; if (w.size() <= 2) year += year < 50 ? 2000 : 1900; else if (w.size() == 3) year += 1900; continue; }
            continue;
        }
        if (!havetz) {
            static const std::map<std::string, int> Z = {{"ut", 0}, {"utc", 0}, {"gmt", 0}, {"z", 0}, {"est", -300},
                {"edt", -240}, {"cst", -360}, {"cdt", -300}, {"mst", -420}, {"mdt", -360}, {"pst", -480}, {"pdt", -420},
                {"cet", 60}, {"cest", 120}, {"met", 60}, {"mest", 120}, {"bst", 60}};
            auto it = Z.find(lw);
            if (it != Z.end()) { tz = it->second; havetz = true; }
        }
    }
    if (day < 0 || mon < 0 || year < 0 || year < 1970 || year > 2100) return false;
    if (hh > 24 || mm > 59 || ss > 61) return false;
    int64_t days = days_from_civil(year, unsigned(mon), unsigned(day));
    out = days * 86400 + hh * 3600 + mm * 60 + ss - int64_t(tz) * 60;
    return true;
}

std::string fmt_local(int64_t t, bool seconds) {
    time_t tt = (time_t)t;
    struct tm lt;
    if (localtime_s(&lt, &tt) != 0) return "";
    char b[32];
    strftime(b, sizeof b, seconds ? "%Y-%m-%d %H:%M:%S" : "%Y-%m-%d %H:%M", &lt);
    return b;
}

std::string fmt_iso_utc(int64_t t) {
    time_t tt = (time_t)t;
    struct tm g;
    if (gmtime_s(&g, &tt) != 0) return "";
    char b[32];
    strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%SZ", &g);
    return b;
}

int64_t local_midnight(int y, int m, int d) {
    struct tm lt = {};
    lt.tm_year = y - 1900; lt.tm_mon = m - 1; lt.tm_mday = d; lt.tm_isdst = -1;
    return (int64_t)mktime(&lt);
}

bool parse_iso(std::string_view s, int64_t& out) {
    std::string x = trim(s);
    int y, mo, d, h = 0, mi = 0, se = 0;
    if (x.size() < 10 || sscanf(x.c_str(), "%d-%d-%d", &y, &mo, &d) != 3) return false;
    if (x.size() == 10) { out = local_midnight(y, mo, d); return true; }
    size_t tpos = x.find_first_of("T ", 10);
    if (tpos == std::string::npos) return false;
    if (sscanf(x.c_str() + tpos + 1, "%d:%d:%d", &h, &mi, &se) < 2) return false;
    // fuso: Z, +hh:mm, -hh:mm oppure nessuno (ora locale)
    std::string rest = x.substr(tpos + 1);
    size_t z = rest.find_first_of("Z+-", 5);
    if (z == std::string::npos) {
        struct tm lt = {};
        lt.tm_year = y - 1900; lt.tm_mon = mo - 1; lt.tm_mday = d; lt.tm_hour = h; lt.tm_min = mi; lt.tm_sec = se; lt.tm_isdst = -1;
        out = (int64_t)mktime(&lt);
        return true;
    }
    int off = 0;
    if (rest[z] != 'Z') {
        int oh = 0, om = 0;
        sscanf(rest.c_str() + z + 1, "%d:%d", &oh, &om);
        off = (oh * 60 + om) * (rest[z] == '-' ? -1 : 1);
    }
    out = days_from_civil(y, unsigned(mo), unsigned(d)) * 86400 + h * 3600 + mi * 60 + se - off * 60;
    return true;
}

// ============================================================ file
#ifdef _WIN32
std::wstring widen(std::string_view s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

std::string narrow(std::wstring_view w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

fs::path u8path(const std::string& s) { return fs::path(widen(s)); }
std::string path_u8(const fs::path& p) { return narrow(p.wstring()); }

#else
std::wstring widen(std::string_view s) {
    try{return std::wstring_convert<std::codecvt_utf8_utf16<wchar_t>>{}.from_bytes(s.data(),s.data()+s.size());}
    catch(...){return {};}
}
std::string narrow(std::wstring_view s){
    try{return std::wstring_convert<std::codecvt_utf8_utf16<wchar_t>>{}.to_bytes(s.data(),s.data()+s.size());}
    catch(...){return {};}
}
fs::path u8path(const std::string& s){return fs::path(s);}
std::string path_u8(const fs::path& p){return p.string();}
#endif
bool read_file(const fs::path& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    f.seekg(0, std::ios::end);
    auto sz = f.tellg();
    if (sz < 0) return false;
    out.resize(size_t(sz));
    f.seekg(0);
    if (sz > 0) f.read(out.data(), sz);
    return bool(f) || f.eof();
}

bool write_file(const fs::path& p, std::string_view data) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(data.data(), (std::streamsize)data.size());
    return bool(f);
}

std::string safe_filename(std::string_view s, size_t max_len) {
    std::string r;
    for (unsigned char c : s) {
        if (c < 32 || strchr("<>:\"/\\|?*", c)) r += '_';
        else r += char(c);
    }
    r = trim(truncate_utf8(r, max_len));
    while (!r.empty() && (r.back() == '.' || r.back() == ' ')) r.pop_back();
    return r.empty() ? "file" : r;
}

// ============================================================ compressione
std::string deflate(std::string_view data, int level) {
    mz_ulong bound = mz_compressBound((mz_ulong)data.size());
    std::string out(bound, '\0');
    mz_ulong len = bound;
    if (mz_compress2((unsigned char*)out.data(), &len, (const unsigned char*)data.data(), (mz_ulong)data.size(), level) != MZ_OK)
        return {};
    out.resize(len);
    return out;
}

bool inflate(std::string_view data, std::string& out) {
    mz_stream s{};
    if (mz_inflateInit(&s) != MZ_OK) return false;
    s.next_in = (const unsigned char*)data.data();
    s.avail_in = (unsigned)data.size();
    out.clear();
    char buf[65536];
    int r;
    do {
        s.next_out = (unsigned char*)buf;
        s.avail_out = sizeof buf;
        r = mz_inflate(&s, MZ_NO_FLUSH);
        if (r != MZ_OK && r != MZ_STREAM_END) { mz_inflateEnd(&s); return false; }
        out.append(buf, sizeof buf - s.avail_out);
    } while (r != MZ_STREAM_END);
    mz_inflateEnd(&s);
    return true;
}

// ============================================================ Windows
#ifdef _WIN32
std::string dpapi_protect(std::string_view plain) {
    DATA_BLOB in{(DWORD)plain.size(), (BYTE*)plain.data()}, out{};
    if (!CryptProtectData(&in, L"MailArchiver", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return {};
    std::string r = b64_encode(std::string_view((char*)out.pbData, out.cbData));
    LocalFree(out.pbData);
    return r;
}

std::string dpapi_unprotect(std::string_view b64) {
    std::string bin = b64_decode(b64);
    DATA_BLOB in{(DWORD)bin.size(), (BYTE*)bin.data()}, out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return {};
    std::string r((char*)out.pbData, out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return r;
}

fs::path exe_dir() {
    wchar_t buf[32768];
    DWORD n = GetModuleFileNameW(nullptr, buf, 32768);
    return fs::path(std::wstring(buf, n)).parent_path();
}

static std::wstring quote_arg(const std::wstring& a) {
    if (!a.empty() && a.find_first_of(L" \t\"") == std::wstring::npos) return a;
    std::wstring r = L"\"";
    size_t bs = 0;
    for (wchar_t c : a) {
        if (c == L'\\') { bs++; continue; }
        if (c == L'"') { r.append(bs * 2 + 1, L'\\'); r += c; bs = 0; continue; }
        r.append(bs, L'\\'); bs = 0;
        r += c;
    }
    r.append(bs * 2, L'\\');
    r += L'"';
    return r;
}

int run_process(const std::vector<std::string>& args, std::string& out, int timeout_sec, size_t max_out, const fs::path& cwd,const std::function<bool()>& stop) {
    out.clear();
    if (args.empty()) return -1;
    std::wstring cmd;
    for (size_t i = 0; i < args.size(); i++) {
        if (i) cmd += L' ';
        cmd += quote_arg(widen(args[i]));
    }
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return -1;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = nul;
    si.hStdOutput = wr;
    // Tesseract reports decoder warnings on stderr. Do not index those as OCR.
    bool ocr = args.size()>=4 && args[2]=="stdout" && args[3]=="-l";
    HANDLE sink = ocr ? CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                     &sa, OPEN_EXISTING, 0, nullptr) : INVALID_HANDLE_VALUE;
    si.hStdError = sink == INVALID_HANDLE_VALUE ? wr : sink;
    PROCESS_INFORMATION pi{};
    std::wstring wcwd = cwd.empty() ? std::wstring() : cwd.wstring();
    BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS,
                             nullptr, wcwd.empty() ? nullptr : wcwd.c_str(), &si, &pi);
    CloseHandle(wr);
    if (sink != INVALID_HANDLE_VALUE) CloseHandle(sink);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) { CloseHandle(rd); return -1; }
    // job object: alla chiusura/timeout termina anche i sottoprocessi
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li);
        if (!AssignProcessToJobObject(job, pi.hProcess)) {
            CloseHandle(job);
            job = nullptr;
        }
    }
    // A concurrent helper may inherit a writer. Never wait for its EOF after
    // the requested process has exited. Drain only the bytes already available.
    auto drain = [&] {
        DWORD available = 0;
        if (!PeekNamedPipe(rd, nullptr, 0, nullptr, &available, nullptr) || !available) return false;
        char buf[16384];
        while (available) {
            DWORD n = 0;
            if (!ReadFile(rd, buf, std::min<DWORD>(sizeof buf,available), &n, nullptr) || !n) break;
            if (out.size()<max_out) out.append(buf,std::min<size_t>(n,max_out-out.size()));
            available-=n;
        }
        return true;
    };
    auto started=GetTickCount64();
    DWORD w;
    do {
        w=WaitForSingleObject(pi.hProcess,drain()?0:10);
    } while (w==WAIT_TIMEOUT && !(stop && stop()) &&
             (timeout_sec<=0 || GetTickCount64()-started<ULONGLONG(timeout_sec)*1000));
    int code;
    if (w == WAIT_TIMEOUT) {
        if (job) TerminateJobObject(job, 1); else TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 5000);
        code = -2;
    } else {
        DWORD c = 0;
        GetExitCodeProcess(pi.hProcess, &c);
        code = int(c);
    }
    if (job) CloseHandle(job);  // termina eventuali figli rimasti che tengono aperta la pipe
    drain();
    CloseHandle(rd);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code;
}

#else
#include "runtime_posix.inc"
#endif
int run_process(const std::vector<std::string>& args, std::string& out, int timeout_sec,
                size_t max_out,const fs::path& cwd) {
    return run_process(args,out,timeout_sec,max_out,cwd,{});
}
static auto process_id(){
#ifdef _WIN32
    return GetCurrentProcessId();
#else
    return getpid();
#endif
}
TempDir::TempDir(const fs::path& base) {
    static std::atomic<unsigned> ctr{0};
    std::random_device rd;
    for (int i = 0; i < 100; i++) {
        path = base / ("ma-" + std::to_string(process_id()) + "-" + std::to_string(ctr++) + "-" + std::to_string(rd() % 100000));
        std::error_code ec;
        if (fs::create_directories(path, ec)) {
#ifndef _WIN32
            fs::permissions(path,fs::perms::owner_all,fs::perm_options::replace);
#endif
            return;
        }
    }
    throw std::runtime_error("impossibile creare la cartella temporanea");
}

TempDir::~TempDir() {
    std::error_code ec;
    fs::remove_all(path, ec);
}

}  // namespace util
