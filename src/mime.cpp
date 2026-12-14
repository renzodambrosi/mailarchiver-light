#include "mime.h"

#include <algorithm>

#include "util.h"

namespace mime {

using util::lower;
using util::trim;

const std::string* Part::header(std::string_view name) const {
    for (auto& h : headers) if (util::iequals(h.name, name)) return &h.value;
    return nullptr;
}

std::vector<const std::string*> Part::header_all(std::string_view name) const {
    std::vector<const std::string*> r;
    for (auto& h : headers) if (util::iequals(h.name, name)) r.push_back(&h.value);
    return r;
}

// ---------------------------------------------------------------- intestazioni
std::vector<Header> parse_headers(std::string_view b) {
    std::vector<Header> out;
    size_t i = 0, n = b.size();
    while (i < n) {
        size_t e = b.find('\n', i);
        if (e == std::string_view::npos) e = n;
        std::string_view line = b.substr(i, e - i);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (!line.empty() && (line[0] == ' ' || line[0] == '\t')) {
            if (!out.empty()) out.back().value.append(line);  // continuazione: si unisce senza l'a capo
        } else {
            size_t c = line.find(':');
            if (c != std::string_view::npos && c > 0) {
                std::string name = trim(line.substr(0, c));
                if (!name.empty() && name.find(' ') == std::string::npos)
                    out.push_back({name, std::string(line.substr(c + 1))});
            }
        }
        i = e + 1;
    }
    for (auto& h : out) h.value = trim(h.value);
    return out;
}

std::string header_main_value(std::string_view v) {
    size_t sc = v.find(';');
    return lower(trim(v.substr(0, sc)));
}

std::map<std::string, std::string> header_params(std::string_view v) {
    std::map<std::string, std::string> raw;  // chiave grezza (con eventuale *N*) -> valore
    size_t i = v.find(';');
    if (i == std::string_view::npos) return {};
    i++;
    const size_t n = v.size();
    while (i < n) {
        while (i < n && (v[i] == ' ' || v[i] == '\t' || v[i] == ';')) i++;
        size_t ks = i;
        while (i < n && v[i] != '=' && v[i] != ';') i++;
        std::string key = lower(trim(v.substr(ks, i - ks)));
        if (i >= n || v[i] == ';') continue;
        i++;  // '='
        while (i < n && (v[i] == ' ' || v[i] == '\t')) i++;
        std::string val;
        if (i < n && v[i] == '"') {
            i++;
            while (i < n && v[i] != '"') {
                if (v[i] == '\\' && i + 1 < n) i++;
                val += v[i++];
            }
            i++;
        } else {
            size_t vs = i;
            while (i < n && v[i] != ';') i++;
            val = trim(v.substr(vs, i - vs));
        }
        if (!key.empty() && !raw.count(key)) raw[key] = val;
    }
    // RFC 2231: name*=charset'lang'%XX, name*0=..., name*1*=...
    std::map<std::string, std::string> out;
    std::map<std::string, std::vector<std::pair<int, std::pair<bool, std::string>>>> cont;
    for (auto& [k, val] : raw) {
        size_t star = k.find('*');
        if (star == std::string::npos) { if (!out.count(k)) out[k] = val; continue; }
        std::string base = k.substr(0, star);
        std::string rest = k.substr(star + 1);
        bool enc = !rest.empty() && rest.back() == '*';
        if (enc) rest.pop_back();
        else if (rest.empty()) enc = true;  // name*=...
        int idx = rest.empty() ? 0 : atoi(rest.c_str());
        cont[base].push_back({idx, {enc, val}});
    }
    for (auto& [base, pieces] : cont) {
        std::sort(pieces.begin(), pieces.end(), [](auto& a, auto& b) { return a.first < b.first; });
        std::string charset, bytes;
        for (size_t k = 0; k < pieces.size(); k++) {
            auto [enc, val] = pieces[k].second;
            if (enc) {
                if (k == 0) {
                    size_t q1 = val.find('\'');
                    size_t q2 = q1 == std::string::npos ? std::string::npos : val.find('\'', q1 + 1);
                    if (q2 != std::string::npos) { charset = val.substr(0, q1); val = val.substr(q2 + 1); }
                }
                std::string dec;
                for (size_t j = 0; j < val.size(); j++) {
                    if (val[j] == '%' && j + 2 < val.size() && isxdigit((unsigned char)val[j + 1]) && isxdigit((unsigned char)val[j + 2])) {
                        dec += char(std::stoi(val.substr(j + 1, 2), nullptr, 16));
                        j += 2;
                    } else dec += val[j];
                }
                bytes += dec;
            } else bytes += val;
        }
        out[base] = util::to_utf8(bytes, charset.empty() ? "utf-8" : charset);
    }
    return out;
}

// RFC 2047: =?charset?B|Q?testo?=  (gli spazi tra parole codificate adiacenti si eliminano)
std::string hdecode(std::string_view v) {
    std::string out;
    std::string pend_cs, pend_bytes;  // parole codificate consecutive con lo stesso charset si uniscono a livello di byte
    auto flush = [&] {
        if (!pend_bytes.empty() || !pend_cs.empty()) out += util::to_utf8(pend_bytes, pend_cs);
        pend_cs.clear();
        pend_bytes.clear();
    };
    size_t i = 0, n = v.size();
    std::string literal;
    bool last_encoded = false;
    while (i < n) {
        size_t s = v.find("=?", i);
        if (s == std::string_view::npos) { literal.append(v.substr(i)); break; }
        // cerca la fine: =?cs?X?....?=
        size_t q1 = v.find('?', s + 2);
        size_t q2 = q1 == std::string_view::npos ? q1 : v.find('?', q1 + 1);
        size_t e = q2 == std::string_view::npos ? q2 : v.find("?=", q2 + 1);
        if (e == std::string_view::npos || q2 != q1 + 2) {
            literal.append(v.substr(i, s + 2 - i));
            i = s + 2;
            continue;
        }
        std::string between(v.substr(i, s - i));
        bool only_ws = between.find_first_not_of(" \t\r\n") == std::string::npos;
        std::string cs = lower(std::string(v.substr(s + 2, q1 - s - 2)));
        size_t star = cs.find('*');  // RFC 2231 lingua: utf-8*it
        if (star != std::string::npos) cs = cs.substr(0, star);
        char enc = char(toupper((unsigned char)v[q1 + 1]));
        std::string_view text = v.substr(q2 + 1, e - q2 - 1);
        std::string bytes = enc == 'B' ? util::b64_decode(text) : enc == 'Q' ? util::qp_decode(text, true) : std::string(text);
        if (!(last_encoded && only_ws)) {
            flush();
            literal += between;
            out += util::to_utf8(literal, "utf-8");
            literal.clear();
        }
        if (cs != pend_cs) flush();
        pend_cs = cs;
        pend_bytes += bytes;
        last_encoded = true;
        i = e + 2;
    }
    flush();
    out += util::to_utf8(literal, "utf-8");
    return util::strip_nul(trim(out));
}

// ---------------------------------------------------------------- struttura
static void header_info(Part& p, std::string_view raw, size_t hstart, size_t hend, const std::string& default_ct) {
    p.headers = parse_headers(raw.substr(hstart, hend - hstart));
    if (auto ct = p.header("Content-Type")) {
        std::string mt = header_main_value(*ct);
        p.content_type = mt.find('/') != std::string::npos ? mt : default_ct;
        auto pr = header_params(*ct);
        if (pr.count("charset")) p.charset = lower(trim(pr["charset"]));
        if (pr.count("boundary")) p.boundary = pr["boundary"];
        if (pr.count("name")) p.filename = hdecode(pr["name"]);
    } else {
        p.content_type = default_ct;
    }
    if (auto cd = p.header("Content-Disposition")) {
        p.disposition = header_main_value(*cd);
        if (p.disposition != "attachment" && p.disposition != "inline") p.disposition.clear();
        auto pr = header_params(*cd);
        if (pr.count("filename") && !trim(pr["filename"]).empty()) p.filename = hdecode(pr["filename"]);
    }
    if (auto te = p.header("Content-Transfer-Encoding")) p.cte = lower(trim(*te));
    if (auto ci = p.header("Content-ID")) {
        std::string c = trim(*ci);
        if (!c.empty() && c.front() == '<') c = c.substr(1);
        if (!c.empty() && c.back() == '>') c.pop_back();
        p.content_id = c;
    }
    if (auto cl = p.header("Content-Location")) p.content_location = trim(*cl);
    // nomi di file con percorso (alcuni client mettono C:\...\file.pdf)
    size_t sl = p.filename.find_last_of("\\/");
    if (sl != std::string::npos && sl + 1 < p.filename.size()) p.filename = p.filename.substr(sl + 1);
}

// Fine dell'intestazione: prima riga vuota. Ritorna la posizione di inizio della riga vuota (o npos)
static void split_header_body(std::string_view raw, size_t start, size_t end, size_t& hend, size_t& bstart) {
    std::string_view r = raw.substr(start, end - start);
    if (r.substr(0, 2) == "\r\n") { hend = start; bstart = start + 2; return; }
    if (r.substr(0, 1) == "\n") { hend = start; bstart = start + 1; return; }
    size_t i = 0;
    while (true) {
        size_t nl = r.find('\n', i);
        if (nl == std::string_view::npos) { hend = end; bstart = end; return; }
        // riga vuota dopo nl?
        if (nl + 1 < r.size() && r[nl + 1] == '\n') { hend = start + nl + 1; bstart = start + nl + 2; return; }
        if (nl + 2 < r.size() && r[nl + 1] == '\r' && r[nl + 2] == '\n') { hend = start + nl + 1; bstart = start + nl + 3; return; }
        i = nl + 1;
    }
}

struct Delim { size_t start, end; bool close; };

static std::vector<Delim> delimiters(std::string_view raw, size_t bs, size_t be, const std::string& boundary) {
    std::vector<Delim> out;
    std::string pat = "--" + boundary;
    size_t i = bs;
    while (i < be) {
        size_t p = raw.find(pat, i);
        if (p == std::string_view::npos || p >= be) break;
        bool at_line_start = p == bs || raw[p - 1] == '\n';
        if (!at_line_start) { i = p + 1; continue; }
        size_t q = p + pat.size();
        bool close = false;
        if (q + 1 < be + 1 && q + 2 <= be && raw.substr(q, 2) == "--") { close = true; q += 2; }
        while (q < be && (raw[q] == ' ' || raw[q] == '\t')) q++;
        if (q < be && raw[q] == '\r' && q + 1 < be && raw[q + 1] == '\n') q += 2;
        else if (q < be && raw[q] == '\n') q += 1;
        else if (q < be) { i = p + 1; continue; }  // "--boundaryXYZ": non è un delimitatore
        size_t st = p;
        if (st >= bs + 2 && raw.substr(st - 2, 2) == "\r\n") st -= 2;
        else if (st >= bs + 1 && raw[st - 1] == '\n') st -= 1;
        out.push_back({st, q, close});
        if (close) break;
        i = q;
    }
    return out;
}

static Part parse_node(std::string_view raw, size_t start, size_t end, const std::string& path, const std::string& default_ct, int depth) {
    Part p;
    p.path = path;
    p.start = start;
    p.end = end;
    size_t hend, bstart;
    split_header_body(raw, start, end, hend, bstart);
    header_info(p, raw, start, hend, default_ct);
    p.body_start = bstart;
    p.body_end = end;
    if (depth > 40) return p;

    if (p.maintype() == "multipart" && !p.boundary.empty()) {
        auto ds = delimiters(raw, bstart, end, p.boundary);
        std::vector<Delim> opens;
        const Delim* close = nullptr;
        for (auto& d : ds) {
            if (d.close) { close = &d; break; }
            opens.push_back(d);
        }
        if (!opens.empty()) {
            p.kind = Part::Multipart;
            std::string child_ct = p.content_type == "multipart/digest" ? "message/rfc822" : "text/plain";
            for (size_t k = 0; k < opens.size(); k++) {
                size_t cend = k + 1 < opens.size() ? opens[k + 1].start : close ? close->start : end;
                std::string cpath = path.empty() ? std::to_string(k + 1) : path + "." + std::to_string(k + 1);
                if (cend < opens[k].end) cend = opens[k].end;
                p.children.push_back(parse_node(raw, opens[k].end, cend, cpath, child_ct, depth + 1));
            }
            return p;
        }
    }
    bool identity = p.cte.empty() || p.cte == "7bit" || p.cte == "8bit" || p.cte == "binary";
    if ((p.content_type == "message/rfc822" || p.content_type == "message/global") && identity && bstart < end) {
        p.kind = Part::Message;
        p.children.push_back(parse_node(raw, bstart, end, path.empty() ? "1" : path + ".1", "text/plain", depth + 1));
        return p;
    }
    return p;
}

Part parse(std::string_view raw) { return parse_node(raw, 0, raw.size(), "", "text/plain", 0); }

// ---------------------------------------------------------------- contenuti
std::string decode_body(std::string_view body, const std::string& cte) {
    if (cte == "base64") return util::b64_decode(body);
    if (cte == "quoted-printable") return util::qp_decode(body);
    if (cte == "x-uuencode" || cte == "uuencode" || cte == "x-uue") return util::uu_decode(body);
    return std::string(body);
}

std::string part_bytes(std::string_view raw, const Part& p) {
    return decode_body(raw.substr(p.body_start, p.body_end - p.body_start), p.cte);
}

std::string part_text(std::string_view raw, const Part& p) {
    return util::strip_nul(util::to_utf8(part_bytes(raw, p), p.charset));
}

std::pair<const Part*, const Part*> body_parts(const Part& root) {
    const Part* plain = nullptr;
    const Part* html = nullptr;
    std::function<void(const Part&)> visit = [&](const Part& n) {
        if (n.kind == Part::Message && &n != &root) return;
        if (n.kind == Part::Leaf) {
            if (n.disposition == "attachment" || !n.filename.empty()) return;
            if (n.content_type == "text/plain" && !plain) plain = &n;
            else if (n.content_type == "text/html" && !html) html = &n;
            return;
        }
        for (auto& c : n.children) visit(c);
    };
    visit(root);
    return {plain, html};
}

std::string body_text(std::string_view raw, const Part& root) {
    auto [plain, html] = body_parts(root);
    std::string t;
    if (plain) t = part_text(raw, *plain);
    if (html && trim(t).empty()) t = util::html_to_text(part_text(raw, *html));
    return t;
}

// ---------------------------------------------------------------- indirizzi
std::vector<std::pair<std::string, std::string>> parse_addresses(std::string_view v) {
    // divide sulle virgole fuori da virgolette, <> e commenti
    std::vector<std::string> items;
    std::string cur;
    int angle = 0, paren = 0;
    bool quote = false;
    for (size_t i = 0; i < v.size(); i++) {
        char c = v[i];
        if (quote) {
            cur += c;
            if (c == '\\' && i + 1 < v.size()) { cur += v[++i]; continue; }
            if (c == '"') quote = false;
            continue;
        }
        if (c == '"') { quote = true; cur += c; continue; }
        if (c == '(') paren++;
        else if (c == ')' && paren) paren--;
        else if (c == '<') angle++;
        else if (c == '>' && angle) angle--;
        if ((c == ',' || c == ';') && !angle && !paren) { items.push_back(cur); cur.clear(); continue; }
        // gruppo "nome:" -> si toglie il nome del gruppo
        if (c == ':' && !angle && !paren && cur.find('@') == std::string::npos) { cur.clear(); continue; }
        cur += c;
    }
    items.push_back(cur);
    std::vector<std::pair<std::string, std::string>> out;
    for (auto& it : items) {
        std::string s = trim(it);
        if (s.empty()) continue;
        std::string name, addr, comment;
        size_t lt = std::string::npos;
        bool q = false;
        for (size_t i = 0; i < s.size(); i++) {  // '<' fuori dalle virgolette
            if (s[i] == '"') q = !q;
            else if (s[i] == '<' && !q) { lt = i; break; }
        }
        if (lt != std::string::npos) {
            size_t gt = s.find('>', lt);
            addr = trim(s.substr(lt + 1, gt == std::string::npos ? std::string::npos : gt - lt - 1));
            name = trim(s.substr(0, lt));
        } else {
            // indirizzo semplice, con eventuale (commento) come nome
            std::string a;
            int d = 0;
            for (char c : s) {
                if (c == '(') { d++; continue; }
                if (c == ')') { if (d) d--; continue; }
                if (d) comment += c; else a += c;
            }
            addr = trim(a);
            name = trim(comment);
        }
        if (name.size() >= 2 && name.front() == '"' && name.back() == '"') {
            std::string un;
            for (size_t i = 1; i + 1 < name.size(); i++) {
                if (name[i] == '\\' && i + 2 < name.size()) i++;
                un += name[i];
            }
            name = un;
        }
        name = hdecode(name);
        if (name.size() >= 2 && name.front() == '"' && name.back() == '"') name = name.substr(1, name.size() - 2);
        if (name.size() >= 2 && name.front() == '\'' && name.back() == '\'') name = name.substr(1, name.size() - 2);
        addr = util::to_utf8(util::collapse_ws(addr), "utf-8");
        if (addr.find('@') == std::string::npos && !addr.empty() && name.empty()) { name = hdecode(addr); addr.clear(); }
        out.push_back({trim(name), addr});
    }
    return out;
}

std::string fmt_addrs(const std::vector<const std::string*>& values) {
    std::vector<std::string> parts;
    for (auto* v : values) {
        if (!v) continue;
        for (auto& [name, addr] : parse_addresses(*v)) {
            if (!name.empty() && !addr.empty() && !util::iequals(name, addr)) parts.push_back(name + " <" + addr + ">");
            else if (!addr.empty() || !name.empty()) parts.push_back(addr.empty() ? name : addr);
        }
    }
    return util::join(parts, ", ");
}

std::string normalize_msgid(const std::string* v) {
    if (!v) return {};
    std::string s = hdecode(*v);
    size_t a = s.find('<'), b = a == std::string::npos ? a : s.find('>', a);
    if (a != std::string::npos && b != std::string::npos) s = s.substr(a + 1, b - a - 1);
    return lower(trim(s));
}

// ---------------------------------------------------------------- foglie compatte
bool compact_b64(std::string_view body, std::string& decoded, Compact& c) {
    size_t nl = body.find('\n');
    std::string_view first = body.substr(0, nl);
    if (!first.empty() && first.back() == '\r') first.remove_suffix(1);
    if (first.empty() || first.size() > 1000) return false;
    for (char ch : first) {
        if (!(isalnum((unsigned char)ch) || ch == '+' || ch == '/' || ch == '=')) return false;
    }
    c.line_len = (int)first.size();
    c.eol = (nl != std::string_view::npos && nl > 0 && body[nl - 1] == '\r') ? "\r\n" : "\n";
    decoded = util::b64_decode(body);
    std::string canon = expand_b64(decoded, Compact{c.line_len, c.eol, ""});
    if (body.size() < canon.size() || body.substr(0, canon.size()) != canon) return false;
    std::string_view suf = body.substr(canon.size());
    for (char ch : suf) if (ch != '\r' && ch != '\n' && ch != ' ' && ch != '\t') return false;
    c.suffix = std::string(suf);
    return expand_b64(decoded, c) == body;
}

std::string expand_b64(std::string_view decoded, const Compact& c) {
    std::string enc = util::b64_encode(decoded);
    std::string out;
    out.reserve(enc.size() + enc.size() / std::max(1, c.line_len) * 2 + c.suffix.size() + 2);
    for (size_t i = 0; i < enc.size(); i += size_t(c.line_len)) {
        if (i) out += c.eol;
        out.append(enc, i, size_t(c.line_len));
    }
    out += c.suffix;
    return out;
}

}  // namespace mime
