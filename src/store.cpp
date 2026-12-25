#include "addresses.h"
#include "store.h"

#include <set>
#include <stdexcept>

#include "config.h"
#include "lang.h"
#include "log.h"
#include "mime.h"
#include "util.h"

namespace store {

static const size_t COMPACT_MIN = 2048;     // allegati base64 più piccoli restano nello scheletro
static const size_t FTS_MAX = 2000000;      // testo massimo indicizzato per email

static bool needs_extraction(const mime::Part& p) {
    const std::string& ct = p.content_type;
    if (ct.rfind("multipart/", 0) == 0) return false;
    if (ct == "application/pgp-signature" || ct == "application/pkcs7-signature" ||
        ct == "application/x-pkcs7-signature" || ct == "application/pgp-keys")
        return false;
    return true;
}

std::string norm_folder(const std::string& path) {
    std::string p = util::replace_all(path, "\\", "/");
    auto segs = util::split(p, '/');
    std::vector<std::string> out;
    for (auto& s : segs) {
        std::string t = util::trim(s);
        if (t.empty()) throw std::invalid_argument("nome di cartella non valido (usa / per le sottocartelle, senza parti vuote)");
        out.push_back(t);
    }
    if (out.empty()) throw std::invalid_argument("nome di cartella non valido");
    return util::join(out, "/");
}

std::string moved_folder(const std::string& vfolder) {
    std::string v = vfolder;
    std::set<std::string> seen{v};
    for (int k = 0; k < 20; k++) {
        auto s = db::q("SELECT src, dst FROM folder_moves WHERE src = ?1 OR substr(?1, 1, length(src) + 1) = src || '/' "
                       "ORDER BY length(src) DESC LIMIT 1", v);
        if (!s.step()) break;
        std::string src = s.str(0), dst = s.str(1);
        v = dst + v.substr(src.size());
        if (seen.count(v)) break;
        seen.insert(v);
    }
    return v;
}

void add_locations(int64_t email_id, const std::vector<Location>& locs) {
    auto ins = db::q("INSERT OR IGNORE INTO email_locations (email_id, vfolder, source_type, source_path, account_id, "
                     "folder, uidvalidity, uid, internal_date, hidden, created_at) VALUES (?,?,?,?,?,?,?,?,?,?,?)");
    for (auto& l : locs) {
        std::string vf = l.vfolder.empty() ? "Archivio" : moved_folder(l.vfolder);
        ins.reset();
        ins.args(email_id, vf, l.source_type, l.source_path.empty() ? std::optional<std::string>() : l.source_path,
                 l.account_id, l.folder.empty() ? std::optional<std::string>() : l.folder, l.uidvalidity, l.uid,
                 l.internal_date, l.hidden, util::now());
        ins.exec();
    }
}

namespace {
struct Seg {
    size_t start, end;   // intervallo nel messaggio originale (corpo della foglia)
    std::string sha;
    mime::Compact c;
};

std::string rebuild(const std::string& skel, const json& segs, const std::function<std::string(const std::string&)>& blob) {
    std::string out;
    size_t pos = 0;
    for (auto& s : segs) {
        size_t off = s["o"].get<size_t>();
        out.append(skel, pos, off - pos);
        mime::Compact c{s["l"].get<int>(), s["e"].get<std::string>(), s.value("s", "")};
        out += mime::expand_b64(blob(s["h"].get<std::string>()), c);
        pos = off;
    }
    out.append(skel, pos, std::string::npos);
    return out;
}
}  // namespace

Result store_message(const std::string& raw, const std::vector<Location>& locs, std::optional<int64_t> internal_date,
                     bool seen, bool flagged, int64_t replacing) {
    std::string h = util::sha256_hex(raw);
    {
        auto s = db::q("SELECT id FROM emails WHERE raw_sha256=? UNION ALL SELECT email_id FROM stripped_messages WHERE original_sha=?", h,h);
        if (s.step()) {
            int64_t id = s.i64(0);
            add_locations(id, locs);
            return {id, false};
        }
    }
    mime::Part root = mime::parse(raw);
    std::string msgid_norm = mime::normalize_msgid(root.header("Message-ID"));
    std::string from_addr = mime::fmt_addrs(root.header_all("From"));
    if (!replacing && settings.dedup_mode == "message-id" && !msgid_norm.empty()) {
        auto s = db::q("SELECT id FROM emails WHERE msgid_norm=? AND from_addr=? LIMIT 1", msgid_norm, from_addr);
        if (s.step()) {
            int64_t id = s.i64(0);
            add_locations(id, locs);
            return {id, false};
        }
    }
    auto hv = [&](const char* n) { auto p = root.header(n); return p ? mime::hdecode(*p) : std::string(); };
    std::string subject = hv("Subject");
    std::string to = mime::fmt_addrs(root.header_all("To"));
    std::string cc = mime::fmt_addrs(root.header_all("Cc"));
    std::string bcc = mime::fmt_addrs(root.header_all("Bcc"));
    std::string reply_to = mime::fmt_addrs(root.header_all("Reply-To"));

    std::optional<int64_t> date;
    int64_t d;
    if (auto dh = root.header("Date"); dh && util::parse_rfc2822_date(mime::hdecode(*dh), d)) date = d;
    else if (internal_date) date = internal_date;
    else {
        for (auto* rec : root.header_all("Received")) {
            size_t sc = rec->rfind(';');
            if (sc != std::string::npos && util::parse_rfc2822_date(rec->substr(sc + 1), d)) { date = d; break; }
        }
    }

    auto [plain, html] = mime::body_parts(root);
    std::string body;
    if (plain) body = mime::part_text(raw, *plain);
    if (html && util::trim(body).empty()) body = util::html_to_text(mime::part_text(raw, *html));
    body = util::sanitize_utf8(body);
    std::string lng = util::trim(body).empty() ? "" : lang::detect(util::truncate_utf8(body, 4000), settings.lang_priority);
    std::string preview = util::truncate_utf8(util::collapse_ws(body), 300);

    std::vector<const mime::Part*> atts, leaves;
    root.walk([&](const mime::Part& p) {
        if (p.kind == mime::Part::Leaf) leaves.push_back(&p);
        if (p.is_attachment()) atts.push_back(&p);
    });
    std::vector<std::string> att_names;
    for (auto* a : atts) {
        std::string sub = a->content_type.substr(a->content_type.find('/') + 1);
        att_names.push_back(a->filename.empty() ? "senza-nome." + sub : a->filename);
    }
    std::string att_str = util::join(att_names, ", ");

    // scheletro: si tolgono i corpi base64 ricodificabili in modo identico
    std::vector<Seg> segs;
    std::map<std::string, std::string> blobs;  // sha -> contenuto decodificato
    for (auto* p : leaves) {
        size_t len = p->body_end - p->body_start;
        if (p->cte != "base64" || len < COMPACT_MIN) continue;
        std::string decoded;
        mime::Compact c;
        if (!mime::compact_b64(std::string_view(raw).substr(p->body_start, len), decoded, c)) continue;
        std::string sha = util::sha256_hex(decoded);
        blobs.emplace(sha, std::move(decoded));
        segs.push_back({p->body_start, p->body_end, sha, c});
    }
    std::string skel;
    json segs_j = json::array();
    {
        size_t pos = 0;
        for (auto& s : segs) {
            skel.append(raw, pos, s.start - pos);
            segs_j.push_back({{"o", skel.size()}, {"h", s.sha}, {"l", s.c.line_len}, {"e", s.c.eol}, {"s", s.c.suffix}});
            pos = s.end;
        }
        skel.append(raw, pos, std::string::npos);
    }
    if (!segs.empty()) {
        std::string back = rebuild(skel, segs_j, [&](const std::string& sha) { return blobs.at(sha); });
        if (back != raw) {  // rete di sicurezza: non dovrebbe mai accadere
            LOG("ricostruzione non esatta per " << h << ": conservo il messaggio integrale");
            skel = raw;
            segs_j = json::array();
            blobs.clear();
        }
    }
    std::string skel_z = util::deflate(skel);

    auto ins_blob = db::q("INSERT OR IGNORE INTO blobs(sha256, size, data) VALUES (?,?,?)");
    for (auto& [sha, data] : blobs) {
        ins_blob.reset();
        ins_blob.bind(sha).bind(int64_t(data.size())).bind_blob(data).exec();
    }
    auto opt = [](const std::string& s) { return s.empty() ? std::optional<std::string>() : std::optional<std::string>(s); };
    std::string mid = root.header("Message-ID") ? mime::hdecode(*root.header("Message-ID")) : "";
    if(replacing){
        db::run(R"(INSERT INTO hdr_fts(hdr_fts,rowid,subject,from_addr,to_addrs,cc_addrs,bcc_addrs,attachments)
          SELECT 'delete',id,subject,from_addr,to_addrs,cc_addrs,bcc_addrs,attachments FROM emails WHERE id=?)",replacing);
        auto u=db::q("UPDATE emails SET raw_sha256=?,raw_size=?,skel=?,segs=?,attachments=?,attachment_count=?,"
                    "subject=?,from_addr=?,to_addrs=?,cc_addrs=?,bcc_addrs=?,reply_to=?,preview=? WHERE id=?");
        u.bind(h).bind(int64_t(raw.size())).bind_blob(skel_z);
        u.bind(segs_j.empty()?std::optional<std::string>():std::optional<std::string>(segs_j.dump()));
        u.bind(att_str).bind(int64_t(atts.size())).bind(subject).bind(from_addr).bind(to).bind(cc).bind(bcc).bind(reply_to);
        u.bind(preview).bind(replacing).exec();
        db::run(R"(INSERT INTO hdr_fts(rowid,subject,from_addr,to_addrs,cc_addrs,bcc_addrs,attachments)
          SELECT id,subject,from_addr,to_addrs,cc_addrs,bcc_addrs,attachments FROM emails WHERE id=?)",replacing);
        db::run("DELETE FROM body_fts WHERE rowid=?",replacing);
        db::run("DELETE FROM email_blobs WHERE email_id=?",replacing);
    }else{
        auto s = db::q(R"(INSERT INTO emails (raw_sha256, raw_size, skel, segs, message_id, msgid_norm, date, date_header,
              subject, from_addr, to_addrs, cc_addrs, bcc_addrs, reply_to, in_reply_to, references_hdr, attachments,
              attachment_count, lang, preview, seen, flagged, imported_at) VALUES
              (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?))");
        s.bind(h).bind(int64_t(raw.size())).bind_blob(skel_z);
        s.bind(segs_j.empty() ? std::optional<std::string>() : std::optional<std::string>(segs_j.dump()));
        s.args(opt(mid), opt(msgid_norm), date, opt(hv("Date")), subject, from_addr, to, cc, bcc, reply_to,
               opt(hv("In-Reply-To")), opt(hv("References")), att_str, int64_t(atts.size()), opt(lng), preview, seen,
               flagged, util::now());
        s.exec();
    }
    int64_t id = replacing ? replacing : db::last_id();
    {
        auto s = db::q("INSERT OR IGNORE INTO email_blobs(email_id, sha256) VALUES (?,?)");
        for (auto& [sha, _] : blobs) { s.reset(); s.args(id, sha).exec(); }
    }
    // parti foglia
    auto ins_part = db::q(R"(INSERT INTO parts (email_id, path, content_type, charset, filename, disposition, content_id,
          size, is_attachment, is_body, extract_status) VALUES (?,?,?,?,?,?,?,?,?,?,?))");
    for (auto* p : leaves) {
        if(replacing)continue;
        bool is_body = p == plain || p == html;
        size_t size = p->cte == "base64" ? (p->body_end - p->body_start) * 3 / 4 : p->body_end - p->body_start;
        if (p->cte == "base64" || p->cte == "quoted-printable") size = mime::part_bytes(raw, *p).size();
        std::string status = is_body ? "done" : needs_extraction(*p) ? "pending" : "skipped";
        ins_part.reset();
        ins_part.args(id, p->path, p->content_type, opt(p->charset), opt(p->filename), opt(p->disposition),
                      opt(p->content_id), int64_t(size), p->is_attachment(), is_body, status);
        ins_part.exec();
    }
    // indice di ricerca
    std::string hdr_text = subject + "\n" + from_addr + "\n" + to + "\n" + cc + "\n" + bcc + "\n" + reply_to + "\n" + att_str;
    db::q("INSERT INTO body_fts(rowid, hdr, body) VALUES (?,?,?)", id, hdr_text, util::truncate_utf8(body, FTS_MAX)).exec();
    if(!replacing)addresses::add(id,from_addr,to,cc,bcc);
    add_locations(id, locs);
    return {id, true};
}

