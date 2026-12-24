#include "miniz.h"
#include <fstream>
#ifndef _WIN32
#include <sys/mman.h>
#include <fcntl.h>
#endif
#include "addresses.h"
#include "platform.h"
#include "web.h"

#ifdef _WIN32
#include <winsock2.h>
#endif

#include <algorithm>
#include <map>
#include <mutex>
#include <thread>

#include "httplib.h"

#include "archive.h"
#include "config.h"
#include "db.h"
#include "extract.h"
#include "filters.h"
#include "imap.h"
#include "imap_server.h"
#include "jobs.h"
#include "log.h"
#include "mime.h"
#include "search.h"
#include "store.h"
#include "mail_view.h"
#include "ui_data.h"
#include "util.h"

namespace web {

namespace {

httplib::Server* g_svr = nullptr;

struct HttpError : std::runtime_error {
    int status;
    HttpError(int s, const std::string& m) : std::runtime_error(m), status(s) {}
};

// I campi *_at (epoch) diventano date ISO per l'interfaccia
void iso_dates(json& j) {
    if (j.is_array()) {
        for (auto& x : j) iso_dates(x);
    } else if (j.is_object()) {
        for (auto it = j.begin(); it != j.end(); ++it) {
            const std::string& k = it.key();
            if (k.size() > 3 && k.compare(k.size() - 3, 3, "_at") == 0 && it->is_number_integer())
                *it = util::fmt_iso_utc(it->get<int64_t>());
            else if (it->is_structured() && k != "params" && k != "criteria" && k != "actions")
                iso_dates(*it);
        }
    }
}

void send_json(httplib::Response& res, json j, int status = 200) {
    iso_dates(j);
    res.status = status;
    res.set_content(j.dump(-1, ' ', false, json::error_handler_t::replace), "application/json; charset=utf-8");
}

json body(const httplib::Request& req) {
    if (req.body.empty()) return json::object();
    json j = json::parse(req.body, nullptr, false);
    if (j.is_discarded()) throw HttpError(400, "JSON non valido");
    json_strip_nulls(j);
    return j;
}

int64_t id_param(const httplib::Request& req, int idx = 1) { return std::stoll(req.matches[idx].str()); }

std::string qparam(const httplib::Request& req, const char* k, const std::string& def = "") {
    return req.has_param(k) ? req.get_param_value(k) : def;
}

bool italian(const httplib::Request& req);

// Translate interface diagnostics only. Never process MIME content, filter values,
// folder labels, credentials or other application data as interface strings.
std::string diagnostic(const httplib::Request& req, const std::string& msg) {
    if (msg.empty() || italian(req)) return msg;
    static const std::pair<std::string_view,std::string_view> phrases[] = {
#include "en.inc"
    };
    std::string out;
    for (size_t i=0; i<msg.size();) {
        bool matched = false;
        if (!i || !std::isalpha(static_cast<unsigned char>(msg[i-1])) || msg[i]==' ') {
            for (const auto& pair : phrases) {
                if (msg[i] != pair.first.front() || msg.compare(i,pair.first.size(),pair.first)) continue;
                out += pair.second;
                i += pair.first.size();
                matched = true;
                break;
            }
        }
        if (!matched) out += msg[i++];
    }
    return out;
}

void localize(const httplib::Request& req, json& row, const char* field) {
    if (row.contains(field) && row[field].is_string())
        row[field] = diagnostic(req,row[field].get_ref<const std::string&>());
}

using H = std::function<void(const httplib::Request&, httplib::Response&)>;

H wrap(H h) {
    return [h](const httplib::Request& req, httplib::Response& res) {
        try {
            res.set_header("Vary", "Accept-Language, Cookie");
            h(req, res);
        } catch (const HttpError& e) {
            send_json(res, {{"detail", diagnostic(req,e.what())}}, e.status);
        } catch (const std::invalid_argument& e) {
            send_json(res, {{"detail", diagnostic(req,e.what())}}, 400);
        } catch (const std::exception& e) {
            std::string m = e.what();
            int st = m.find("cestino locale") != std::string::npos ? 410 : m.find("inesistente") != std::string::npos ? 404 : 500;
            send_json(res, {{"detail", diagnostic(req,m)}}, st);
        }
    };
}

std::string content_disposition(const std::string& disp, const std::string& filename) {
    std::string ascii;
    for (unsigned char c : filename) ascii += (c < 0x20 || c >= 0x7f || c == '"' || c == '\\') ? '_' : char(c);
    return disp + "; filename=\"" + ascii + "\"; filename*=UTF-8''" + util::url_encode(filename);
}

// ---------------------------------------------------------------- ricerca e statistiche
json index_progress() {
    static std::mutex mu;
    static int64_t cache_at = 0;
    static json cache;
    std::lock_guard<std::mutex> g(mu);
    if (cache.is_null() || util::now() - cache_at > 10) {
        cache = json::object();
        auto s = db::q("SELECT extract_status, count(*) FROM parts WHERE extract_status <> 'none' GROUP BY 1");
        while (s.step()) cache[s.str(0)] = {{"n",s.i64(1)}};
        cache_at = util::now();
    }
    auto g2 = [&](const char* k) { return cache.contains(k) ? cache[k]["n"].get<int64_t>() : int64_t(0); };
    int64_t pending = db::scalar("SELECT count(*) FROM parts WHERE extract_status='pending'");
    int64_t running = db::scalar("SELECT count(*) FROM parts WHERE extract_status='running'");
    int64_t last5 = db::scalar("SELECT count(*) FROM parts WHERE extracted_at > ?", util::now() - 300);
    json current = db::rows("SELECT p.filename, p.content_type, p.size, e.subject FROM parts p JOIN emails e ON e.id=p.email_id "
                            "WHERE p.extract_status='running' ORDER BY p.id LIMIT 10");
    int64_t done = g2("done"), skipped = g2("skipped"), errors = g2("error");
    int64_t finished = done + skipped + errors, total = finished + pending + running;
    int64_t ocr=db::scalar("SELECT count(*) FROM parts WHERE ocr=1");
    double rate = last5 / 5.0;
    json eta = nullptr;
    if (rate > 0 && pending + running) eta = int64_t((pending + running) / rate + 0.5);
    return {{"empty",archive::empty_count()}, {"total", total}, {"finished", finished}, {"done", done}, {"skipped", skipped}, {"errors", errors},
            {"pending", pending}, {"running", running}, {"ocr", ocr},
            {"percent", total ? std::round(1000.0 * finished / total) / 10.0 : 100.0},
            {"rate_per_min", std::round(rate * 10) / 10.0}, {"eta_minutes", eta}, {"current", current}};
}

json folders_list() {
    json rows = db::rows("SELECT l.vfolder, count(DISTINCT l.email_id) AS n FROM email_locations l JOIN emails e ON e.id=l.email_id "
                         "AND e.purged_at IS NULL WHERE l.hidden=0 GROUP BY l.vfolder");
    std::set<std::string> have;
    for (auto& r : rows) have.insert(r["vfolder"].get<std::string>());
    auto s = db::q("SELECT path FROM folders");
    while (s.step())
        if (!have.count(s.str(0))) rows.push_back({{"vfolder", s.str(0)}, {"n", 0}});
    std::vector<json> v(rows.begin(), rows.end());
    std::sort(v.begin(), v.end(), [](const json& a, const json& b) {
        return util::lower(a["vfolder"].get<std::string>()) < util::lower(b["vfolder"].get<std::string>());
    });
    return {{"folders", v}, {"trash", db::scalar("SELECT count(*) FROM emails WHERE purged_at IS NOT NULL")},
            {"total", db::scalar("SELECT count(*) FROM emails WHERE purged_at IS NULL")}};
}

// ---------------------------------------------------------------- dettaglio email
json headers_list(const std::vector<mime::Header>& hs) {
    json out = json::array();
    for (auto& h : hs) out.push_back({{"name", h.name}, {"value", util::sanitize_utf8(mime::hdecode(h.value))}});
    return out;
}

#include "stream.inc"

json email_detail(int64_t id) {
    json e = db::row("SELECT id, message_id, date, subject, from_addr, to_addrs, cc_addrs, bcc_addrs, reply_to, attachments, "
                     "raw_size, raw_sha256, lang, seen, flagged, imported_at, purged_at, preview FROM emails WHERE id=?", id);
    if (e.is_null()) throw HttpError(404, "email inesistente");
    e["date"] = e["date"].is_null() ? json(nullptr) : json(util::fmt_local(e["date"].get<int64_t>(), true));
    e["seen"] = e["seen"].get<int64_t>() != 0;
    e["flagged"] = e["flagged"].get<int64_t>() != 0;
    e["purged"] = !e["purged_at"].is_null();
    json parts = db::rows("SELECT id, path, 'leaf' AS kind, content_type, filename, disposition, content_id, size, is_attachment, "
                          "extract_status, extract_method, extract_error, text_lang, ocr, substr(text_content, 1, 200000) AS text "
                          "FROM parts WHERE email_id=? ORDER BY id", id);
    for (auto& p : parts) {
        p["is_attachment"] = p["is_attachment"].get<int64_t>() != 0;
        p["ocr"] = p["ocr"].get<int64_t>() != 0;
    }
    json locs = db::rows("SELECT l.vfolder, l.source_type, l.source_path, a.name AS account, l.folder, l.uid, l.remote_deleted_at, "
                         "l.hidden FROM email_locations l LEFT JOIN accounts a ON a.id=l.account_id WHERE email_id=? ORDER BY l.id", id);
    for (auto& l : locs) {
        l["hidden"] = l["hidden"].get<int64_t>() != 0;
        if (l["folder"].is_string()) l["folder"] = imap::utf7_decode(l["folder"].get<std::string>());
    }
    if (!e["purged"].get<bool>()) {
        MailView original(id); auto raw=original.view;
        mime::Part root = mime::parse(raw);
        e["headers"] = headers_list(root.headers);
        // il corpo è indicizzato direttamente: per le parti corpo si mostra il testo
        for (auto& p : parts) {
            if (p["text"].is_null() && p["extract_status"] == "done") {
                std::string path = p["path"].get<std::string>();
                root.walk([&](const mime::Part& x) {
                    if (x.kind == mime::Part::Leaf && x.path == path && x.content_type.rfind("text/", 0) == 0) {
                        auto excerpt=x; excerpt.body_end=std::min(x.body_end,x.body_start+1024*1024);
                        std::string t = mime::part_text(raw, excerpt);
                        if (x.content_type == "text/html") t = util::html_to_text(t);
                        p["text"] = util::truncate_utf8(util::sanitize_utf8(t), 200000);
                    }
                });
            }
        }
    } else {
        auto s = db::q("SELECT purged_headers FROM emails WHERE id=?", id);
        std::string h;
        if (s.step() && !s.null(0) && util::inflate(s.blob(0), h)) e["headers"] = headers_list(mime::parse_headers(h));
        else e["headers"] = json::array();
    }
    e["parts"] = parts;
    e["locations"] = locs;
    if (!e["seen"].get<bool>()) db::run("UPDATE emails SET seen=1 WHERE id=?", id);
    return e;
}

std::string linkify(const std::string& escaped) {
    std::string out;
    size_t i = 0;
    while (i < escaped.size()) {
        size_t a = escaped.find("http", i);
        if (a == std::string::npos) { out.append(escaped, i, std::string::npos); break; }
        bool ok = escaped.compare(a, 7, "http://") == 0 || escaped.compare(a, 8, "https://") == 0;
        if (!ok) { out.append(escaped, i, a - i + 4); i = a + 4; continue; }
        size_t e = a;
        while (e < escaped.size() && !isspace((unsigned char)escaped[e]) && escaped[e] != '<' && escaped.compare(e, 6, "&quot;") != 0) e++;
        out.append(escaped, i, a - i);
        std::string url = escaped.substr(a, e - a);
        out += "<a href=\"" + url + "\" target=\"_blank\" rel=\"noopener\">" + url + "</a>";
        i = e;
    }
    return out;
}

// sostituisce src="cid:..." con l'indirizzo della parte
std::string replace_cids(const std::string& html, const std::map<std::string, std::string>& cmap) {
    std::string out;
    out.reserve(html.size());
    size_t i = 0;
    while (true) {
        size_t a = i;
        size_t found = std::string::npos;
        while ((a = html.find_first_of("cC", a)) != std::string::npos) {
            if (util::istarts(std::string_view(html).substr(a), "cid:")) {
                // deve seguire src= o background= (con eventuali spazi e virgolette)
                size_t b = a;
                if (b > 0 && (html[b - 1] == '"' || html[b - 1] == '\'')) b--;
                while (b > 0 && isspace((unsigned char)html[b - 1])) b--;
                if (b > 0 && html[b - 1] == '=') {
                    b--;
                    while (b > 0 && isspace((unsigned char)html[b - 1])) b--;
                    std::string before = util::lower(html.substr(b >= 10 ? b - 10 : 0, b >= 10 ? 10 : b));
                    if (util::iends(before, "src") || util::iends(before, "background")) { found = a; break; }
                }
            }
            a++;
        }
        if (found == std::string::npos) { out.append(html, i, std::string::npos); break; }
        size_t e = found;
        while (e < html.size() && html[e] != '"' && html[e] != '\'' && html[e] != '>' && !isspace((unsigned char)html[e])) e++;
        std::string key = html.substr(found, e - found);
        out.append(html, i, found - i);
        auto it = cmap.find(key);
        if (it == cmap.end()) it = cmap.find("cid:<" + key.substr(4) + ">");
        if (it == cmap.end()) it = cmap.find(util::url_decode(key));
        out += it == cmap.end() ? key : it->second;
        i = e;
    }
    return out;
}

// Il percorso MIME della radice è vuoto. L'endpoint HTTP lo espone come parte 1.
static std::string inline_url(int64_t id, const mime::Part& part) {
    return "/api/emails/" + std::to_string(id) + "/parts/" +
           (part.path.empty() ? "1" : part.path) + "?inline=1";
}

static std::string preview_type(const mime::Part& part) {
    auto type=util::lower(part.content_type);
    if(type=="image/jpg" || type=="image/pjpeg") return "image/jpeg";
    if(type=="image/x-ms-bmp") return "image/bmp";
    if(type.rfind("image/",0)==0 && type.size()>6 &&
       type.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.+-",6)==std::string::npos) return type;
    static const std::map<std::string,std::string> extensions={
        {"jpg","jpeg"},{"jpeg","jpeg"},{"jpe","jpeg"},{"jfif","jpeg"},{"pjpeg","jpeg"},
        {"png","png"},{"apng","apng"},{"gif","gif"},{"webp","webp"},{"bmp","bmp"},
        {"ico","x-icon"},{"avif","avif"},{"svg","svg+xml"},{"svgz","svg+xml"},
        {"tif","tiff"},{"tiff","tiff"},{"jxl","jxl"},{"heic","heic"},{"heif","heif"},
        {"jp2","jp2"},{"cur","x-icon"},{"xbm","x-xbitmap"}};
    auto dot=part.filename.rfind('.');
    if(dot==std::string::npos) return {};
    auto it=extensions.find(util::lower(part.filename.substr(dot+1)));
    return it==extensions.end() ? "" : "image/"+it->second;
}

static void append_image_preview(std::string& out, int64_t id, const mime::Part& part, bool it) {
    if (part.kind == mime::Part::Message) return; // escludi le email allegate
    if (part.kind != mime::Part::Leaf) {
        for (const auto& child : part.children) append_image_preview(out, id, child, it);
        return;
    }
    if(preview_type(part).empty() || out.find(inline_url(id,part))!=std::string::npos) return;
    const auto name = util::html_escape(part.filename.empty() ? (it ? "Immagine" : "Image") : part.filename);
    out += "<figure style='margin:0 auto 1em;text-align:center'>"
           "<img loading='lazy' style='max-width:100%;height:auto' src='" + inline_url(id, part) +
           "' alt=\"" + name + "\"><figcaption style='font:13px system-ui;color:#666'>" +
           name + "</figcaption></figure>";
}

// Use the browser's preferred language, never a global setting shared by clients.
bool italian(const httplib::Request& req) {
    for (const auto& cookie : util::split(req.get_header_value("Cookie"), ';')) {
        auto pref = util::trim(cookie);
        if (pref == "ma_language=it") return true;
        if (pref == "ma_language=en") return false;
    }
    auto header = util::lower(req.get_header_value("Accept-Language"));
    double best = 0;
    bool it = false;
    for (auto item : util::split(header, ',')) {
        auto sep = item.find(';');
        auto lang = util::trim(item.substr(0,sep));
        double quality = 1;
        if (sep != std::string::npos) {
            auto param = util::trim(item.substr(sep+1));
            if (param.rfind("q=",0) == 0) quality = std::atof(param.c_str()+2);
        }
        if (!lang.empty() && quality > best && quality <= 1) {
            best = quality;
            it = lang == "it" || lang.rfind("it-",0) == 0;
        }
    }
    return it;
}

void email_html(int64_t id, bool remote, bool it, httplib::Response& res) {
    json e = db::row("SELECT purged_at, preview FROM emails WHERE id=?", id);
    if (e.is_null()) throw HttpError(404, "email inesistente");
    if (!e["purged_at"].is_null()) {
        res.set_header("Content-Security-Policy", "default-src 'none'; style-src 'unsafe-inline'");
        res.set_content("<meta charset=\"utf-8\"><div style=\"font-family:system-ui,sans-serif;color:#555;padding:16px\">"
                        + std::string(it ? "<p><b>Email nel cestino locale.</b> Allegati e contenuto sono stati eliminati per liberare spazio; "
                        "restano i dati per riconoscerla e per non riscaricarla dal server.</p><p style=\"color:#888\">Anteprima: " :
                        "<p><b>Message in local trash.</b> Attachments and body have been removed to free space. "
                        "Identifying information was kept to prevent downloading it again.</p><p>Preview: ") +
                            util::html_escape(e.value("preview", "")) + "…</p></div>",
                        "text/html; charset=utf-8");
        return;
    }
    MailView original(id); auto raw=original.view;
    mime::Part root = mime::parse(raw);
    auto [plain, html] = mime::body_parts(root);
    std::string out;
    bool clipped=false;
    auto preview=[&](mime::Part part){
        if(part.body_end-part.body_start>8*1024*1024){
            part.body_end=part.body_start+8*1024*1024;
            clipped=true;
        }
        return mime::part_text(raw,part);
    };
    if (html) {
        std::map<std::string, std::string> cmap;
        root.walk([&](const mime::Part& n) {
            if (n.kind != mime::Part::Leaf) return;
            std::string url = inline_url(id, n);
            if (!n.content_id.empty()) cmap["cid:" + n.content_id] = url;
            if (!n.content_location.empty()) cmap[n.content_location] = url;
        });
        out = replace_cids(util::sanitize_utf8(preview(*html)), cmap);
        if (util::lower(out.substr(0, 4096)).find("<meta charset") == std::string::npos) out = "<meta charset=\"utf-8\">" + out;
    } else if (auto text = plain ? preview(*plain) : std::string{}; text.find_first_not_of(" \t\r\n") != std::string::npos) {
        out = "<meta charset=\"utf-8\"><pre style=\"white-space:pre-wrap;font-family:system-ui,sans-serif;font-size:14px\">" +
              linkify(util::html_escape(util::sanitize_utf8(text))) + "</pre>";
    }
    if(clipped) out=std::string(it?"<p>Anteprima parziale. Scarica il file EML per leggere tutto.</p>":"<p>Partial preview. Download the EML for the full message.</p>")+out;
    append_image_preview(out,id,root,it);
    if(out.empty()) out=it ? "<p>(nessun corpo testuale)</p>" : "<p>(no text body)</p>";
    std::string img = remote ? "* data: blob:" : "'self' data:";
    res.set_header("Content-Security-Policy", "default-src 'none'; img-src " + img + "; style-src 'unsafe-inline' " +
                                                  (remote ? "*" : "") + "; font-src data:; base-uri 'none'; form-action 'none'");
    res.set_header("X-Content-Type-Options", "nosniff");
    res.set_content(out, "text/html; charset=utf-8");
}



void email_part(int64_t id, const std::string& path, bool inline_, httplib::Response& res, bool preview=false) {
    auto mapped=std::make_shared<MailView>(id);
    auto raw=mapped->view;
    mime::Part root = mime::parse(raw);
    const mime::Part* found = nullptr;
    root.walk([&](const mime::Part& p) {
        if (!found && p.kind == mime::Part::Leaf && (p.path == path || (p.path.empty() && path == "1"))) found = &p;
    });
    if (!found) throw HttpError(404, "parte inesistente");

    std::string ct = found->content_type.empty() ? "application/octet-stream" : found->content_type;
    std::string fn = found->filename.empty() ? "parte-" + path : found->filename;
    if(preview) {
        if(found->body_end-found->body_start>settings.max_extract_bytes*2)throw HttpError(413,"Preview size limit");
        auto data=mime::part_bytes(raw,*found);
        res.set_header("Cache-Control","private, no-store");
        res.set_header("X-Content-Type-Options","nosniff");
        res.set_header("Content-Disposition","inline; filename=preview.pdf");
        res.set_content(extract::document_pdf(ct,fn,data),"application/pdf");
        return;
    }
    const auto image=preview_type(*found);
    if(inline_ && !image.empty()) ct=image;
    bool safe=inline_ && (!image.empty() || ct=="application/pdf" || ct=="text/plain");
    if (ct.rfind("text/", 0) == 0 && !found->charset.empty()) ct += "; charset=" + found->charset;
    res.set_header("Content-Disposition", content_disposition(safe ? "inline" : "attachment", fn));
    res.set_header("X-Content-Type-Options", "nosniff");
    res.set_header("Content-Security-Policy", image.empty() ? "default-src 'none'; img-src 'self'" :
                   "sandbox; default-src 'none'; img-src data:; style-src 'unsafe-inline'");
    auto body=raw.substr(found->body_start,found->body_end-found->body_start);
    auto type=safe ? ct : "application/octet-stream";
    if(!body.empty() && (found->cte=="base64" || found->cte=="quoted-printable" ||
       found->cte=="uuencode" || found->cte=="x-uuencode" || found->cte=="x-uue")){
        auto decoded=std::make_shared<MailView>(body,found->cte);
        mapped_reply(res,decoded,decoded->view,type);
    }else if(!body.empty() && (found->cte.empty() || found->cte=="7bit" || found->cte=="8bit" || found->cte=="binary"))
        mapped_reply(res,mapped,body,type);
    else res.set_content(mime::part_bytes(raw,*found),type);
}

// ---------------------------------------------------------------- importazione
struct Root { std::string id, label; fs::path path; };

std::vector<Root> import_roots() {
    std::vector<Root> out;
    for (auto& r : settings.import_roots) out.push_back({r.id, r.label, r.path});
    return out;
}

fs::path resolve_import(const std::string& root_id, const std::string& rel) {
    for (auto& r : import_roots()) {
        if (r.id != root_id) continue;
        std::error_code ec;
        fs::path base = fs::weakly_canonical(r.path, ec);
        std::string clean = util::replace_all(rel, "\\", "/");
        while (!clean.empty() && clean[0] == '/') clean.erase(0, 1);
        fs::path p = fs::weakly_canonical(base / util::u8path(clean), ec);
#ifdef _WIN32
        std::wstring b = base.wstring(), q = p.wstring();
        auto low = [](std::wstring s) { for (auto& c : s) c = towlower(c); return s; };
        b = low(b);
        q = low(q);
        if (!b.empty() && b.back() != L'\\') b += L'\\';
        if (q + L"\\" != b && q.rfind(b, 0) != 0) throw HttpError(400, "percorso non valido");
#else
        auto suffix=p.lexically_relative(base);
        if(ec || suffix.empty() || *suffix.begin()=="..") throw HttpError(400,"percorso non valido");
#endif
        return p;
    }
    throw HttpError(404, "cartella di import non configurata");
}

// ---------------------------------------------------------------- account
const std::map<std::string, std::pair<std::string, int>> PROVIDERS = {{"gmail", {"imap.gmail.com", 993}},
                                                                     {"office365", {"outlook.office365.com", 993}}};

json public_account(json a) {
    json d = json::object();
    for (auto k : {"id", "name", "provider", "host", "port", "username", "auth_type", "folders_exclude", "last_sync_at",
                   "retention_mode","retention_days","retention_scope","last_error", "created_at","sync_minutes","sync_range","cert_path"})
        d[k] = a[k];
    for (auto k : {"use_ssl", "tls_verify", "enabled","auto_filters"}) d[k] = a[k].get<int64_t>() != 0;
    if (a["takeout_at"].is_number() && a["sync_cursor"].is_number())
        d["takeout_cursor_at"]=a["sync_cursor"];
    d["security"]=a["starttls"]==1?"starttls":(a["use_ssl"]==1?"tls":"none");
    d["has_password"] = !a["secret_enc"].is_null();
    d["authorized"] = !a["oauth_enc"].is_null();
    return d;
}

struct AccVals { std::string host; int port; std::string auth_type, security, cert; int minutes; std::string range; };

AccVals acc_values(const json& r) {
    if ((r.contains("retention_mode") && r["retention_mode"]!="trash" && r["retention_mode"]!="permanent") ||
        (r.contains("retention_days") && (!r["retention_days"].is_number_integer() ||
         r["retention_days"]<0 || r["retention_days"]>36500)) ||
        (r.contains("retention_scope") && r["retention_scope"]!="manual" && r["retention_scope"]!="automatic" && r["retention_scope"]!="all"))
        throw HttpError(400,"Pulizia IMAP non valida");
    std::string prov = r.value("provider", "generic");
    auto p = PROVIDERS.find(prov);
    std::string host = r.contains("host") && r["host"].is_string() ? util::trim(r["host"].get<std::string>()) : "";
    if (host.empty() && p != PROVIDERS.end()) host = p->second.first;
    if (host.empty()) throw HttpError(400, "host obbligatorio");
    int port = r.contains("port") && r["port"].is_number() ? r["port"].get<int>() : 0;
    auto security=r.value("security",r.value("use_ssl",true)?"tls":"none");
    if (security!="none" && security!="tls" && security!="starttls") throw HttpError(400,"sicurezza non valida");
    if (!port) port = security=="tls"?993:143;
    if (port<1 || port>65535 || host.find_first_of("/?#@ \\\r\n\t")!=std::string::npos) throw HttpError(400,"server o porta non validi");
    auto minutes=r.value("sync_minutes",0);
    if (minutes<0 || minutes>10080) throw HttpError(400,"intervallo non valido");
    auto cert=util::trim(r.value("cert_path",""));
    std::string at = r.value("auth_type", "password");
    if (at!="password" && at!="oauth2_ms" && at!="external" && at!="scram") throw HttpError(400,"autenticazione non valida");
    if (at=="oauth2_ms" && prov!="office365") throw HttpError(400,"OAuth2 richiede Microsoft 365");
    if (security=="none" && (at=="oauth2_ms" || at=="external")) throw HttpError(400,"TLS obbligatorio");
    if (at=="external" && !util::iends(cert,".p12") && !util::iends(cert,".pfx")) throw HttpError(400,"certificato P12 o PFX richiesto");
    auto range=r.value("sync_range","last");
    if (range!="last" && range!="all" && range!="24h" && range!="7d" && range!="30d") throw HttpError(400,"intervallo non valido");
    return {host, port, at, security, cert, minutes,range};
}

std::string jstr(const json& j, const char* k) {
    return j.contains(k) && j[k].is_string() ? j[k].get<std::string>() : std::string();
}

bool has_selection(const json& b) {
    return (b.contains("email_ids") && b["email_ids"].is_array() && !b["email_ids"].empty()) ||
           (b.contains("search") && b["search"].is_object());
}

// ---------------------------------------------------------------- esportazioni
bool export_name_ok(const std::string& n) {
    if (n.find('/') != std::string::npos || n.find('\\') != std::string::npos || n.find("..") != std::string::npos) return false;
    return n.rfind("mailarchive-", 0) == 0 || n.rfind("selezione-", 0) == 0 || n.rfind("filtro-", 0) == 0;
}

void serve_file(httplib::Response& res, const fs::path& p, const std::string& mime_type, const std::string& name) {
    std::error_code ec;
    uint64_t size = fs::file_size(p, ec);
    if (ec) throw HttpError(404, "file inesistente");
    res.set_header("Content-Disposition", content_disposition("attachment", name));
    auto path = std::make_shared<fs::path>(p);
    res.set_content_provider(size, mime_type, [path](size_t offset, size_t length, httplib::DataSink& sink) {
        FILE* f = open_path(*path, "rb");
        if (!f) return false;
        _fseeki64(f, (long long)offset, SEEK_SET);
        std::vector<char> buf(std::min<size_t>(length, 1 << 20));
        size_t n = fread(buf.data(), 1, buf.size(), f);
        fclose(f);
        if (n == 0) return false;
        sink.write(buf.data(), n);
        return true;
    });
}

void setup(httplib::Server& svr) {
    // protezione facoltativa con password (Basic)
    if (!settings.web_password.empty()) {
        svr.set_pre_routing_handler([](const httplib::Request& req, httplib::Response& res) {
            std::string a = req.get_header_value("Authorization");
            if (util::istarts(a, "Basic ")) {
                std::string d = util::b64_decode(a.substr(6));
                size_t c = d.find(':');
                if (c != std::string::npos && d.substr(c + 1) == settings.web_password) return httplib::Server::HandlerResponse::Unhandled;
            }
            res.status = 401;
            res.set_header("WWW-Authenticate", "Basic realm=\"Mail Archiver\"");
            res.set_content("autenticazione richiesta", "text/plain; charset=utf-8");
            return httplib::Server::HandlerResponse::Handled;
        });
    }

    // pagine
    auto serve_ui = [](const std::string& path, httplib::Response& res) {
        for (const UiFile* f = UI_FILES; f->path; f++) {
            if (path == f->path) {
                res.set_content(reinterpret_cast<const char*>(f->data), f->size, f->mime);
                res.set_header("Cache-Control", "no-cache");
                return true;
            }
        }
        return false;
    };
    svr.Get("/", [serve_ui](const httplib::Request& req, httplib::Response& res) {
        res.set_header("Vary", "Accept-Language, Cookie");
        res.set_header("Content-Language", italian(req) ? "it" : "en");
        serve_ui(italian(req) ? "/index.html" : "/index.en.html", res);
    });
    svr.Get(R"(/static/(.+))", [serve_ui](const httplib::Request& req, httplib::Response& res) {
        if (!serve_ui("/" + req.matches[1].str(), res)) res.status = 404;
    });

    // ricerca
    svr.Get("/api/addresses",wrap([](const httplib::Request& req,httplib::Response& res) {
        auto role=qparam(req,"role"), sort=qparam(req,"sort","count"), dir=qparam(req,"dir","desc");
        int page=std::stoi(qparam(req,"page","1"));
        if ((role!="all" && role!="sender" && role!="recipient") || page<1 ||
            (sort!="address" && sort!="count") || (dir!="asc" && dir!="desc"))
            throw HttpError(400,"valore non valido");
        res.set_header("Cache-Control","no-store");
        auto group=qparam(req,"group","address");
        if (group!="address" && group!="domain") throw HttpError(400,"valore non valido");
        auto domain=util::trim(qparam(req,"domain"));
        if (!domain.empty() && (group!="address" || domain.find('@')!=std::string::npos))
            throw HttpError(400,"valore non valido");
        int key=role=="all" ? addresses::combined_role(group=="domain") :
                              addresses::role_id(role=="recipient",group=="domain");
        addresses::Directory directory{key,util::trim(qparam(req,"q")),sort=="address",dir=="desc",group=="domain",domain};
        if (qparam(req,"format")!="csv") {
            send_json(res,directory.list(page));
            return;
        }
        bool it=italian(req);
        std::string file=role=="all" ? (it?"indirizzi.csv":"addresses.csv") : role=="recipient" ? (it?"destinatari.csv":"recipients.csv") : (it?"mittenti.csv":"senders.csv");
        if (!domain.empty()) file=util::safe_filename(domain)+"-"+file;
        if (directory.domains) file=(it?"domini-":"domains-")+file;
        res.set_header("Content-Disposition",content_disposition("attachment",file));
        res.set_chunked_content_provider("text/csv; charset=utf-8",
            [directory,it](size_t,httplib::DataSink& sink) {
                try {
                    // One read snapshot, streamed in bounded chunks even for large archives.
                    auto rows=directory.rows(-1,0);
                    std::string buf="\xEF\xBB\xBF";
                    if (directory.domains) buf+=it?"Dominio,Email\r\n":"Domain,Emails\r\n";
                    else buf+=it?"Indirizzo,Email\r\n":"Address,Emails\r\n";
                    while (rows.step()) {
                        auto email=rows.str(0);
                        // Avoid spreadsheet formulas in untrusted message headers.
                        if (email.find_first_of("=+-@\t\r\n")==0) email.insert(0,"'");
                        buf+="\""+util::replace_all(email,"\"","\"\"")+"\","+std::to_string(rows.i64(1))+"\r\n";
                        if (buf.size()>=65536) {
                            if (!sink.write(buf.data(),buf.size())) return false;
                            buf.clear();
                        }
                    }
                    if (!buf.empty() && !sink.write(buf.data(),buf.size())) return false;
                    sink.done();
                    return true;
                } catch (const std::exception& e) { LOG("CSV: "<<e.what()); return false; }
            });
    }));
    svr.Post("/api/search", wrap([](const httplib::Request& req, httplib::Response& res) {
        json b = body(req);
        try {
            send_json(res, search::search(b, qparam(req, "count", "1") != "0"));
        } catch (const std::exception& e) {
            throw HttpError(400, std::string("ricerca non valida: ") + e.what());
        }
    }));
    svr.Post("/api/search/count", wrap([](const httplib::Request& req, httplib::Response& res) {
        json b = body(req);
        try {
            send_json(res, {{"total", search::count(b)}});
        } catch (const std::exception& e) {
            throw HttpError(400, std::string("ricerca non valida: ") + e.what());
        }
    }));
    svr.Get("/api/stats", wrap([](const httplib::Request&, httplib::Response& res) {
        std::error_code ec;
        fs::path dbp = settings.data_dir / L"archivio.sqlite";
        fs::path wal = settings.data_dir / L"archivio.sqlite-wal";
        int64_t dbb = int64_t(fs::file_size(dbp, ec));
        uint64_t w = fs::file_size(wal, ec);
        if (!ec) dbb += int64_t(w);
        send_json(res, {{"emails", db::scalar("SELECT count(*) FROM emails WHERE purged_at IS NULL")},
                        {"trash", db::scalar("SELECT count(*) FROM emails WHERE purged_at IS NOT NULL")},
                        {"raw_bytes", db::scalar("SELECT coalesce(sum(raw_size),0) FROM emails WHERE purged_at IS NULL")},
                        {"pending", db::scalar("SELECT count(*) FROM parts WHERE extract_status='pending'")},
                        {"running", db::scalar("SELECT count(*) FROM parts WHERE extract_status='running'")},
                        {"errors", db::scalar("SELECT count(*) FROM parts WHERE extract_status='error'")},
                        {"db_bytes", dbb}});
    }));
    svr.Get("/api/index/progress", wrap([](const httplib::Request&, httplib::Response& res) { send_json(res, index_progress()); }));
    svr.Get("/api/index/ocr", wrap([](const httplib::Request& req, httplib::Response& res) {
        int page=std::stoi(qparam(req,"page","1"));
        if(page<1) throw HttpError(400,"pagina non valida");
        auto data=archive::ocr_parts(page,qparam(req,"type"),qparam(req,"office")=="true");
        for(auto& row:data["items"])
            for(auto key:{"date","extracted_at"})
                if(row[key].is_number()) row[key]=util::fmt_iso_utc(row[key].get<int64_t>());
        res.set_header("Cache-Control","no-store");
        send_json(res,data);
    }));
    svr.Get("/api/index/empty", wrap([](const httplib::Request& req, httplib::Response& res) {
        int page=std::stoi(qparam(req,"page","1"));
        if(page<1) throw HttpError(400,"pagina non valida");
        auto data=archive::empty_parts(page,qparam(req,"type"));
        bool it=italian(req);
        for(auto& row:data["items"]) {
            auto status=row["extract_status"];
            row["category"]=status=="error" ? (it?"In errore":"Failed") :
                            status=="skipped" ? (it?"Saltata":"Skipped") :
                            (it?"Nessun testo estratto":"No text extracted");
            localize(req,row,"extract_error");
            if(row["date"].is_number()) row["date"]=util::fmt_iso_utc(row["date"].get<int64_t>());
        }
        res.set_header("Cache-Control","no-store");
        send_json(res,data);
    }));
    svr.Get("/api/index/errors", wrap([](const httplib::Request& req, httplib::Response& res) {
        // Preserve the array response for older clients that only request a limit.
        const bool paged=req.has_param("page") || req.has_param("type");
        int page=std::stoi(qparam(req,"page","1"));
        if(page<1) throw HttpError(400,"pagina non valida");
        int64_t limit=paged ? 100 : std::clamp<int64_t>(std::stoll(qparam(req,"limit","500")),1,5000);
        auto type=qparam(req,"type");
        auto rows=db::rows("SELECT p.id,p.email_id,p.path,p.filename,p.content_type,p.size,p.extract_error,"
                           "e.subject,e.from_addr,e.date FROM parts p JOIN emails e ON e.id=p.email_id "
                           "WHERE p.extract_status='error' AND (?='' OR p.content_type=?) "
                           "ORDER BY p.id DESC LIMIT ? OFFSET ?",type,type,limit+1,(page-1)*limit);
        bool more=rows.size()>size_t(limit);
        if(more) rows.erase(size_t(limit));
        for(auto& row:rows) {
            row["category"]=diagnostic(req,extract::error_category(row["extract_error"].is_string()
                ? row["extract_error"].get<std::string>() : ""));
            localize(req,row,"extract_error");
            if(row["date"].is_number()) row["date"]=util::fmt_iso_utc(row["date"].get<int64_t>());
        }
        res.set_header("Cache-Control","no-store");
        if(!paged) { send_json(res,rows); return; }
        auto types=db::rows("SELECT content_type,count(*) AS n FROM parts WHERE extract_status='error' "
                            "GROUP BY content_type ORDER BY n DESC,content_type");
        std::map<std::string,int64_t> categories;
        auto reasons=db::q("SELECT extract_error,count(*) FROM parts WHERE extract_status='error' "
                           "AND (?='' OR content_type=?) GROUP BY extract_error",type,type);
        while(reasons.step())
            categories[diagnostic(req,extract::error_category(reasons.str(0)))]+=reasons.i64(1);
        send_json(res,{{"items",rows},{"more",more},{"page",page},{"types",types},{"categories",categories}});
    }));
    svr.Get("/api/folders", wrap([](const httplib::Request&, httplib::Response& res) { send_json(res, folders_list()); }));

    // email
    svr.Get(R"(/api/emails/(\d+))", wrap([](const httplib::Request& req, httplib::Response& res) { send_json(res, email_detail(id_param(req))); }));
    svr.Get(R"(/api/emails/(\d+)/html)", wrap([](const httplib::Request& req, httplib::Response& res) {
        email_html(id_param(req), qparam(req, "remote", "0") == "1", italian(req), res);
    }));
    svr.Get(R"(/api/emails/(\d+)/eml)", wrap([](const httplib::Request& req, httplib::Response& res) {
        int64_t id = id_param(req);
        auto mapped=std::make_shared<MailView>(id);
        std::string subj = db::row("SELECT subject FROM emails WHERE id=?", id).value("subject", "");
        res.set_header("Content-Disposition", content_disposition("attachment", std::to_string(id) + "-" + archive::safe_name(subj.empty() ? "email" : subj, 80) + ".eml"));
        mapped_reply(res,mapped,mapped->view,"message/rfc822");
    }));
    svr.Get(R"(/api/emails/(\d+)/source)", wrap([](const httplib::Request& req, httplib::Response& res) {
        auto raw=std::make_shared<MailView>(id_param(req));
        res.set_header("X-Content-Type-Options", "nosniff");
        mapped_reply(res,raw,raw->view,util::valid_utf8(raw->view)?"text/plain; charset=utf-8":"text/plain; charset=windows-1252");
    }));
    svr.Get(R"(/api/emails/(\d+)/parts/([^/]+))", wrap([](const httplib::Request& req, httplib::Response& res) {
        email_part(id_param(req), util::url_decode(req.matches[2].str()), qparam(req, "inline", "0") == "1", res, qparam(req,"preview","0")=="1");
    }));
    svr.Post("/api/emails/flags", wrap([](const httplib::Request& req, httplib::Response& res) {
        json b = body(req);
        db::Tx tx;
        for (auto& x : b.value("ids", json::array())) {
            int64_t id = x.get<int64_t>();
            if (b.contains("seen") && b["seen"].is_boolean()) db::run("UPDATE emails SET seen=? WHERE id=?", b["seen"].get<bool>(), id);
            if (b.contains("flagged") && b["flagged"].is_boolean()) db::run("UPDATE emails SET flagged=? WHERE id=?", b["flagged"].get<bool>(), id);
        }
        tx.commit();
        send_json(res, {{"ok", true}});
    }));

    // importazione
    svr.Get("/api/import/roots", wrap([](const httplib::Request&, httplib::Response& res) {
        json out = json::array();
        for (auto& r : import_roots()) out.push_back({{"id", r.id}, {"label", r.label}});
        send_json(res, out);
    }));
    svr.Get("/api/import/browse", wrap([](const httplib::Request& req, httplib::Response& res) {
        std::string rel = qparam(req, "path");
        fs::path p = resolve_import(qparam(req, "root"), rel);
        std::error_code ec;
        if (!fs::is_directory(p, ec)) throw HttpError(400, "non è una cartella");
        std::vector<json> out;
        for (auto it = fs::directory_iterator(p, fs::directory_options::skip_permission_denied, ec); !ec && it != fs::directory_iterator();
             it.increment(ec)) {
            std::error_code e2;
#ifdef _WIN32
            std::wstring fnw = it->path().filename().wstring();
            DWORD attr = GetFileAttributesW(it->path().wstring().c_str());
            if (attr != INVALID_FILE_ATTRIBUTES && (attr & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) continue;
#else
            auto fnw=util::widen(it->path().filename().string());
            if(fnw.empty() || fnw[0]==L'.') continue;
#endif
            bool dir = it->is_directory(e2);
            json x = {{"name", util::narrow(fnw)}, {"dir", dir}, {"size", nullptr}};
            if (!dir) x["size"] = int64_t(it->file_size(e2));
            out.push_back(x);
        }
        std::sort(out.begin(), out.end(), [](const json& a, const json& b) {
            if (a["dir"] != b["dir"]) return a["dir"].get<bool>();
            return util::lower(a["name"].get<std::string>()) < util::lower(b["name"].get<std::string>());
        });
        std::string clean = util::replace_all(rel, "\\", "/");
        while (!clean.empty() && clean.front() == '/') clean.erase(0, 1);
        while (!clean.empty() && clean.back() == '/') clean.pop_back();
        send_json(res, {{"path", clean}, {"entries", out}});
    }));
    svr.Post("/api/import/path", wrap([](const httplib::Request& req, httplib::Response& res) {
        json b = body(req);
        std::string root = jstr(b, "root"), rel = jstr(b, "path");
        fs::path p = resolve_import(root, rel);
        std::error_code ec;
        if (!fs::exists(p, ec)) throw HttpError(404, "percorso inesistente");
        std::string label;
        for (auto& r : import_roots()) if (r.id == root) label = r.label;
        std::string clean = util::replace_all(rel, "\\", "/");
        while (!clean.empty() && clean.back() == '/') clean.pop_back();
        std::string base = clean.empty() ? util::path_u8(fs::path(util::u8path(label)).filename()) : clean.substr(clean.rfind('/') + 1);
        std::string vf = jstr(b, "vfolder");
        bool explicit_ = !util::trim(vf).empty();
        vf = explicit_ ? store::norm_folder(vf) : "Import/" + (base.empty() ? std::string("file") : base);
        json params={{"cache_stream",b.value("cache_stream",false)},{"path",util::path_u8(p)},{"vfolder",vf},{"explicit_vfolder",explicit_},{"display",label+"/"+clean}};
        db::Tx tx;
        if (b.contains("gmail_account_id") && !b["gmail_account_id"].is_null()) {
            auto aid=b.at("gmail_account_id").get<int64_t>();
            auto account=db::row("SELECT username,host FROM accounts WHERE id=? AND provider='gmail'",aid);
            if(account.is_null() || !b.value("takeout_complete",false)) throw HttpError(400,"Gmail / Takeout");
            if(db::scalar("SELECT count(*) FROM jobs WHERE status IN ('queued','running','paused','pausing') AND "
                "((type='imap_sync' AND json_extract(params,'$.account_id')=?) OR json_extract(params,'$.gmail_account_id')=?)",aid,aid))
                throw HttpError(409,"Gmail: account busy");
            params["gmail_account_id"]=aid;
            params["gmail_identity"]=account;
            auto since=jstr(b,"takeout_date");
            if(!since.empty()){
                int64_t t;
                if(!util::parse_iso(since,t)||t<=0||t>util::now()) throw HttpError(400,"Takeout: invalid date");
                params["takeout_start"]=t;
            }
        }
        auto jid=jobs::enqueue("import_path",params);
        tx.commit();
        send_json(res, {{"job_id", jid}});
    }));

    // account IMAP
    svr.Get("/api/accounts", wrap([](const httplib::Request& req, httplib::Response& res) {
        json out = json::array();
        for (auto& a : db::rows("SELECT * FROM accounts ORDER BY name")) out.push_back(public_account(a));
        for (auto& row : out) localize(req,row,"last_error");
        send_json(res, out);
    }));
    svr.Post(R"(/api/accounts/(\d+)/takeout)",wrap([](const httplib::Request& req,httplib::Response& res){
        const auto aid=std::stoll(req.matches[1].str());
        auto b=body(req);
        auto folder=store::norm_folder(jstr(b,"folder"));
        db::Tx tx;
        auto account=db::row("SELECT username,host,port,coalesce(takeout_at,0) AS takeout_at,coalesce(sync_cursor,0) AS sync_cursor,coalesce(last_sync_at,0) AS last_sync_at FROM accounts WHERE id=? AND provider='gmail'",int64_t(aid));
        if(account.is_null() || account["username"]!=jstr(b,"username") || folder.empty())throw HttpError(400,"Gmail / Takeout");
        if(db::scalar("SELECT count(*) FROM jobs WHERE status IN ('queued','running','paused','pausing') AND "
            "((type='imap_sync' AND json_extract(params,'$.account_id')=?) OR json_extract(params,'$.gmail_account_id')=?)",int64_t(aid),int64_t(aid)))
            throw HttpError(409,"Gmail: account busy");
        json p={{"gmail_account_id",aid},{"identity",account},{"folder",folder}};
        if(b.contains("preview")){
            auto id=b.at("preview").get<int64_t>();
            auto row=db::row("SELECT params FROM jobs WHERE id=? AND type='takeout_link' AND status='done' AND created_at>=?",id,util::now()-3600);
            if(!b.value("confirm",false)||id<=0||row.is_null()||row.at("params")!=p)
                throw HttpError(409,"Takeout: repeat preview");
            p["preview"]=id;
            auto date=jstr(b,"since");
            if(!date.empty()){
                int64_t t;
                if(!util::parse_iso(date,t)||t<=0||t>util::now())throw HttpError(400,"Takeout: invalid date");
                p["since"]=t;
            }
        }
        auto jid=jobs::enqueue("takeout_link",p);
        tx.commit();
        send_json(res,{{"job_id",jid}});
    }));
    svr.Post("/api/accounts/discover", wrap([](const httplib::Request& req,httplib::Response& res){
        auto b=body(req);
        auto host=util::lower(util::trim(jstr(b,"host")));
        auto domain=util::lower(util::trim(jstr(b,"domain")));
        if (host.empty() && !domain.empty()) {
            send_json(res,imap::discover_domain(domain));
            return;
        }
        if (host.empty() || host.size()>253 || host.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-")!=std::string::npos)
            throw HttpError(400,"server o porta non validi");
        send_json(res,imap::discover(host));
    }));
    svr.Post("/api/accounts", wrap([](const httplib::Request& req, httplib::Response& res) {
        json b = body(req);
        auto v = acc_values(b);
        std::string name = util::trim(jstr(b, "name")), user = util::trim(jstr(b, "username")), pw = jstr(b, "password");
        if (name.empty() || user.empty()) throw HttpError(400, "nome e utente sono obbligatori");
        if (db::scalar("SELECT count(*) FROM accounts WHERE name=?", name)) throw HttpError(400, "esiste già un account con questo nome");
        db::run("INSERT INTO accounts(name, provider, host, port, use_ssl, tls_verify, username, auth_type, secret_enc, folders_exclude, "
                "enabled, created_at,starttls,cert_path,sync_minutes,next_check,sync_range,auto_filters,retention_days,retention_scope,retention_mode) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
                name, b.value("provider", "generic"), v.host, v.port, v.security=="tls", b.value("tls_verify", true), user,
                v.auth_type, pw.empty() ? std::optional<std::string>() : std::optional<std::string>(util::dpapi_protect(pw)),
                jstr(b, "folders_exclude"), b.value("enabled", true), util::now(),v.security=="starttls",v.cert,v.minutes,util::now()+60*v.minutes,v.range,
                v.minutes>0 && b.value("enabled",true) && b.contains("auto_filters") && b["auto_filters"]==true,
                b.value("retention_days",0), b.value("retention_scope","automatic"), b.value("retention_mode","trash"));
        send_json(res, public_account(db::row("SELECT * FROM accounts WHERE id=?", db::last_id())));
    }));
    svr.Put(R"(/api/accounts/(\d+))", wrap([](const httplib::Request& req, httplib::Response& res) {
        json b = body(req);
        int64_t id = id_param(req);
        auto v = acc_values(b);
        db::Tx tx;
        db::run("UPDATE accounts SET takeout_at=NULL,sync_cursor=NULL,last_sync_at=NULL WHERE id=? AND "
                "(host<>? OR username<>? OR provider<>?)",id,v.host,util::trim(jstr(b,"username")),b.value("provider","generic"));
        if(db::scalar("SELECT changes()"))db::run("DELETE FROM account_folders WHERE account_id=?",id);
        db::run("UPDATE accounts SET name=?, provider=?, host=?, port=?, use_ssl=?, tls_verify=?, username=?, auth_type=?, "
                "folders_exclude=?, enabled=?,starttls=?,cert_path=?,sync_minutes=?,next_check=?,sync_range=?,auto_filters=?,retention_days=?,retention_scope=?,retention_mode=? WHERE id=?",
                util::trim(jstr(b, "name")), b.value("provider", "generic"), v.host, v.port, v.security=="tls",
                b.value("tls_verify", true), util::trim(jstr(b, "username")), v.auth_type, jstr(b, "folders_exclude"),
                b.value("enabled", true),v.security=="starttls",v.cert,v.minutes,util::now()+60*v.minutes,v.range,
                v.minutes>0 && b.value("enabled",true) && b.contains("auto_filters") && b["auto_filters"]==true,
                b.value("retention_days",0), b.value("retention_scope","automatic"), b.value("retention_mode","trash"),id);
        if (!jstr(b, "password").empty()) db::run("UPDATE accounts SET secret_enc=? WHERE id=?", util::dpapi_protect(jstr(b, "password")), id);
        tx.commit();
        send_json(res, {{"ok", true}});
    }));
    svr.Delete(R"(/api/accounts/(\d+))", wrap([](const httplib::Request& req, httplib::Response& res) {
        db::run("DELETE FROM accounts WHERE id=?", id_param(req));
        send_json(res, {{"ok", true}});
    }));
    svr.Post(R"(/api/accounts/(\d+)/test)", wrap([](const httplib::Request& req, httplib::Response& res) {
        try {
            send_json(res, {{"ok", true}, {"folders", imap::test_account(imap::load_account(id_param(req)))}});
        } catch (const std::exception& e) {
            send_json(res, {{"ok", false}, {"error", diagnostic(req,e.what())}});
        }
    }));
    svr.Post(R"(/api/accounts/(\d+)/sync)", wrap([](const httplib::Request& req, httplib::Response& res) {
        json b = body(req);
        json params = {{"account_id", id_param(req)}};
        for (auto k : {"date_from", "date_to"}) {
            std::string v = jstr(b, k);
            if (v.empty()) continue;
            int64_t t;
            if (!util::parse_iso(v, t)) throw HttpError(400, "data non valida: " + v);
            params[k] = v;
        }
        if(b.value("reconcile",false)) params["reconcile"]=true;
        if (b.value("full",false))params["full"]=true;
        auto job=jobs::queue_sync(params,false);
        if (!job) throw HttpError(409,"sincronizzazione già in corso");
        send_json(res, {{"job_id", job}});
    }));
    svr.Post(R"(/api/accounts/(\d+)/delete)", wrap([](const httplib::Request& req, httplib::Response& res) {
        json b = body(req);
        if (!has_selection(b) && jstr(b, "date_from").empty() && jstr(b, "date_to").empty())
            throw HttpError(400, "specificare email selezionate, una ricerca o un intervallo di date");
        std::string mode = b.value("mode", "trash");
        if (mode != "trash" && mode != "permanent") throw HttpError(400, "modalità non valida");
        b["account_id"] = id_param(req);
        if (b.contains("search") && b["search"].is_object()) b["selection_count"] = search::count(b["search"]);
        send_json(res, {{"job_id", jobs::enqueue("imap_delete", b)}});
    }));
    svr.Post(R"(/api/accounts/(\d+)/oauth/start)", wrap([](const httplib::Request& req, httplib::Response& res) {
        json d;
        try {
            d = imap::ms_device_start(id_param(req));
        } catch (const std::exception& e) {
            throw HttpError(400, e.what());
        }
        send_json(res, {{"user_code", d["user_code"]}, {"verification_uri", d["verification_uri"]}, {"device_code", d["device_code"]},
                        {"interval", d.value("interval", 5)}, {"message", d.value("message", "")}});
    }));
    svr.Post(R"(/api/accounts/(\d+)/oauth/poll)", wrap([](const httplib::Request& req, httplib::Response& res) {
        json b = body(req);
        json r = imap::ms_device_poll(id_param(req), jstr(b, "device_code"));
        if (r["status"] == "error") throw HttpError(400, r.value("error", "errore"));
        if (r["status"] == "ok") db::run("UPDATE accounts SET last_error=NULL WHERE id=?", id_param(req));
        send_json(res, {{"done", r["status"] == "ok"}});
    }));
    svr.Post(R"(/api/accounts/(\d+)/oauth/authorize)", wrap([](const httplib::Request& req, httplib::Response& res) {
        json a = db::row("SELECT username FROM accounts WHERE id=?", id_param(req));
        if (a.is_null()) throw HttpError(404, "account inesistente");
        try {
            send_json(res, imap::ms_browser_start(id_param(req), a.value("username", "")));
        } catch (const std::exception& e) {
            throw HttpError(400, e.what());
        }
    }));
    // pagina a cui Microsoft rimanda il browser dopo l'accesso
    svr.Get("/api/oauth/ms/callback", [](const httplib::Request& req, httplib::Response& res) {
        bool ok = true;
        std::string msg;
        try {
            std::string err = qparam(req, "error_description", qparam(req, "error"));
            imap::ms_browser_finish(qparam(req, "state"), qparam(req, "code"), err);
            msg = !italian(req) ? "Your Microsoft account is connected and ready to sync." : "L'account Microsoft è collegato: ora puoi sincronizzarlo.";
        } catch (const std::exception& e) {
            ok = false;
            msg = diagnostic(req,e.what());
        }
        res.status = ok ? 200 : 400;
        res.set_content(std::string("<!DOCTYPE html><meta charset=\"utf-8\"><title>Mail Archiver</title>"
                                    "<body style=\"font-family:system-ui,sans-serif;padding:40px;max-width:640px\"><h2 style=\"color:") +
                            (ok ? "#2e9a52\">" : "#c0392b\">") +
                            (!italian(req) ? (ok ? "Authorization complete" : "Authorization failed") :
                            (ok ? "Autorizzazione completata" : "Autorizzazione non riuscita")) + "</h2><p>" +
                            util::html_escape(msg) + "</p><p>" + (italian(req) ? "Puoi chiudere questa scheda e tornare a Mail Archiver." :
                            "You can close this tab and return to Mail Archiver.") + "</p><script>setTimeout(()=>window.close()," +
                            (ok ? "3000" : "600000") + ")</script></body>",
                        "text/html; charset=utf-8");
    });
    svr.Get("/api/oauth/ms/status", wrap([](const httplib::Request& req, httplib::Response& res) {
        auto status = imap::ms_browser_status(qparam(req, "state"));
        localize(req,status,"error");
        send_json(res,status);
    }));
    svr.Post("/api/oauth/ms/complete", wrap([](const httplib::Request& req, httplib::Response& res) {
        std::string state, code, err;
        imap::parse_redirect_url(jstr(body(req), "url"), state, code, err);
        if (state.empty()) throw HttpError(400, "nell'indirizzo incollato non trovo il parametro state");
        try {
            imap::ms_browser_finish(state, code, err);
        } catch (const std::exception& e) {
            throw HttpError(400, e.what());
        }
        send_json(res, {{"done", true}});
    }));

    // archivio locale
    svr.Post("/api/archive/count", wrap([](const httplib::Request& req, httplib::Response& res) {
        json b = body(req);
        int64_t n = 0;
        if (b.contains("email_ids") && b["email_ids"].is_array() && !b["email_ids"].empty()) n = int64_t(b["email_ids"].size());
        else if (b.contains("search") && b["search"].is_object()) n = int64_t(search::count(b["search"]));
        send_json(res, {{"count", n}});
    }));
    svr.Post("/api/archive/delete", wrap([](const httplib::Request& req, httplib::Response& res) {
        json b = body(req);
        std::string mode = jstr(b, "mode");
        if (mode != "purge" && mode != "full") throw HttpError(400, "modalità non valida");
        if (!has_selection(b)) throw HttpError(400, "nessuna email selezionata");
        send_json(res, {{"job_id", jobs::enqueue("archive_delete", b)}});
    }));
    svr.Post("/api/archive/export", wrap([](const httplib::Request& req, httplib::Response& res) {
        json b = body(req);
        std::string f = jstr(b, "format");
        if (!archive::normalize_format(f)) throw HttpError(400, "formato non valido");
        if (!has_selection(b)) throw HttpError(400, "nessuna email selezionata");
        b["format"]=f;
        send_json(res, {{"job_id", jobs::enqueue("export_selection", b)}});
    }));
    svr.Post("/api/folders", wrap([](const httplib::Request& req, httplib::Response& res) {
        std::string p = store::norm_folder(jstr(body(req), "path"));
        db::run("INSERT OR IGNORE INTO folders(path, created_at) VALUES (?,?)", p, util::now());
        send_json(res, {{"path", p}});
    }));
    svr.Delete("/api/folders", wrap([](const httplib::Request& req, httplib::Response& res) {
        std::string p = qparam(req, "path");
        int64_t n = db::scalar("SELECT count(*) FROM email_locations l JOIN emails e ON e.id=l.email_id AND e.purged_at IS NULL "
                               "WHERE l.hidden=0 AND (l.vfolder=?1 OR substr(l.vfolder,1,?2)=?3)", p, int64_t(p.size() + 1), p + "/");
        if (n) throw HttpError(409, "la cartella contiene " + std::to_string(n) + " email: si possono eliminare solo cartelle vuote");
        json del = db::rows("DELETE FROM folders WHERE path=?1 OR substr(path,1,?2)=?3 RETURNING path", p, int64_t(p.size() + 1), p + "/");
        json out = json::array();
        for (auto& r : del) out.push_back(r["path"]);
        send_json(res, {{"deleted", out}});
    }));
    svr.Post("/api/folders/move", wrap([](const httplib::Request& req, httplib::Response& res) {
        json b = body(req);
        std::string src = store::norm_folder(jstr(b, "src")), dst = store::norm_folder(jstr(b, "dst"));
        if (dst == src || dst.rfind(src + "/", 0) == 0) throw HttpError(400, "non si può spostare una cartella dentro sé stessa");
        send_json(res, {{"job_id", jobs::enqueue("move_folder", {{"src", src}, {"dst", dst}})}});
    }));
    svr.Post("/api/folders/assign", wrap([](const httplib::Request& req, httplib::Response& res) {
        json b = body(req);
        b["folder"] = store::norm_folder(jstr(b, "folder"));
        if (!has_selection(b)) throw HttpError(400, "nessuna email selezionata");
        send_json(res, {{"job_id", jobs::enqueue("assign_folder", b)}});
    }));
    svr.Post("/api/vacuum", wrap([](const httplib::Request&, httplib::Response& res) { send_json(res, {{"job_id", jobs::enqueue("vacuum")}}); }));

    // filtri
    svr.Get("/api/filters", wrap([](const httplib::Request& req, httplib::Response& res) { send_json(res, filters::list(!italian(req))); }));
    svr.Post("/api/filters", wrap([](const httplib::Request& req, httplib::Response& res) {
        json b = body(req);
        std::string name = util::trim(jstr(b, "name"));
        if (name.empty()) throw HttpError(400, "nome mancante");
        json crit = filters::clean_criteria(b.value("criteria", json::object()));
        try {
            search::count(crit);
        } catch (const std::exception& e) {
            throw HttpError(400, std::string("ricerca non valida: ") + e.what());
        }
        db::run("INSERT INTO filters(name, position, criteria, created_at) VALUES (?, (SELECT coalesce(max(position),0)+1 FROM filters), ?, ?)",
                name, crit.dump(), util::now());
        send_json(res, {{"id", db::last_id()}});
    }));
    svr.Put(R"(/api/filters/(\d+))", wrap([](const httplib::Request& req, httplib::Response& res) {
        json b = body(req);
        int64_t id = id_param(req);
        if (!db::scalar("SELECT count(*) FROM filters WHERE id=?", id)) throw HttpError(404, "filtro inesistente");
        if (b.contains("name") && b["name"].is_string()) {
            std::string n = util::trim(b["name"].get<std::string>());
            if (n.empty()) throw HttpError(400, "nome mancante");
            db::run("UPDATE filters SET name=? WHERE id=?", n, id);
        }
        if (b.contains("enabled") && b["enabled"].is_boolean()) db::run("UPDATE filters SET enabled=? WHERE id=?", b["enabled"].get<bool>(), id);
        send_json(res, {{"ok", true}});
    }));
    auto set_actions = [](int64_t fid, const std::function<void(json&)>& change) {
        db::Tx tx;
        json f = db::row("SELECT actions FROM filters WHERE id=?", fid);
        if (f.is_null()) throw HttpError(404, "filtro inesistente");
        json acts = f["actions"].is_array() ? f["actions"] : json::array();
        change(acts);
        try {
            acts = filters::validate_actions(acts);
        } catch (const HttpError&) {
            throw;
        } catch (const std::exception& e) {
            throw HttpError(400, e.what());
        }
        db::run("UPDATE filters SET actions=? WHERE id=?", acts.dump(), fid);
        tx.commit();
    };
    svr.Post(R"(/api/filters/(\d+)/actions)", wrap([set_actions](const httplib::Request& req, httplib::Response& res) {
        json b = body(req);
        set_actions(id_param(req), [&](json& a) { a.push_back({{"type", jstr(b, "type")}, {"params", b.value("params", json::object())}}); });
        send_json(res, {{"ok", true}});
    }));
    svr.Delete(R"(/api/filters/(\d+)/actions/(\d+))", wrap([set_actions](const httplib::Request& req, httplib::Response& res) {
        size_t idx = std::stoul(req.matches[2].str());
        set_actions(id_param(req), [&](json& a) {
            if (idx >= a.size()) throw HttpError(404, "azione inesistente");
            a.erase(a.begin() + idx);
        });
        send_json(res, {{"ok", true}});
    }));
    svr.Post(R"(/api/filters/(\d+)/apply)", wrap([](const httplib::Request& req, httplib::Response& res) {
        json f = db::row("SELECT * FROM filters WHERE id=?", id_param(req));
        if (f.is_null()) throw HttpError(404, "filtro inesistente");
        if (!f["actions"].is_array() || f["actions"].empty()) throw HttpError(400, "il filtro non ha azioni da applicare");
        send_json(res, {{"job_id", jobs::enqueue("filter_run", {{"filter", f["name"]}, {"filter_id", f["id"]}, {"criteria", f["criteria"]},
                                                                {"actions", f["actions"]}, {"apply_now", true}})}});
    }));
    svr.Post(R"(/api/filters/(\d+)/move)", wrap([](const httplib::Request& req, httplib::Response& res) {
        int64_t fid = id_param(req);
        std::string dir = jstr(body(req), "dir");
        std::vector<int64_t> ids;
        {
            auto s = db::q("SELECT id FROM filters ORDER BY position, id");
            while (s.step()) ids.push_back(s.i64(0));
        }
        auto it = std::find(ids.begin(), ids.end(), fid);
        if (it == ids.end()) throw HttpError(404, "filtro inesistente");
        long i = long(it - ids.begin()), j = dir == "up" ? i - 1 : i + 1;
        if (j >= 0 && j < long(ids.size())) {
            std::swap(ids[i], ids[j]);
            db::Tx tx;
            for (size_t k = 0; k < ids.size(); k++) db::run("UPDATE filters SET position=? WHERE id=?", int64_t(k + 1), ids[k]);
            tx.commit();
        }
        send_json(res, {{"ok", true}});
    }));
    svr.Delete(R"(/api/filters/(\d+))", wrap([](const httplib::Request& req, httplib::Response& res) {
        db::run("DELETE FROM filters WHERE id=?", id_param(req));
        send_json(res, {{"ok", true}});
    }));

    // lavori
    svr.Get("/api/jobs", wrap([](const httplib::Request& req, httplib::Response& res) {
        res.set_header("Cache-Control","no-store");
        int64_t limit = std::max<int64_t>(1, std::min<int64_t>(std::stoll(qparam(req, "limit", "50")), 1000));
        auto rows = db::rows("SELECT id, type, params, status, progress, total, message, result, created_at, started_at, finished_at, cancel_requested "
                                "FROM jobs WHERE status IN ('held','collecting','waiting','indexing','running','pausing','paused','queued') OR id IN "
                                "(SELECT id FROM jobs ORDER BY id DESC LIMIT ?) ORDER BY id DESC", limit);
        for (auto& row : rows) {
            if (jobs::stopping(row["id"].get<int64_t>())) row["cancel_requested"]=1;
            if(row["status"]=="held")row["members"]=db::scalar("SELECT count(*) FROM sync_members WHERE job_id=?",row["id"].get<int64_t>());
            row["pausable"]=(row["type"]=="imap_sync" || row["type"]=="import_path" || row["type"]=="integrity") &&
                              !row["params"].contains("sync_filters");
            row["params"].erase("sync_filters");
            localize(req,row,"message");
        }
        send_json(res,rows);
    }));
    svr.Get(R"(/api/jobs/(\d+)/filters/preview)", wrap([](const httplib::Request& req, httplib::Response& res) {
        res.set_header("Cache-Control","no-store");
        send_json(res,filters::preview_batch(id_param(req),!italian(req)));
    }));
    svr.Post(R"(/api/jobs/(\d+)/filters)", wrap([](const httplib::Request& req, httplib::Response& res) {
        auto b=body(req);
        auto action=jstr(b,"action");
        if (action!="apply" && action!="skip") throw HttpError(400,"azione non valida");
        if (!filters::confirm_batch(id_param(req),action=="apply",jstr(b,"token")))
            throw HttpError(409,"anteprima non più valida");
        send_json(res,{{"ok",true}});
    }));
#include "recover.inc"
#include "overview.inc"
    svr.Post("/api/jobs/clean", wrap([](const httplib::Request& req, httplib::Response& res) {
        std::string what = jstr(body(req), "what");
        if (what!="done" && what!="error") throw HttpError(400, "valore non valido");
        send_json(res, {{"deleted", jobs::clean_history(what=="error")}});
    }));
    svr.Get("/api/jobs/retention", wrap([](const httplib::Request&, httplib::Response& res) {
        send_json(res, {{"days", jobs::history_days()}});
    }));
    svr.Post("/api/jobs/retention", wrap([](const httplib::Request& req, httplib::Response& res) {
        auto v = body(req)["days"];
        if (!v.is_number_integer() || v < 0 || v > 3650) throw HttpError(400, "valore non valido");
        jobs::set_history_days(v.get<int>());
        send_json(res, {{"days", jobs::history_days()}, {"deleted", jobs::clean_old_history()}});
    }));
    svr.Get(R"(/api/jobs/(\d+))", wrap([](const httplib::Request& req, httplib::Response& res) {
        json j = db::row("SELECT * FROM jobs WHERE id=?", id_param(req));
        if (j.is_null()) throw HttpError(404, "lavoro inesistente");
        if (jobs::stopping(id_param(req))) j["cancel_requested"]=1;
        localize(req,j,"message");
        localize(req,j,"log");
        send_json(res, j);
    }));
    svr.Post(R"(/api/jobs/(\d+)/(pause|resume))", wrap([](const httplib::Request& req, httplib::Response& res) {
        const bool pause=req.matches[2].str()=="pause";
        std::string sql=pause ?
            "UPDATE jobs SET status='pausing' WHERE status='running'" :
            "UPDATE jobs SET status='running' WHERE status IN ('paused','pausing')";
        db::run(sql+" AND id=? AND cancel_requested=0 AND type IN ('import_path','imap_sync','integrity') "
                    "AND json_type(params,'$.sync_filters') IS NULL",id_param(req));
        if (!db::changes()) throw HttpError(409,"Stato attività cambiato");
        send_json(res,{{"ok",true}});
    }));
    svr.Post(R"(/api/jobs/(\d+)/cancel)", wrap([](const httplib::Request& req, httplib::Response& res) {
        int64_t id = id_param(req);
        if (!jobs::request_stop(id)) {
            db::run("UPDATE jobs SET status=CASE WHEN status IN ('queued','indexing') THEN 'cancelled' ELSE status END,"
                    "finished_at=CASE WHEN status IN ('queued','indexing') THEN ? ELSE finished_at END,cancel_requested=1 "
                    "WHERE id=? AND status IN ('queued','indexing','paused','pausing','running')",util::now(),id);
            if (!db::changes()) throw HttpError(409,"Stato attività cambiato");
            jobs::request_stop(id);
        }
        send_json(res, {{"ok", true}});
    }));

    // esportazioni
    svr.Post("/api/integrity",wrap([](const httplib::Request&,httplib::Response& res){
        send_json(res,{{"job_id",jobs::enqueue("integrity",json::object())}});
    }));
    svr.Post("/api/vault/unlock",wrap([](const httplib::Request& req,httplib::Response& res){
        archive::unlock(body(req).at("password").get<std::string>());
        send_json(res,{{"ok",true}});
    }));
    svr.Post("/api/export", wrap([](const httplib::Request& req, httplib::Response& res) {
        auto options = req.body.empty() ? json::object() : body(req);
        auto fmt = options.value("format", "sqlite");
        bool include = fmt=="sqlite" && options.contains("include_credentials") && options["include_credentials"]==true;
        if (fmt!="sqlite" && fmt!="tgz" && fmt!="eml-folders" && fmt!="mbox-folders" && fmt!="mbox" && fmt!="mbox.gz")
            throw HttpError(400, "formato non valido");
        send_json(res, {{"job_id", archive::backup_request(include,fmt,options.value("password",""),options.value("pending",false),options.value("keep_filters",false))}});
    }));
    svr.Get("/api/exports", wrap([](const httplib::Request&, httplib::Response& res) {
        std::vector<json> out;
        std::error_code ec;
        for (auto it = fs::directory_iterator(settings.export_dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
            std::string n = util::path_u8(it->path().filename());
            std::error_code e2;
            if (it->is_regular_file(e2) && export_name_ok(n)) out.push_back({{"name", n}, {"size", int64_t(it->file_size(e2))}});
        }
        std::sort(out.begin(), out.end(), [](const json& a, const json& b) { return a["name"].get<std::string>() > b["name"].get<std::string>(); });
        send_json(res, out);
    }));
    svr.Get(R"(/api/exports/([^/]+))", wrap([](const httplib::Request& req, httplib::Response& res) {
        std::string n = util::url_decode(req.matches[1].str());
        if (!export_name_ok(n)) throw HttpError(404, "file inesistente");
        std::string mt = util::iends(n, ".gz") ? "application/gzip" : util::iends(n, ".zip") ? "application/zip" : util::iends(n, ".mbox") ? "application/mbox" : "application/octet-stream";
        serve_file(res, settings.export_dir / util::u8path(n), mt, n);
    }));
    svr.Delete(R"(/api/exports/([^/]+))", wrap([](const httplib::Request& req, httplib::Response& res) {
        std::string n = util::url_decode(req.matches[1].str());
        if (!export_name_ok(n)) throw HttpError(404, "file inesistente");
        std::error_code ec;
        fs::remove(settings.export_dir / util::u8path(n), ec);
        send_json(res, {{"ok", true}});
    }));
    svr.Post("/api/exports/import",wrap([](const httplib::Request& req,httplib::Response& res){
        auto b=body(req);
        auto n=b.at("name").get<std::string>();
        if(!export_name_ok(n)||n.find_first_of(":")!=n.npos||n.find(char(0))!=n.npos||
           !util::iends(n,".sqlite")||b.value("confirm","")!="RESTORE")throw HttpError(400,"Invalid restore request");
        archive::stage_restore(n);
        send_json(res,{{"restart",true}});
    }));
    svr.Get("/api/reindex/office", wrap([](const httplib::Request&, httplib::Response& res) {
        res.set_header("Cache-Control","no-store");
        send_json(res,{{"parts",archive::office_count()},
                       {"ocr",settings.ocr_enabled && settings.ocr_office_limit>0 && !settings.tesseract.empty()},
                       {"libreoffice",!settings.libreoffice.empty()}});
    }));
    svr.Post("/api/reindex/office", wrap([](const httplib::Request&, httplib::Response& res) {
        send_json(res,{{"job_id",jobs::enqueue("reindex",{{"only_office",true}})}});
    }));
    svr.Post("/api/reindex", wrap([](const httplib::Request& req, httplib::Response& res) {
        bool errors=qparam(req,"only_errors")=="true", empty=qparam(req,"only_empty")=="true";
        if(errors && empty) throw HttpError(400,"modalità incompatibili");
        auto type=qparam(req,"type");
        if(req.has_param("type") && ((!empty && !errors) || util::trim(type).empty()))
            throw HttpError(400,"tipo MIME non valido");
        send_json(res, {{"job_id", jobs::enqueue("reindex", {{"only_errors",errors},{"only_empty",empty},{"mime_type",type}})}});
    }));
    svr.Post("/api/deposit/filters", wrap([](const httplib::Request& req,httplib::Response& res){
        bool enabled=body(req).value("enabled",false);
        db::Tx tx;
        db::meta_set("deposit_auto",enabled?"1":"0");
        if(!enabled) db::run("UPDATE jobs SET status='waiting' WHERE type='deposit' AND status='collecting'");
        tx.commit();
        res.set_content("{}","application/json");
    }));
    svr.Post("/api/imap/enabled", wrap([](const httplib::Request& req, httplib::Response& res) {
        json b = body(req);
        bool on = b.value("enabled", false);
        imap_server::set_enabled(on);
        send_json(res, {{"enabled", on}});
    }));
    svr.Get("/api/oauth/ms/options", wrap([](const httplib::Request&, httplib::Response& res) {
        send_json(res, {{"tenant", settings.ms_tenant}, {"redirect_uri", settings.ms_redirect_uri}});
    }));
    svr.Get("/api/config", wrap([](const httplib::Request&, httplib::Response& res) {
        json tools = json::object();
        for (auto& [k, v] : settings.tools_status()) tools[k] = v.empty() ? json(nullptr) : json(v);
        send_json(res, {{"lang_priority", settings.lang_priority}, {"ocr_enabled", settings.ocr_enabled}, {"tz", "locale"},
                        {"dedup_mode", settings.dedup_mode}, {"ms_oauth", !settings.ms_client_id.empty()}, {"ms_redirect_uri", settings.ms_redirect_uri},
                        {"deposit_auto",db::meta_get("deposit_auto","0")=="1"},
                        {"imap_tls",!settings.tls_cert.empty() || !settings.tls_key.empty()},
                        {"imap_enabled", imap_server::is_enabled()}, {"imap_running", imap_server::is_running()},
                        {"imaps_port",settings.imaps_port},{"imap_port", settings.imap_server_port}, {"imap_bind", settings.imap_server_bind},
                        {"imap_user", imap_server::user()}, {"imap_password", imap_server::password()}, {"version", APP_VERSION},
#ifdef _WIN32
                        {"windows", true},
#else
                        {"windows", false},
#endif
                        {"tools", tools}, {"ini_path", util::path_u8(settings.ini_path)}, {"data_dir", util::path_u8(settings.data_dir)},
                        {"export_dir", util::path_u8(settings.export_dir)}});
    }));
}

}  // namespace

bool run(const std::function<void()>& on_ready) {
    httplib::Server svr;
    g_svr = &svr;
    svr.new_task_queue = [] { return new httplib::ThreadPool(8); };
    svr.set_payload_max_length(64u * 1024 * 1024);
    setup(svr);
    svr.set_exception_handler([](const httplib::Request& req, httplib::Response& res, std::exception_ptr ep) {
        try {
            if (ep) std::rethrow_exception(ep);
        } catch (const std::exception& e) {
            send_json(res, {{"detail", diagnostic(req,e.what())}}, 500);
        } catch (...) {
            send_json(res, {{"detail", diagnostic(req,"errore interno")}}, 500);
        }
    });
    if (!svr.bind_to_port(settings.bind, settings.port)) {
        LOG("ERRORE: impossibile usare la porta " << settings.port << " su " << settings.bind
            << " (è già in uso? cambia 'porta' in MailArchiver.ini)");
        return false;
    }
    std::thread([on_ready] { on_ready(); }).detach();
    bool ok = svr.listen_after_bind();
    g_svr = nullptr;
    return ok;
}

void stop() {
    if (g_svr) g_svr->stop();
}

}  // namespace web
