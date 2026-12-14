#include "platform.h"
#include "msg.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <cstring>
#include <map>
#include <memory>
#include <stdexcept>
#include <vector>

#include "cfb.h"
#include "mime.h"
#include "util.h"

namespace msg {

namespace {

using namespace cfb;

// ---------------------------------------------------------------- proprietà MAPI
struct Props {
    const Cfb* cfb = nullptr;
    uint32_t storage = 0;
    std::map<std::string, uint32_t> kids;
    std::map<uint16_t, std::string> fixed;  // proprietà a dimensione fissa (8 byte) dal flusso __properties
    UINT codepage = 1252;

    Props(const Cfb& c, uint32_t st, size_t header_len) : cfb(&c), storage(st) {
        kids = c.children(st);
        auto it = kids.find("__properties_version1.0");
        if (it != kids.end()) {
            std::string p = c.stream(it->second);
            for (size_t o = header_len; o + 16 <= p.size(); o += 16) {
                uint16_t id = u16(p, o + 2);
                fixed[id] = p.substr(o + 8, 8);
            }
        }
        if (fixed.count(0x3FFD)) codepage = u32(fixed[0x3FFD], 0);
        else if (fixed.count(0x3FDE)) codepage = u32(fixed[0x3FDE], 0);
        if (!codepage) codepage = 1252;
    }
    std::string raw(uint16_t id, uint16_t type) const {
        char name[40];
        snprintf(name, sizeof name, "__substg1.0_%04x%04x", id, type);
        auto it = kids.find(name);
        return it == kids.end() ? std::string() : cfb->stream(it->second);
    }
    bool has(uint16_t id, uint16_t type) const {
        char name[40];
        snprintf(name, sizeof name, "__substg1.0_%04x%04x", id, type);
        return kids.count(name) > 0;
    }
    std::string str(uint16_t id) const {
        std::string w = raw(id, 0x001F);
        if (!w.empty() || has(id, 0x001F)) {
            std::wstring ws;
            for (size_t i = 0; i + 1 < w.size(); i += 2) {
                wchar_t ch = wchar_t(u16(w, i));
                if (!ch) break;
                ws += ch;
            }
            return util::narrow(ws);
        }
        std::string a = raw(id, 0x001E);
        size_t z = a.find('\0');
        if (z != std::string::npos) a.resize(z);
        return a.empty() ? a : util::to_utf8(a, "windows-" + std::to_string(codepage));
    }
    std::string bin(uint16_t id) const { return raw(id, 0x0102); }
    uint32_t i32(uint16_t id, uint32_t def = 0) const {
        auto it = fixed.find(id);
        return it == fixed.end() ? def : u32(it->second, 0);
    }
    bool time(uint16_t id, int64_t& out) const {
        auto it = fixed.find(id);
        if (it == fixed.end()) return false;
        uint64_t ft = u64(it->second, 0);
        if (!ft) return false;
        out = int64_t(ft / 10000000ULL) - 11644473600LL;
        return out > 0;
    }
    uint32_t sub(const std::string& name) const {
        auto it = kids.find(util::lower(name));
        return it == kids.end() ? NOSTREAM : it->second;
    }
};

// ---------------------------------------------------------------- scrittura EML
bool ascii(const std::string& s) {
    for (unsigned char c : s) if (c >= 0x80 || c < 0x20) return false;
    return true;
}

std::string enc_word(const std::string& s) {
    if (ascii(s)) return s;
    // parole codificate di massimo ~45 byte di testo
    std::string out;
    size_t i = 0;
    while (i < s.size()) {
        size_t n = std::min<size_t>(45, s.size() - i);
        while (i + n < s.size() && ((unsigned char)s[i + n] >> 6) == 2) n--;  // non spezzare un carattere UTF-8
        if (!out.empty()) out += "\r\n ";
        out += "=?UTF-8?B?" + util::b64_encode(s.substr(i, n)) + "?=";
        i += n;
    }
    return out;
}

std::string addr(const std::string& name, const std::string& email) {
    if (email.empty()) return enc_word(name);
    if (name.empty() || util::iequals(name, email)) return email;
    std::string n = ascii(name) ? "\"" + util::replace_all(name, "\"", "'") + "\"" : enc_word(name);
    return n + " <" + email + ">";
}

std::string rfc2822(int64_t t) {
    static const char* D[] = {"Thu", "Fri", "Sat", "Sun", "Mon", "Tue", "Wed"};
    static const char* M[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    time_t tt = (time_t)t;
    struct tm g;
    gmtime_s(&g, &tt);
    char b[64];
    snprintf(b, sizeof b, "%s, %02d %s %04d %02d:%02d:%02d +0000", D[((t / 86400) % 7 + 7) % 7], g.tm_mday, M[g.tm_mon],
             g.tm_year + 1900, g.tm_hour, g.tm_min, g.tm_sec);
    return b;
}

std::string b64_lines(const std::string& data) {
    std::string e = util::b64_encode(data), out;
    for (size_t i = 0; i < e.size(); i += 76) out += e.substr(i, 76) + "\r\n";
    return out;
}

std::string boundary() {
    static unsigned n = 0;
    char b[64];
    snprintf(b, sizeof b, "----=_MailArchiver_%08lx_%u", (unsigned long)std::chrono::steady_clock::now().time_since_epoch().count(), ++n);
    return b;
}

std::string param_filename(const std::string& key, const std::string& fn) {
    if (ascii(fn)) return key + "=\"" + util::replace_all(fn, "\"", "'") + "\"";
    std::string enc;
    static const char* H = "0123456789ABCDEF";
    for (unsigned char c : fn) {
        if (isalnum(c) || strchr("!#$&+-.^_`|~", c)) enc += char(c);
        else { enc += '%'; enc += H[c >> 4]; enc += H[c & 15]; }
    }
    return key + "*=UTF-8''" + enc;
}

std::string mime_guess(const std::string& fn) {
    static const std::map<std::string, std::string> M = {
        {"pdf", "application/pdf"}, {"jpg", "image/jpeg"}, {"jpeg", "image/jpeg"}, {"png", "image/png"}, {"gif", "image/gif"},
        {"bmp", "image/bmp"}, {"tif", "image/tiff"}, {"tiff", "image/tiff"}, {"txt", "text/plain"}, {"htm", "text/html"},
        {"html", "text/html"}, {"doc", "application/msword"}, {"xls", "application/vnd.ms-excel"},
        {"ppt", "application/vnd.ms-powerpoint"}, {"zip", "application/zip"}, {"eml", "message/rfc822"},
        {"docx", "application/vnd.openxmlformats-officedocument.wordprocessingml.document"},
        {"xlsx", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet"},
        {"pptx", "application/vnd.openxmlformats-officedocument.presentationml.presentation"},
        {"rtf", "application/rtf"}, {"csv", "text/csv"}, {"xml", "application/xml"}, {"p7m", "application/pkcs7-mime"}};
    size_t d = fn.rfind('.');
    if (d != std::string::npos) {
        auto it = M.find(util::lower(fn.substr(d + 1)));
        if (it != M.end()) return it->second;
    }
    return "application/octet-stream";
}

std::string convert(const Cfb& cfb, uint32_t storage, size_t header_len, int depth);

std::string convert(const Cfb& cfb, uint32_t storage, size_t header_len, int depth) {
    if (depth > 10) throw std::runtime_error("messaggi incorporati troppo annidati");
    Props p(cfb, storage, header_len);
    std::string out;
    std::map<std::string, bool> copied;

    // intestazioni originali (se Outlook le ha conservate)
    std::string th = p.str(0x007D);
    if (!th.empty()) {
        for (auto& h : mime::parse_headers(th)) {
            std::string l = util::lower(h.name);
            if (l.rfind("content-", 0) == 0 || l == "mime-version") continue;
            // il valore era stato unito: lo si riscrive su una riga (limite pratico)
            out += h.name + ": " + h.value + "\r\n";
            copied[l] = true;
        }
    }
    auto put = [&](const char* name, const std::string& value) {
        if (value.empty() || copied[util::lower(name)]) return;
        out += std::string(name) + ": " + value + "\r\n";
    };
    std::string sender_email = p.str(0x5D01);
    if (sender_email.empty()) sender_email = p.str(0x0C1F);
    if (sender_email.find('@') == std::string::npos) {
        std::string alt = p.str(0x0065);
        if (alt.find('@') != std::string::npos) sender_email = alt;
    }
    put("From", addr(p.str(0x0C1A), sender_email.find('@') != std::string::npos ? sender_email : ""));
    // destinatari
    std::vector<std::string> to, cc, bcc;
    for (auto& [name, idx] : cfb.children(storage)) {
        if (name.rfind("__recip_version1.0_", 0) != 0) continue;
        Props r(cfb, idx, 8);
        std::string email = r.str(0x39FE);
        if (email.empty()) email = r.str(0x3003);
        if (email.find('@') == std::string::npos) email.clear();
        std::string a = addr(r.str(0x3001), email);
        uint32_t t = r.i32(0x0C15, 1);
        (t == 2 ? cc : t == 3 ? bcc : to).push_back(a);
    }
    put("To", util::join(to, ",\r\n "));
    put("Cc", util::join(cc, ",\r\n "));
    put("Bcc", util::join(bcc, ",\r\n "));
    put("Subject", enc_word(p.str(0x0037)));
    int64_t t;
    if (p.time(0x0039, t) || p.time(0x0E06, t) || p.time(0x3007, t)) put("Date", rfc2822(t));
    put("Message-ID", p.str(0x1035));
    put("In-Reply-To", p.str(0x1042));

    std::string body = p.str(0x1000);
    std::string html = p.bin(0x1013);
    if (html.empty()) html = p.str(0x1013);
    else {
        UINT cp = p.i32(0x3FDE, 0) ? p.i32(0x3FDE) : p.codepage;
        html = util::to_utf8(html, cp == 65001 ? "utf-8" : "windows-" + std::to_string(cp));
    }

    struct Att { std::string headers, body; };
    std::vector<Att> atts;
    for (auto& [name, idx] : cfb.children(storage)) {
        if (name.rfind("__attach_version1.0_", 0) != 0) continue;
        Props a(cfb, idx, 8);
        std::string fn = a.str(0x3707);
        if (fn.empty()) fn = a.str(0x3704);
        if (fn.empty()) fn = a.str(0x3001);
        uint32_t method = a.i32(0x3705, 1);
        uint32_t emb = a.sub("__substg1.0_3701000d");
        if (method == 5 || emb != NOSTREAM) {
            if (emb == NOSTREAM) continue;
            std::string inner = convert(cfb, emb, 24, depth + 1);
            if (fn.empty()) fn = "messaggio";
            if (!util::iends(fn, ".eml")) fn += ".eml";
            atts.push_back({"Content-Type: message/rfc822\r\nContent-Disposition: attachment; " + param_filename("filename", fn) + "\r\n",
                            inner});
            continue;
        }
        std::string data = a.bin(0x3701);
        if (data.empty() && !a.has(0x3701, 0x0102)) continue;
        if (fn.empty()) fn = "allegato";
        std::string ct = a.str(0x370E);
        if (ct.empty() || ct.find('/') == std::string::npos) ct = mime_guess(fn);
        std::string cid = a.str(0x3712);
        std::string h = "Content-Type: " + ct + "; " + param_filename("name", fn) + "\r\n" +
                        "Content-Disposition: " + (cid.empty() ? "attachment" : "inline") + "; " + param_filename("filename", fn) + "\r\n" +
                        "Content-Transfer-Encoding: base64\r\n";
        if (!cid.empty()) h += "Content-ID: <" + cid + ">\r\n";
        atts.push_back({h, b64_lines(data)});
    }

    // corpo
    auto text_part = [](const std::string& subtype, const std::string& s) {
        return "Content-Type: text/" + subtype + "; charset=\"utf-8\"\r\nContent-Transfer-Encoding: base64\r\n\r\n" + b64_lines(s);
    };
    std::string alt;
    if (!html.empty() && !body.empty()) {
        std::string b = boundary();
        alt = "Content-Type: multipart/alternative; boundary=\"" + b + "\"\r\n\r\n--" + b + "\r\n" + text_part("plain", body) +
              "--" + b + "\r\n" + text_part("html", html) + "--" + b + "--\r\n";
    } else if (!html.empty()) {
        alt = text_part("html", html);
    } else {
        alt = text_part("plain", body);
    }
    out += "MIME-Version: 1.0\r\n";
    if (atts.empty()) {
        out += alt;
    } else {
        std::string b = boundary();
        out += "Content-Type: multipart/mixed; boundary=\"" + b + "\"\r\n\r\n";
        out += "--" + b + "\r\n" + alt;
        for (auto& a : atts) {
            out += "--" + b + "\r\n" + a.headers + "\r\n" + a.body;
            if (!a.body.empty() && a.body.back() != '\n') out += "\r\n";
        }
        out += "--" + b + "--\r\n";
    }
    return out;
}

}  // namespace

std::string to_eml(const std::string& data) {
    Cfb cfb(data);
    return convert(cfb, 0, 32, 0);
}

}  // namespace msg