std::string load_raw(int64_t email_id, bool body_only) {
    auto s = db::q("SELECT skel, segs, purged_at FROM emails WHERE id=?", email_id);
    if (!s.step()) throw std::runtime_error("email inesistente");
    if (!s.null(2)) throw std::runtime_error("email nel cestino locale: il contenuto è stato eliminato");
    std::string skel;
    if (!util::inflate(s.blob(0), skel)) throw std::runtime_error("contenuto danneggiato");
    if (s.null(1)) return skel;
    json segs = json::parse(s.str(1));
    if (body_only) {
        // Evita di leggere i blob degli allegati durante una scansione regex.
        auto root = mime::parse(skel);
        auto [plain,html] = mime::body_parts(root);
        json selected = json::array();
        for (auto& segment : segs) {
            auto offset = segment.at("o").get<size_t>();
            if ((plain && plain->body_start == offset) || (html && html->body_start == offset))
                selected.push_back(segment);
        }
        segs = std::move(selected);
    }
    auto get_blob = db::q("SELECT data FROM blobs WHERE sha256=?");
    return rebuild(skel, segs, [&](const std::string& sha) {
        get_blob.reset();
        get_blob.bind(sha);
        if (!get_blob.step()) throw std::runtime_error("allegato mancante nell'archivio: " + sha);
        return get_blob.blob(0);
    });
}

bool verify_email(int64_t email_id) {
    try {
        auto s = db::q("SELECT raw_sha256 FROM emails WHERE id=?", email_id);
        if (!s.step()) return false;
        return util::sha256_hex(load_raw(email_id)) == s.str(0);
    } catch (...) {
        return false;
    }
}

// Message without what Google Takeout alters: line endings, its two headers and mbox quoting.
static std::string takeout_canonical(const std::string& raw) {
    const std::string s = util::replace_all(raw, "\r\n", "\n");
    std::string out;
    out.reserve(s.size());
    bool head = true, skip = false;
    for (size_t pos = 0; pos < s.size();) {
        size_t end = s.find('\n', pos);
        end = end == std::string::npos ? s.size() : end + 1;
        std::string_view line(s.data() + pos, end - pos);
        pos = end;
        if (head) {
            if (line == "\n") { head = false; skip = false; }
            else if (line[0] != ' ' && line[0] != '\t') {
                auto name = util::lower(util::trim(std::string(line.substr(0, line.find(':')))));
                skip = name == "x-gm-thrid" || name == "x-gmail-labels";
            }
            if (skip) continue;
        } else if (line[0] == '>') {
            auto quote = line.find_first_not_of('>');
            if (quote != line.npos && line.substr(quote, 5) == "From ") line.remove_prefix(quote);
        }
        out += line;
    }
    while (!out.empty() && out.back() == '\n') out.pop_back();
    return out;
}

// What Takeout exports for bytes that are not valid UTF-8: U+FFFD, however many per sequence.
static std::string takeout_lossy(std::string_view raw) {
    const std::string s = util::sanitize_utf8(raw), mark = "\xEF\xBF\xBD";
    std::string out;
    out.reserve(s.size());
    for (size_t pos = 0; pos < s.size();) {
        if (s.compare(pos, 3, mark)) { out += s[pos++]; continue; }
        out += mark;
        while (!s.compare(pos, 3, mark)) pos += 3;
    }
    return out;
}

bool adopt_original(int64_t id, const std::string& raw, bool save) {
    db::Tx tx;   // rolled back unless the exact original is stored and verified
    if (!db::scalar("SELECT count(*) FROM emails WHERE id=? AND purged_at IS NULL", id) || !verify_email(id)) return false;
    const auto old = load_raw(id);
    const auto ours = takeout_canonical(old), theirs = takeout_canonical(raw);
    const bool lossy = ours != theirs;   // the original gets back the characters Takeout destroyed
    if (lossy && (takeout_lossy(theirs) == theirs || takeout_lossy(ours) != takeout_lossy(theirs))) return false;
    auto paths = [](const std::string& text) {
        std::string s;
        mime::parse(text).walk([&](const mime::Part& p) { s += p.path + ":" + std::to_string(int(p.kind)) + ";"; });
        return s;
    };
    if (paths(old) != paths(raw)) return false;
    auto refs = db::rows("SELECT sha256 FROM email_blobs WHERE email_id=?", id);
    if (!store_message(raw, {}, {}, false, false, id).is_new || load_raw(id) != raw || !verify_email(id)) return false;
    if (lossy) mime::parse(raw).walk([&](const mime::Part& p) {
        if (p.kind != mime::Part::Leaf) return;
        db::run("UPDATE parts SET filename=? WHERE email_id=? AND path=?",
                p.filename.empty() ? std::optional<std::string>() : std::optional<std::string>(p.filename), id, p.path);
        const auto wire = std::string_view(raw).substr(p.body_start, p.body_end - p.body_start);
        if (takeout_lossy(wire) == wire) return;
        db::run("DELETE FROM parts_fts WHERE rowid IN (SELECT id FROM parts WHERE email_id=? AND path=? AND NOT is_body "
                "AND extract_status='done' AND text_content IS NOT NULL)", id, p.path);
        db::run("UPDATE parts SET extract_status='pending',text_content=NULL,extracted_at=NULL WHERE email_id=? AND path=? "
                "AND NOT is_body AND extract_status='done'", id, p.path);
    });
    for (auto& ref : refs)
        db::run("DELETE FROM blobs WHERE sha256=? AND NOT EXISTS (SELECT 1 FROM email_blobs WHERE email_blobs.sha256=blobs.sha256)",
                ref["sha256"].get<std::string>());
    if (save) tx.commit();
    return true;
}

// "fattura marzo", "frase esatta", -escludi, or  ->  espressione FTS5
std::string fts_query(const std::string& user) {
    struct Term { std::string text; bool neg; bool is_or; };
    std::vector<Term> terms;
    size_t i = 0, n = user.size();
    while (i < n) {
        while (i < n && (user[i] == ' ' || user[i] == '\t')) i++;
        if (i >= n) break;
        bool neg = false;
        if (user[i] == '-' && i + 1 < n && user[i + 1] != ' ') { neg = true; i++; }
        std::string t;
        if (user[i] == '"') {
            size_t e = user.find('"', i + 1);
            if (e == std::string::npos) e = n;
            t = user.substr(i + 1, e - i - 1);
            i = e + 1;
        } else {
            size_t e = user.find_first_of(" \t", i);
            if (e == std::string::npos) e = n;
            t = user.substr(i, e - i);
            i = e;
        }
        if (!neg && util::iequals(t, "or")) { terms.push_back({"", false, true}); continue; }
        // si tengono solo lettere/cifre: il resto separa le parole (come fa il tokenizer)
        std::string clean;
        for (unsigned char c : t) clean += (c < 0x80 && !isalnum(c)) ? ' ' : char(c);
        clean = util::trim(util::collapse_ws(clean));
        if (!clean.empty()) terms.push_back({clean, neg, false});
    }
    std::vector<std::string> groups;
    std::vector<std::string> pos, negs;
    auto close = [&] {
        if (!pos.empty()) {
            std::string g = "(" + util::join(pos, " AND ") + ")";
            for (auto& x : negs) g = "(" + g + " NOT " + x + ")";
            groups.push_back(g);
        }
        pos.clear();
        negs.clear();
    };
    for (auto& t : terms) {
        if (t.is_or) { close(); continue; }
        std::string quoted = "\"" + util::replace_all(t.text, "\"", "\"\"") + "\"";
        (t.neg ? negs : pos).push_back(quoted);
    }
    close();
    return util::join(groups, " OR ");
}

}  // namespace store
