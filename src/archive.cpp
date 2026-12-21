#include "platform.h"
#include "archive.h"

#include <cstdio>
#include <sodium.h>
#include <mutex>
#include <fstream>
#include <set>

#include "config.h"
#include "db.h"
#include "mime.h"
#include "miniz.h"
#include "search.h"
#include "store.h"
#include "mail_view.h"
#include "util.h"

namespace archive {

namespace {

const size_t BATCH = 200;

std::string id_list(const std::vector<int64_t>& ids) {
    std::string s;
    for (size_t i = 0; i < ids.size(); i++) { if (i) s += ','; s += std::to_string(ids[i]); }
    return s;
}

std::set<std::string> blob_refs(const std::string& in) {
    std::set<std::string> out;
    auto s = db::q("SELECT sha256 FROM email_blobs WHERE email_id IN (" + in + ")");
    while (s.step()) out.insert(s.str(0));
    return out;
}

int64_t gc_blobs(const std::set<std::string>& shas) {
    int64_t freed = 0;
    auto chk = db::q("SELECT size FROM blobs WHERE sha256=? AND NOT EXISTS (SELECT 1 FROM email_blobs WHERE sha256=?)");
    auto del = db::q("DELETE FROM blobs WHERE sha256=?");
    for (auto& sha : shas) {
        chk.reset();
        chk.args(sha, sha);
        if (!chk.step()) continue;
        freed += chk.i64(0);
        chk.reset();
        del.reset();
        del.args(sha).exec();
    }
    return freed;
}

std::string ts_name() {
    time_t t = time(nullptr);
    struct tm lt;
    localtime_s(&lt, &t);
    char b[32];
    strftime(b, sizeof b, "%Y%m%d-%H%M%S", &lt);
    return b;
}

std::string esc_like_prefix(const std::string& v) { return v + "/"; }

}  // namespace

std::string safe_name(const std::string& s, size_t maxlen) {
    std::string r;
    for (unsigned char c : s) {
        if (c < 0x20 || std::string("\\/:*?\"<>|").find(char(c)) != std::string::npos) {
            if (r.empty() || r.back() != '_') r += '_';
        } else r += char(c);
    }
    r = util::trim(r);
    while (!r.empty() && (r.back() == '.' || r.back() == ' ')) r.pop_back();
    while (!r.empty() && (r.front() == '.' || r.front() == ' ')) r.erase(0, 1);
    r = util::truncate_utf8(r, maxlen);
    while (!r.empty() && (r.back() == '.' || r.back() == ' ')) r.pop_back();
    return r.empty() ? "senza oggetto" : r;
}

std::pair<int64_t, int64_t> purge_emails(const std::vector<int64_t>& ids) {
    if (ids.empty()) return {0, 0};
    std::string in = id_list(ids);
    auto shas = blob_refs(in);
    std::vector<int64_t> done;
    {
        auto s = db::q("SELECT id FROM emails WHERE id IN (" + in + ") AND purged_at IS NULL");
        while (s.step()) done.push_back(s.i64(0));
    }
    for (int64_t id : done) {
        std::string hdrs;
        try {
            std::string raw = store::load_raw(id);
            size_t p = raw.find("\r\n\r\n");
            size_t q = raw.find("\n\n");
            size_t e = std::min(p == std::string::npos ? raw.size() : p + 2, q == std::string::npos ? raw.size() : q + 1);
            hdrs = raw.substr(0, e);
        } catch (...) {}
        auto e = db::row("SELECT subject, from_addr, to_addrs, cc_addrs, bcc_addrs, reply_to, attachments FROM emails WHERE id=?", id);
        db::run("UPDATE emails SET purged_at=?, purged_headers=?, skel=NULL, segs=NULL WHERE id=?", util::now(),
                util::deflate(hdrs), id);
        // indice: restano solo intestazioni e nomi degli allegati
        db::run("DELETE FROM body_fts WHERE rowid=?", id);
        std::string hdr_text;
        for (auto& k : {"subject", "from_addr", "to_addrs", "cc_addrs", "bcc_addrs", "reply_to", "attachments"})
            hdr_text += e.value(k, std::string()) + "\n";
        db::run("INSERT INTO body_fts(rowid, hdr, body) VALUES (?,?,'')", id, hdr_text);
        auto ps = db::q("SELECT id FROM parts WHERE email_id=? AND text_content IS NOT NULL", id);
        while (ps.step()) db::run("DELETE FROM parts_fts WHERE rowid=?", ps.i64(0));
        db::run("DELETE FROM parts WHERE email_id=?", id);
        db::run("DELETE FROM email_blobs WHERE email_id=?", id);
    }
    return {int64_t(done.size()), gc_blobs(shas)};
}

std::pair<int64_t, int64_t> delete_emails(const std::vector<int64_t>& ids) {
    if (ids.empty()) return {0, 0};
    std::string in = id_list(ids);
    auto shas = blob_refs(in);
    {
        auto ps = db::q("SELECT id FROM parts WHERE email_id IN (" + in + ") AND text_content IS NOT NULL");
        while (ps.step()) db::run("DELETE FROM parts_fts WHERE rowid=?", ps.i64(0));
    }
    db::run("DELETE FROM body_fts WHERE rowid IN (" + in + ")");
    db::run("DELETE FROM emails WHERE id IN (" + in + ")");
    int64_t n = db::changes();
    return {n, gc_blobs(shas)};
}

std::pair<json, std::string> archive_delete_job(jobs::Ctx& ctx) {
    std::string mode = ctx.params.value("mode", "");
    if (mode != "purge" && mode != "full") throw std::runtime_error("modalità non valida");
    auto ids = search::resolve_target_ids(ctx.params);
    ctx.update(0, int64_t(ids.size()), {}, true);
    int64_t done = 0, freed = 0;
    for (size_t i = 0; i < ids.size(); i += BATCH) {
        ctx.check_cancel();
        std::vector<int64_t> chunk(ids.begin() + i, ids.begin() + std::min(ids.size(), i + BATCH));
        db::Tx tx;
        auto [n, b] = mode == "purge" ? purge_emails(chunk) : delete_emails(chunk);
        tx.commit();
        done += n;
        freed += b;
        ctx.update(int64_t(std::min(ids.size(), i + BATCH)), {}, std::to_string(done) + " email elaborate");
    }
    char mb[32];
    snprintf(mb, sizeof mb, "%.1f", freed / 1048576.0);
    std::string what = mode == "purge" ? "spostate nel cestino locale (solo dati)" : "eliminate completamente";
    return {{{"emails", done}, {"freed_bytes", freed}, {"mode", mode}},
            std::to_string(done) + " email " + what + "; liberati " + mb + " MB di allegati/contenuti"};
}

std::pair<json, std::string> assign_folder_job(jobs::Ctx& ctx) {
    std::string folder = store::norm_folder(ctx.params.value("folder", ""));
    bool exclusive = ctx.params.value("exclusive", false);
    auto ids = search::resolve_target_ids(ctx.params);
    ctx.update(0, int64_t(ids.size()), {}, true);
    db::run("INSERT OR IGNORE INTO folders(path, created_at) VALUES (?,?)", folder, util::now());
    for (size_t i = 0; i < ids.size(); i += 1000) {
        ctx.check_cancel();
        std::vector<int64_t> chunk(ids.begin() + i, ids.begin() + std::min(ids.size(), i + 1000));
        std::string in = id_list(chunk);
        db::Tx tx;
        auto ins = db::q("INSERT OR IGNORE INTO email_locations (email_id, vfolder, source_type, source_path, created_at) "
                         "VALUES (?,?,'manual','assegnata manualmente',?)");
        for (int64_t id : chunk) { ins.reset(); ins.args(id, folder, util::now()).exec(); }
        db::run("UPDATE email_locations SET hidden=0 WHERE email_id IN (" + in + ") AND vfolder=? AND hidden=1", folder);
        if (exclusive) db::run("UPDATE email_locations SET hidden=1 WHERE email_id IN (" + in + ") AND vfolder<>? AND hidden=0", folder);
        tx.commit();
        ctx.update(int64_t(std::min(ids.size(), i + 1000)));
    }
    return {{{"emails", ids.size()}, {"folder", folder}, {"exclusive", exclusive}},
            std::to_string(ids.size()) + " email assegnate a " + folder + (exclusive ? " (tolte dalle altre cartelle)" : "")};
}

std::pair<json, std::string> move_folder_job(jobs::Ctx& ctx) {
    std::string src = store::norm_folder(ctx.params.value("src", ""));
    std::string dst = store::norm_folder(ctx.params.value("dst", ""));
    if (dst == src || dst.rfind(src + "/", 0) == 0) throw std::runtime_error("non si può spostare una cartella dentro sé stessa");
    ctx.update(0, 1, "sposto " + src + " in " + dst, true);
    std::string pre = esc_like_prefix(src);
    int64_t plen = int64_t(pre.size()), slen = int64_t(src.size());
    // condizione "è src o una sua sottocartella" su una colonna
    auto under = [&](const std::string& col) { return "(" + col + " = ?1 OR substr(" + col + ", 1, ?3) = ?2)"; };
    std::string newpath = "(?4 || substr(s.vfolder, ?5 + 1))";
    db::Tx tx;
    db::run("UPDATE email_locations AS t SET hidden = (t.hidden AND s.hidden) FROM email_locations AS s WHERE " + under("s.vfolder") +
            " AND t.email_id = s.email_id AND t.vfolder = " + newpath +
            " AND coalesce(t.account_id,0) = coalesce(s.account_id,0) AND coalesce(t.folder,'') = coalesce(s.folder,'')"
            " AND coalesce(t.uid,0) = coalesce(s.uid,0)", src, pre, plen, dst, slen);
    db::run("DELETE FROM email_locations AS s WHERE " + under("s.vfolder") +
            " AND EXISTS (SELECT 1 FROM email_locations t WHERE t.email_id = s.email_id AND t.vfolder = " + newpath +
            " AND coalesce(t.account_id,0) = coalesce(s.account_id,0) AND coalesce(t.folder,'') = coalesce(s.folder,'')"
            " AND coalesce(t.uid,0) = coalesce(s.uid,0))", src, pre, plen, dst, slen);
    db::run("UPDATE email_locations SET vfolder = (?4 || substr(vfolder, ?5 + 1)) WHERE " + under("vfolder"), src, pre, plen, dst, slen);
    int64_t n = db::changes();
    db::run("INSERT OR IGNORE INTO folders(path, created_at) SELECT (?4 || substr(path, ?5 + 1)), ?6 FROM folders WHERE " + under("path"),
            src, pre, plen, dst, slen, util::now());
    db::run("DELETE FROM folders WHERE " + under("path"), src, pre, plen);
    db::run("UPDATE folder_moves SET dst = (?4 || substr(dst, ?5 + 1)) WHERE " + under("dst"), src, pre, plen, dst, slen);
    db::run("INSERT INTO folder_moves(src, dst, created_at) VALUES (?,?,?) ON CONFLICT(src) DO UPDATE SET dst=excluded.dst, "
            "created_at=excluded.created_at", src, dst, util::now());
    db::run("DELETE FROM folder_moves WHERE src = dst");
    tx.commit();
    ctx.update(1, {}, {}, true);
    return {{{"src", src}, {"dst", dst}, {"locations", n}},
            "cartella " + src + " spostata in " + dst + " (" + std::to_string(n) + " collocazioni aggiornate)"};
}

template<class Write> static void mbox_record(const json& m, std::string_view raw, int64_t d,Write write) {
    std::string sender = "MAILER-DAEMON";
    auto addrs = mime::parse_addresses(m.value("from_addr", ""));
    if (!addrs.empty() && !addrs[0].second.empty()) sender = util::replace_all(addrs[0].second, " ", "_");
    time_t tt = (time_t)d;
    struct tm g;
    gmtime_s(&g, &tt);
    char db_[64];
    strftime(db_, sizeof db_, "%a %b %d %H:%M:%S %Y", &g);
    std::string out = "From " + sender + " " + db_ + "\n";
    write(out);
    // mboxrd: ">" davanti alle righe che iniziano con ">*From "
    size_t pos = 0;
    while (pos < raw.size()) {
        size_t e = raw.find('\n', pos);
        size_t end = e == std::string::npos ? raw.size() : e + 1;
        size_t j = pos;
        while (j < end && raw[j] == '>') j++;
        if (raw.compare(j, 5, "From ") == 0) write(">");
        write(raw.substr(pos,end-pos));
        pos = end;
    }
    write(raw.empty() || raw.back()!='\n' ? "\n\n" : "\n");
}

bool normalize_format(std::string& fmt) {
    if (fmt=="zip") fmt="eml-folders";
    return fmt=="tgz" || fmt=="eml-folders" || fmt=="mbox-folders" || fmt=="mbox" || fmt=="mbox.gz";
}

namespace {
void require_write(bool ok) {
    if (!ok) throw std::runtime_error("scrittura esportazione fallita");
}

struct Output {
    FILE* file;
    explicit Output(const fs::path& path) : file(open_path(path, "w+b")) { require_write(file); }
    ~Output() { if (file) fclose(file); }
    void close() {
        auto f = file;
        file = nullptr;
        require_write(fclose(f)==0);
    }
    void write(const void* data, size_t n) { require_write(fwrite(data,1,n,file)==n); }
};

// RFC 1952, one continuous deflate stream, CRC and size modulo 2^32.
struct Gzip {
    Output& out;
    mz_stream z{};
    uint32_t crc=0, size=0;
    explicit Gzip(Output& out): out(out) {
        const unsigned char header[]={31,139,8,0,0,0,0,0,0,255};
        out.write(header, sizeof header);
        require_write(mz_deflateInit2(&z,6,MZ_DEFLATED,-15,8,MZ_DEFAULT_STRATEGY)==MZ_OK);
    }
    ~Gzip() { mz_deflateEnd(&z); }
    void pump(int mode) {
        unsigned char buf[32768];
        do {
            z.next_out=buf;
            z.avail_out=sizeof buf;
            int rc=mz_deflate(&z, mode);
            require_write(rc==MZ_OK || rc==MZ_STREAM_END);
            out.write(buf,sizeof buf-z.avail_out);
            if (rc==MZ_STREAM_END) return;
        } while (z.avail_in || mode==MZ_FINISH);
    }
    void add(std::string_view data) {
        z.next_in=reinterpret_cast<const unsigned char*>(data.data());
        size+=uint32_t(data.size());
        crc=mz_crc32(crc,z.next_in,data.size());
        for (size_t left=data.size(); left;) {
            z.avail_in=unsigned(std::min<size_t>(left,1048576));
            left-=z.avail_in;
            pump(MZ_NO_FLUSH);
        }
    }
    void finish() {
        pump(MZ_FINISH);
        for (auto v : {crc,size}) for (int i=0;i<4;i++) {
            unsigned char b=v>>(8*i);
            out.write(&b,1);
        }
    }
};

// Resolve unsafe and colliding components consistently across sibling folders.
struct FolderNames {
    std::map<std::string,std::string> paths;
    std::set<std::string> used;
    std::string get(const std::string& folder) {
        std::string key, path;
        for (auto& part:util::split(folder,'/')) {
            key+="/"+part;
            if (!paths.count(key)) {
                std::string leaf=safe_name(part,60);
                auto stem=util::lower(leaf.substr(0,leaf.find('.')));
                if (stem=="con" || stem=="nul" || stem=="aux" || stem=="prn" ||
                    (stem.size()==4 && (stem.substr(0,3)=="com" || stem.substr(0,3)=="lpt"))) leaf="_"+leaf;
                auto base=path+leaf, candidate=base;
                for (int i=2; !used.insert(util::lower(candidate)).second; i++)
                    candidate=base+" ("+std::to_string(i)+")";
                paths[key]=candidate+"/";
            }
            path=paths[key];
        }
        return path;
    }
};

std::pair<json,std::string> export_messages(jobs::Ctx& ctx,const std::string& fmt, bool selected) {
    const bool eml=fmt=="eml-folders", zip=eml || fmt=="mbox-folders";
    if (!zip && fmt!="tgz" && fmt!="mbox" && fmt!="mbox.gz") throw std::runtime_error("formato non valido");
    std::string prefix=selected?"selezione":"mailarchive";
    if (selected && ctx.params.value("prefix","")=="filtro") {
        auto label=safe_name(ctx.params.value("filter",""),40);
        while (label.find("..")!=std::string::npos) label=util::replace_all(label,"..","_");
        prefix="filtro-"+util::replace_all(label," ","_");
    }
    auto base=prefix+"-"+ts_name()+"-"+std::to_string(ctx.id);
    auto suffix=fmt=="tgz"?".tar.gz":zip?"-"+fmt+".zip":"."+fmt;
    auto name=base+suffix;
    for (int i=2;fs::exists(settings.export_dir/util::u8path(name));i++)
        name=base+"-"+std::to_string(i)+suffix;
    fs::create_directories(settings.export_dir);
    util::TempDir tmp(settings.export_dir);
    auto dest=settings.export_dir/util::u8path(name), partial=tmp.path/"output";
    Output out(partial);
    mz_zip_archive za{};
    if (zip) require_write(mz_zip_writer_init_cfile(&za,out.file,MZ_ZIP_FLAG_WRITE_ZIP64));
    struct ZipGuard { mz_zip_archive& a; ~ZipGuard(){ if (a.m_pState) mz_zip_writer_end(&a); } } guard{za};
    std::unique_ptr<Gzip> gz;
    if (fmt=="mbox.gz" || fmt=="tgz") gz=std::make_unique<Gzip>(out);
    // Temporary tables are private to the worker connection. Freeze all matching
    // IDs without pagination or the limit used for interactive search results.
    struct Targets {
        bool active;
        ~Targets() { if (active) try { db::exec("DROP TABLE IF EXISTS temp.export_ids"); } catch (...) {} }
    } targets{selected};
    if (selected) {
        db::exec("DROP TABLE IF EXISTS temp.export_ids; CREATE TEMP TABLE export_ids(id INTEGER PRIMARY KEY)");
        auto& p=ctx.params;
        if (p.contains("email_ids") && p["email_ids"].is_array() && !p["email_ids"].empty()) {
            auto insert=db::q("INSERT OR IGNORE INTO temp.export_ids VALUES(?)");
            for (auto& id:p["email_ids"]) { insert.reset(); insert.bind_json(id).exec(); }
        } else if (p.contains("search") && p["search"].is_object()) {
            auto w=search::build_where(p["search"]);
            auto insert=db::q("INSERT INTO temp.export_ids SELECT e.id FROM emails e WHERE "+w.sql);
            for (auto& a:w.args) insert.bind_json(a);
            insert.exec();
        } else throw std::runtime_error("nessuna email selezionata");
    }
    const std::string scope=selected?" AND id IN (SELECT id FROM temp.export_ids) ":"";
    const std::string locations=selected?" AND email_id IN (SELECT id FROM temp.export_ids) ":"";
    auto last=db::scalar("SELECT max(id) FROM emails");
    auto skipped=db::scalar("SELECT count(*) FROM emails WHERE id<=? AND purged_at IS NOT NULL"+scope,last);
    std::vector<std::string> folders{""};
    if (zip) {
        auto q=db::q("SELECT DISTINCT vfolder FROM email_locations WHERE hidden=0 AND vfolder<>'' AND email_id<=?"+locations,last);
        while(q.step()) folders.push_back(q.str(0));
    }
    int64_t total=db::scalar("SELECT count(*) FROM emails WHERE id<=? AND purged_at IS NULL"+scope,last);
    int64_t n=0;
    FolderNames names;
    ctx.update(0,zip?std::optional<int64_t>{}:std::optional<int64_t>{total},{},true);
    for (auto& vf:folders) {
        auto path=zip?names.get(vf.empty()?"Senza cartella":vf):"";
        std::unique_ptr<Output> box;
        int64_t cursor=0;
        for (;;) {
            ctx.check_cancel();
            std::string sql="SELECT e.id,e.date,e.from_addr,e.subject FROM emails e WHERE e.id>? AND e.id<=? AND e.purged_at IS NULL "+scope;
            if (zip && vf.empty()) sql+="AND NOT EXISTS(SELECT 1 FROM email_locations l WHERE l.email_id=e.id AND hidden=0 AND vfolder<>'') ";
            if (!vf.empty()) sql="SELECT e.id,e.date,e.from_addr,e.subject FROM (SELECT DISTINCT email_id FROM email_locations WHERE email_id>? AND email_id<=? AND hidden=0 AND vfolder=? "+locations+" AND EXISTS (SELECT 1 FROM emails WHERE id=email_id AND purged_at IS NULL) ORDER BY email_id LIMIT 200) l JOIN emails e ON e.id=l.email_id WHERE e.purged_at IS NULL ";
            sql+="ORDER BY e.id LIMIT 200";
            auto batch=vf.empty()?db::rows(sql,cursor,last):db::rows(sql,cursor,last,vf);
            if (batch.empty()) break;
            for (auto& m:batch) {
                cursor=m["id"].get<int64_t>();
                store::MailView source(cursor);
                auto raw=source.view;
                if(fmt=="tgz"){
                    std::string header(512,0);
                    auto field=[&](size_t off,const std::string& value){header.replace(off,value.size(),value);};
                    field(0,std::to_string(cursor)+".eml");
                    field(100,"0000600");field(108,"0000000");field(116,"0000000");
                    char oct[24];
                    std::snprintf(oct,sizeof oct,"%011llo",(unsigned long long)raw.size());
                    field(124,oct);field(136,"00000000000");field(148,"        ");
                    header[156]='0';field(257,"ustar");field(263,"00");
                    unsigned sum=0;
                    for(unsigned char c:header)sum+=c;
                    std::snprintf(oct,sizeof oct,"%06o",sum);
                    field(148,oct);header[154]=0;
                    gz->add(header);gz->add(raw);
                    gz->add(std::string((512-raw.size()%512)%512,0));
                }else if (eml) {
                    auto fn=path+std::to_string(cursor)+" - "+safe_name(m.value("subject",""))+".eml";
                    require_write(mz_zip_writer_add_mem(&za,fn.c_str(),raw.data(),raw.size(),6));
                } else {
                    mbox_record(m,raw,m["date"].is_null()?0:m["date"].get<int64_t>(),[&](std::string_view data){
                    if (gz) gz->add(data);
                    else if (!zip) out.write(data.data(),data.size());
                    else {
                        if (!box) box=std::make_unique<Output>(tmp.path/"folder");
                        box->write(data.data(),data.size());
                    }
                    });
                }
                { ++n; ctx.update(n,{},"esportate "+std::to_string(n)); }
            }
        }
        if (box) {
            require_write(fflush(box->file)==0 && fseek(box->file,0,SEEK_SET)==0);
            auto len=fs::file_size(tmp.path/"folder");
            require_write(mz_zip_writer_add_cfile(&za,(path+"messages.mbox").c_str(),box->file,len,nullptr,nullptr,0,6,nullptr,0,nullptr,0));
            box->close();
        }
    }
    ctx.check_cancel();
    if(fmt=="tgz")gz->add(std::string(1024,0));
    if (gz) gz->finish();
    if (zip) require_write(mz_zip_writer_finalize_archive(&za) && mz_zip_writer_end(&za));
    out.close();
    auto size=int64_t(fs::file_size(partial));
    fs::rename(partial,dest);
    return {{{"file",name},{"size",size},{"emails",n},{"skipped_purged",skipped}}, "creato "+name+": "+std::to_string(n)+" email"};
}
}

std::pair<json,std::string> export_selection_job(jobs::Ctx& ctx) {
    auto fmt=ctx.params.value("format","");
    if (!normalize_format(fmt)) throw std::runtime_error("formato non valido");
    return export_messages(ctx,fmt,true);
}

// Open only the private snapshot. Never clear secrets on the live connection.
// Secure deletion also clears the original cells and overflow pages of long tokens.
static std::mutex vault_mutex;
static std::map<int64_t,std::string> tickets;

int64_t backup_request(bool include,const std::string& fmt,const std::string& password,bool pending,bool filters){
    bool portable=include && !password.empty();
    if(portable && password.size()<12)throw std::runtime_error("Password too short");
    std::lock_guard<std::mutex> lock(vault_mutex);
    auto id=jobs::enqueue("export",{{"format",fmt},{"include_credentials",include},{"portable",portable},{"pending",pending},{"keep_filters",filters}});
    if(portable)tickets[id]=password;
    return id;
}

static std::string vault_cipher(std::string data,const std::string& password,bool open){
    if(sodium_init()<0)throw std::runtime_error("libsodium");
    constexpr size_t header=40, overhead=56;
    std::string wire=open?util::b64_decode(data):std::string(data.size()+overhead,0);
    if(wire.size()<overhead)throw std::runtime_error("Invalid vault");
    auto p=reinterpret_cast<unsigned char*>(wire.data());
    if(!open)randombytes_buf(p,header);
    unsigned char key[32];
    if(crypto_pwhash(key,sizeof key,password.data(),password.size(),p,3,67108864,crypto_pwhash_ALG_ARGON2ID13))
        throw std::runtime_error("Argon2id");
    if(open)data.resize(wire.size()-overhead);
    auto plain=reinterpret_cast<unsigned char*>(data.data());
    int rc=open?crypto_secretbox_open_easy(plain,p+header,wire.size()-header,p+16,key):
                crypto_secretbox_easy(p+header,plain,data.size(),p+16,key);
    sodium_memzero(key,sizeof key);
    if(rc)throw std::runtime_error("Invalid password or damaged credentials");
    return open?data:util::b64_encode(wire);
}

static json snapshot_accounts(sqlite3* handle,bool secrets){
    db::Stmt q(handle,"SELECT id,username,host,port,auth_type,use_ssl,starttls,tls_verify,secret_enc,oauth_enc,cert_path FROM accounts ORDER BY id");
    auto list=json::array();
    while(q.step()){
        json a={{"id",q.i64(0)},{"username",q.str(1)},{"host",q.str(2)},{"port",q.i64(3)},{"auth_type",q.str(4)},
                {"use_ssl",bool(q.i64(5))},{"starttls",bool(q.i64(6))},{"tls_verify",bool(q.i64(7))}};
        if(secrets){
            a["password"]=q.str(8).empty()?"":util::dpapi_unprotect(q.str(8));
            a["oauth"]=q.str(9).empty()?"":util::dpapi_unprotect(q.str(9));
            std::string cert;
            if(a["auth_type"]=="external" && (!util::read_file(util::u8path(q.str(10)),cert) || cert.empty()))
                throw std::runtime_error("Cannot read P12");
            a["p12"]=util::b64_encode(cert);
        }
        list.push_back(a);
    }
    return list;
}

void unlock(const std::string& password){
    db::Tx tx;
    auto list=json::parse(vault_cipher(db::meta_get("ma_vault_v1"),password,true));
    auto accounts=snapshot_accounts(db::conn(),false);
    if(accounts.size()!=list.size())throw std::runtime_error("Accounts changed");
    for(auto& a:list){
        auto id=a.at("id").get<int64_t>();
        auto clean=a;
        for(auto k:{"password","oauth","p12"})clean.erase(k);
        if(std::find(accounts.begin(),accounts.end(),clean)==accounts.end())throw std::runtime_error("Account changed");
        std::string path;
        if(!a.at("p12").empty()){
            auto file=settings.data_dir/("cert-"+std::to_string(id)+"-"+std::to_string(randombytes_random())+".p12");
            if(fs::exists(file)||!util::write_file(file,util::b64_decode(a.at("p12").get<std::string>())))throw std::runtime_error("P12");
#ifndef _WIN32
            fs::permissions(file,fs::perms::owner_read|fs::perms::owner_write);
#endif
            path=util::path_u8(file);
        }
        auto protect=[&](const char* k)->std::optional<std::string>{
            auto s=a.at(k).get<std::string>(); if(s.empty())return {};
            return util::dpapi_protect(s);
        };
        db::run("UPDATE accounts SET enabled=0,secret_enc=?,oauth_enc=?,cert_path=? WHERE id=?",protect("password"),protect("oauth"),path,id);
    }
    db::run("DELETE FROM meta WHERE key='ma_vault_v1'");
    tx.commit();
}

std::pair<json,std::string> integrity_job(jobs::Ctx& ctx){
    fs::create_directories(settings.export_dir);
    auto name="mailarchive-integrity-"+std::to_string(ctx.id)+".csv";
    auto file=settings.export_dir/name;
    auto tmp=file;tmp+=".part";
    std::ofstream out(tmp,std::ios::binary);
    out.exceptions(std::ios::badbit|std::ios::failbit);
    out<<"kind,id\r\n";
    int64_t total=db::scalar("SELECT (SELECT count(*) FROM emails WHERE purged_at IS NULL)+(SELECT count(*) FROM blobs)");
    int64_t done=0,bad=0,id=0;
    std::string hash;
    for(;;){
        ctx.checkpoint();
        auto next=db::scalar("SELECT coalesce(min(id),0) FROM emails WHERE purged_at IS NULL AND id>?",id);
        if(!next)break;
        id=next;
        if(!store::verify_email(id)){++bad;out<<"email,"<<id<<"\r\n";}
        ctx.update(++done,total,"SHA-256");
    }
    for(;;){
        ctx.checkpoint();
        auto q=db::q("SELECT sha256,size,data FROM blobs WHERE sha256>? ORDER BY sha256 LIMIT 1",hash);
        if(!q.step())break;
        hash=q.str(0);auto data=q.blob(2);
        if(int64_t(data.size())!=q.i64(1)||util::sha256_hex(data)!=hash){
            ++bad;out<<"blob,"<<(hash.size()==64 && hash.find_first_not_of("0123456789abcdef")==hash.npos?hash:"invalid")<<"\r\n";
        }
        ctx.update(++done,total,"SHA-256");
    }
    out.close();fs::rename(tmp,file);
    return {{{"errors",bad},{"checked",done},{"file",name}},"SHA-256: "+std::to_string(done)+" / ! "+std::to_string(bad)};
}

static void verify_copy(const fs::path& path,jobs::Ctx& ctx){
    sqlite3* handle=nullptr;
    int rc=sqlite3_open_v2(util::path_u8(path).c_str(),&handle,SQLITE_OPEN_READONLY,nullptr);
    std::unique_ptr<sqlite3,decltype(&sqlite3_close)> copy(handle,sqlite3_close);
    if(rc!=SQLITE_OK)throw std::runtime_error("SQLite backup open failed");
    db::Stmt check(handle,"PRAGMA integrity_check");
    if(!check.step()||check.str(0)!="ok"||db::Stmt(handle,"PRAGMA foreign_key_check").step())
        throw std::runtime_error("SQLite backup integrity check failed");
    ctx.check_cancel();
}
static void copy_database(const fs::path& source,const fs::path& target){
    auto open=[](const fs::path& file,int flags){
        sqlite3* ptr=nullptr;
        auto rc=sqlite3_open_v2(util::path_u8(file).c_str(),&ptr,flags,nullptr);
        std::unique_ptr<sqlite3,decltype(&sqlite3_close)> handle(ptr,sqlite3_close);
        if(rc!=SQLITE_OK)throw std::runtime_error("Cannot open SQLite snapshot");
        return handle;
    };
    auto src=open(source,SQLITE_OPEN_READONLY);
    auto dst=open(target,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE);
    auto b=sqlite3_backup_init(dst.get(),"main",src.get(),"main");
    if(!b)throw std::runtime_error(sqlite3_errmsg(dst.get()));
    int rc=sqlite3_backup_step(b,-1);
    if(sqlite3_backup_finish(b)!=SQLITE_OK||rc!=SQLITE_DONE)throw std::runtime_error("SQLite copy failed");
}

void stage_restore(const std::string& name){
    static std::mutex guard;
    std::lock_guard<std::mutex> lock(guard);
    auto pending=settings.data_dir/"restore.pending";
    auto file=settings.export_dir/util::u8path(name);
    if(fs::exists(pending)||!fs::is_regular_file(file)||fs::is_symlink(file))throw std::runtime_error("Invalid backup or restore pending");
    util::TempDir tmp(settings.data_dir);
    auto copy=tmp.path/"snapshot";
    copy_database(file,copy);
    jobs::Ctx check(0,json::object());
    verify_copy(copy,check);
    {
        sqlite3* ptr=nullptr;
        int rc=sqlite3_open_v2(util::path_u8(copy).c_str(),&ptr,SQLITE_OPEN_READWRITE,nullptr);
        std::unique_ptr<sqlite3,decltype(&sqlite3_close)> handle(ptr,sqlite3_close);
        if(rc!=SQLITE_OK)throw std::runtime_error("Cannot validate backup");
        db::Stmt(ptr,"SELECT e.raw_sha256,e.skel,e.segs,p.path,a.username FROM emails e,parts p,accounts a LIMIT 0").step();
        db::Stmt(ptr,"SELECT rowid FROM body_fts LIMIT 0").step();
        db::Stmt(ptr,"SELECT rowid FROM parts_fts LIMIT 0").step();
        db::Stmt(ptr,"UPDATE jobs SET status='held' WHERE status IN ('queued','running','paused')").exec();
    }
    fs::rename(copy,pending);
}

void apply_restore(){
    auto pending=settings.data_dir/"restore.pending";
    if(!fs::exists(pending))return;
    auto live=settings.data_dir/"archivio.sqlite";
    auto rollback=settings.data_dir/("before-restore-"+ts_name()+".sqlite");
    if(fs::exists(rollback))throw std::runtime_error("Safety copy already exists");
    if(fs::exists(live))copy_database(live,rollback);
    auto applying=settings.data_dir/("restore-"+ts_name()+".applying");
    fs::rename(pending,applying);
    copy_database(applying,live);
    fs::remove(applying);
}

static void prepare_snapshot(const fs::path& file,const std::string& password,bool strip,bool pending,bool filters,int64_t current) {
    sqlite3* handle=nullptr;
    int rc=sqlite3_open_v2(util::path_u8(file).c_str(), &handle, SQLITE_OPEN_READWRITE, nullptr);
    std::unique_ptr<sqlite3,decltype(&sqlite3_close)> copy(handle,sqlite3_close);
    if (rc!=SQLITE_OK) throw std::runtime_error("impossibile aprire la copia SQLite");
    db::Stmt(handle,"DROP TABLE IF EXISTS auto_copies").exec();
    db::Stmt(handle,"DELETE FROM meta WHERE key IN ('protection','last_backup','last_verify')").exec();
    std::string encrypted;
    if(!password.empty()){
        db::Stmt locked(handle,"SELECT 1 FROM meta WHERE key='ma_vault_v1'");
        if(locked.step())throw std::runtime_error("Unlock credentials first");
        encrypted=vault_cipher(snapshot_accounts(handle,true).dump(),password,false);
    }
    db::Stmt(handle,"PRAGMA secure_delete=ON").step();
    db::Stmt(handle,"DELETE FROM jobs WHERE id=?").bind(current).exec();
    if(pending){
        db::Stmt(handle,R"(UPDATE jobs SET status='held',result=NULL,cancel_requested=0,
            params=json_object('account_id',json_extract(params,'$.account_id'),'original_status',coalesce(json_extract(params,'$.original_status'),status),
              'date_from',json_extract(params,'$.date_from'),'date_to',json_extract(params,'$.date_to'),
              'vfolder',json_extract(params,'$.vfolder'),'explicit_vfolder',json_extract(params,'$.explicit_vfolder'),
              'full',json_extract(params,'$.full'),'cache_stream',json_extract(params,'$.cache_stream'),
              'resume',CASE WHEN NOT coalesce(json_extract(params,'$.resume.cache'),0)
                THEN json(coalesce(json_extract(params,'$.resume'),json_extract(params,'$.portable_resume'))) END)
            WHERE status NOT IN ('done','cancelled','error'))").exec();
        db::Stmt(handle,"UPDATE jobs SET status='waiting',result=json_object('new',(SELECT count(*) FROM sync_members WHERE job_id=jobs.id)) WHERE status='held' AND type IN ('deposit','import_path','imap_sync') AND json_extract(params,'$.original_status')='waiting' AND EXISTS (SELECT 1 FROM sync_members WHERE job_id=jobs.id)").exec();
    }else db::Stmt(handle,"DELETE FROM jobs WHERE status NOT IN ('done','cancelled','error')").exec();
    db::Stmt(handle,"DELETE FROM restore_plan WHERE job_id NOT IN (SELECT id FROM jobs)").exec();
    db::Stmt(handle,"DELETE FROM sync_members WHERE job_id NOT IN (SELECT id FROM jobs)").exec();
    if(!filters)db::Stmt(handle,"UPDATE filters SET enabled=0").exec();
    if(!strip)return;
    if (sqlite3_exec(handle,"PRAGMA journal_mode=MEMORY; PRAGMA secure_delete=ON; "
                     "DELETE FROM meta WHERE key='ma_vault_v1';"
                     "UPDATE accounts SET secret_enc=NULL,oauth_enc=NULL,cert_path='',enabled=0;"
                     "",
                     nullptr,nullptr,nullptr)!=SQLITE_OK)
        throw std::runtime_error(sqlite3_errmsg(handle));
    if(sqlite3_table_column_metadata(handle,nullptr,"accounts","certificate_enc",nullptr,nullptr,nullptr,nullptr,nullptr)==SQLITE_OK)
        db::Stmt(handle,"UPDATE accounts SET certificate_enc=NULL").exec();
    if(!encrypted.empty()){

        db::Stmt(handle,"INSERT INTO meta(key,value) VALUES('ma_vault_v1',?)").bind(encrypted).exec();
    }
    db::Stmt check(handle,"SELECT count(*) FROM accounts WHERE secret_enc IS NOT NULL OR oauth_enc IS NOT NULL");
    if (!check.step() || check.i64(0)!=0) throw std::runtime_error("verifica credenziali fallita");
}

std::pair<json, std::string> backup_job(jobs::Ctx& ctx) {
    auto fmt=ctx.params.value("format","sqlite");
    if (fmt!="sqlite") return export_messages(ctx,fmt,false);
    const bool include=ctx.params.value("include_credentials",false);
    fs::create_directories(settings.export_dir);
    bool automatic=ctx.params.value("maintenance",false);
    auto base=std::string(automatic?"mailarchive-auto-":"mailarchive-")+ts_name()+"-"+std::to_string(ctx.id)+(include?"-with-credentials":"-no-credentials");
    auto name=base+".sqlite";
    for (int i=2;fs::exists(settings.export_dir/util::u8path(name));i++)
        name=base+"-"+std::to_string(i)+".sqlite";
    auto dest=settings.export_dir/util::u8path(name);
    // Keep the unredacted work file outside the public exports directory.
    util::TempDir tmp(include?settings.export_dir:settings.data_dir);
#ifndef _WIN32
    fs::permissions(tmp.path,fs::perms::owner_all,fs::perm_options::replace);
#endif
    auto snapshot=tmp.path/"snapshot";
    ctx.update(0, 1, "copia del database in corso…", true);
    // VACUUM is one long statement: check free space without re-entering SQLite.
    struct Monitor {
        uint64_t reserve;
        static int tick(void* arg) noexcept {
            try {
                auto min=static_cast<Monitor*>(arg)->reserve;
                for(auto dir:{settings.data_dir,settings.export_dir})
                    if(fs::space(dir).available<min)return 1;
                return 0;
            } catch(...){return 1;}
        }
        ~Monitor(){sqlite3_progress_handler(db::conn(),0,nullptr,nullptr);}
    };
    {
        Monitor m{jobs::protection().at("reserve").get<uint64_t>()*1048576ULL};
        sqlite3_progress_handler(db::conn(),100000,Monitor::tick,&m);
        db::run("VACUUM INTO ?",util::path_u8(snapshot));
    }
    std::string password;
    if(ctx.params.value("portable",false)){
        std::lock_guard<std::mutex> lock(vault_mutex);
        password=std::move(tickets.at(ctx.id));
        tickets.erase(ctx.id);
    }
    prepare_snapshot(snapshot,password,!include || !password.empty(),ctx.params.value("pending",false),ctx.params.value("keep_filters",false),ctx.id);
    ctx.check_cancel();
    int64_t size=int64_t(fs::file_size(snapshot));
    std::error_code ec;
    verify_copy(snapshot,ctx);
    fs::rename(snapshot,dest,ec);
    if (ec) {
        // Different volumes: publish only after the entire sanitized file arrived.
        util::TempDir staging(settings.export_dir);
        fs::copy_file(snapshot,staging.path/"ready");
        verify_copy(staging.path/"ready",ctx);
        fs::rename(staging.path/"ready",dest);
    }
    if(automatic){
        db::run("CREATE TABLE IF NOT EXISTS auto_copies(name TEXT PRIMARY KEY)");
        db::run("INSERT INTO auto_copies VALUES(?)",name);
        auto keep=jobs::protection().at("keep").get<int>();
        for(auto& row:db::rows("SELECT name FROM auto_copies ORDER BY rowid DESC LIMIT -1 OFFSET ?",keep)){
            auto old=row["name"].get<std::string>();
            if(old.rfind("mailarchive-auto-",0)==0 && util::iends(old,".sqlite") && old.find_first_of("/\\:")==std::string::npos){
                fs::remove(settings.export_dir/util::u8path(old));
                db::run("DELETE FROM auto_copies WHERE name=?",old);
            }
        }
    }
    ctx.update(1, {}, {}, true);
    char mb[32];
    snprintf(mb, sizeof mb, "%.1f", size / 1048576.0);
    return {{{"file", name}, {"size", size}, {"include_credentials",include}}, "creato " + name + " (" + mb + " MB)"};
}

std::pair<json, std::string> vacuum_job(jobs::Ctx& ctx) {
    std::error_code ec;
    fs::path dbp = settings.data_dir / L"archivio.sqlite";
    int64_t before = int64_t(fs::file_size(dbp, ec));
    ctx.update(0, 2, "ottimizzo gli indici di ricerca…", true);
    db::exec("INSERT INTO body_fts(body_fts) VALUES('optimize'); INSERT INTO parts_fts(parts_fts) VALUES('optimize');"
             "INSERT INTO hdr_fts(hdr_fts) VALUES('optimize');");
    ctx.update(1, {}, "compatto il database…", true);
    db::exec("VACUUM");
    db::exec("PRAGMA wal_checkpoint(TRUNCATE)");
    int64_t after = int64_t(fs::file_size(dbp, ec));
    ctx.update(2, {}, {}, true);
    char mb[32];
    snprintf(mb, sizeof mb, "%.1f", std::max<int64_t>(0, before - after) / 1048576.0);
    return {{{"before", before}, {"after", after}}, std::string("database compattato: liberati ") + mb + " MB su disco"};
}

// Keep the expensive blank-text check in a partial index. Size limits
// remain query parameters because the user can change them at startup.
static const std::string no_text=R"SQL(
            WHERE is_body=0 AND extract_status IN ('done','skipped','error')
              AND content_type NOT LIKE 'multipart/%'
              AND content_type NOT IN ('application/pgp-signature','application/pkcs7-signature',
                  'application/x-pkcs7-signature','application/pgp-keys')
              AND coalesce(filename,'') NOT LIKE '%.p7s'
              AND (text_content IS NULL OR trim(text_content,char(9,10,11,12,13,32,160))='')
)SQL";
static const std::string empty_where=no_text+R"SQL(
    AND size BETWEEN 1 AND ?
    AND NOT (size < ? AND content_type IN ('image/png','image/jpeg','image/gif',
        'image/bmp','image/tiff','image/webp'))
)SQL";

static const std::string type_filter=" AND (?='' OR content_type=?)";

void init_empty_index() {
    db::exec("CREATE INDEX IF NOT EXISTS parts_empty_idx ON parts(id DESC,content_type,size)"+no_text);
}

int64_t empty_count() {
    return db::scalar("SELECT count(*) FROM parts INDEXED BY parts_empty_idx"+empty_where,
                      int64_t(settings.max_extract_bytes),settings.ocr_min_image_bytes);
}

json empty_parts(int page, const std::string& type) {
    constexpr int limit=100;
    const auto max_size=int64_t(settings.max_extract_bytes);
    const int min_size=settings.ocr_min_image_bytes;
    const std::string source=" FROM parts INDEXED BY parts_empty_idx"+empty_where;
    auto types=db::rows("SELECT content_type,count(*) AS n"+source+" GROUP BY content_type ORDER BY n DESC,content_type",
                        max_size,min_size);
    auto rows=db::rows("SELECT p.*,e.subject,e.from_addr,e.date FROM ("
        "SELECT id,email_id,filename,content_type,size,extract_status,extract_method,extract_error"+source+
        type_filter+" ORDER BY id DESC LIMIT ? OFFSET ?) p "
        "JOIN emails e ON e.id=p.email_id ORDER BY p.id DESC",
        max_size,min_size,type,type,limit+1,int64_t(page-1)*limit);
    bool more=rows.size()>limit;
    if(more) rows.erase(size_t(limit));
    return {{"items",rows},{"types",types},{"more",more},{"page",page}};
}

// Shared by preview and queue. Some imports label documents as octet-stream.
static const std::string office_filter=R"SQL(
 AND (extract_method IN ('office','office+ocr','doc','xls','ppt','doc+ocr','xls+ocr','ppt+ocr')
   OR lower(content_type) IN ('application/msword','application/vnd.ms-word','application/vnd.ms-excel',
        'application/vnd.ms-powerpoint','application/vnd.ms-publisher','application/vnd.visio')
   OR content_type LIKE 'application/vnd.openxmlformats-officedocument.%'
   OR content_type LIKE 'application/vnd.oasis.opendocument.%'
   OR content_type LIKE 'application/vnd.ms-word.%'
   OR content_type LIKE 'application/vnd.ms-excel.%'
   OR content_type LIKE 'application/vnd.ms-powerpoint.%'
   OR lower(substr(filename,-4)) IN ('.doc','.dot','.xls','.xlt','.ppt','.pot','.pps','.pub','.vsd',
        '.odt','.ods','.odp','.odg','.odm','.ott','.ots','.otp','.otg','.odf','.odc')
   OR lower(substr(filename,-5)) IN ('.docx','.docm','.dotx','.dotm','.xlsx','.xlsm','.xlsb','.xltx','.xltm',
        '.pptx','.pptm','.ppsx','.ppsm','.potx','.potm','.vsdx','.vsdm','.fodt','.fods','.fodp','.fodg'))
)SQL";

static const std::string office_where=
    " WHERE is_body=0 AND size BETWEEN 1 AND ? AND extract_status IN ('done','skipped','error')"+office_filter;

json ocr_parts(int page,const std::string& type,bool office) {
    constexpr int limit=100;
    const std::string source=" FROM parts WHERE ocr=1"+(office ? office_filter : std::string());
    auto types=db::rows("SELECT coalesce(nullif(content_type,''),'application/octet-stream') AS mime,count(*) AS n"+
                        source+" GROUP BY mime ORDER BY n DESC,mime");
    for(auto& row:types) { row["content_type"]=row["mime"]; row.erase("mime"); }
    auto rows=db::rows("SELECT p.*,e.subject,e.from_addr,e.date FROM ("
        "SELECT id,email_id,path,filename,coalesce(nullif(content_type,''),'application/octet-stream') AS content_type,"
        "size,extract_method,extracted_at"+source+
        " AND (?='' OR coalesce(nullif(content_type,''),'application/octet-stream')=?) "
        "ORDER BY id DESC LIMIT ? OFFSET ?) p JOIN emails e ON e.id=p.email_id ORDER BY p.id DESC",
        type,type,limit+1,int64_t(page-1)*limit);
    bool more=rows.size()>limit;
    if(more) rows.erase(size_t(limit));
    return {{"items",rows},{"types",types},{"more",more},{"page",page}};
}

int64_t office_count() {
    return db::scalar("SELECT count(*) FROM parts"+office_where,int64_t(settings.max_extract_bytes));
}

std::pair<json, std::string> reindex_job(jobs::Ctx& ctx) {
    bool only_errors = ctx.params.value("only_errors", false);
    db::Tx tx;
    if(ctx.params.value("only_office",false)) {
        // Keep existing text and FTS entries available until each replacement is ready.
        db::run("UPDATE parts SET extract_status='pending', extract_error=NULL"+office_where,
                int64_t(settings.max_extract_bytes));
    } else if (ctx.params.value("only_empty",false)) {
        const auto type=ctx.params.value("mime_type",std::string{});
        // Bodies live in body_fts and normally have NULL text_content. Never
        // queue them or interfere with a part already claimed by a worker.
        db::run(R"SQL(
            UPDATE parts SET extract_status='pending', extract_error=NULL, extracted_at=NULL,
                extract_method=NULL, text_content=NULL, text_lang=NULL, ocr=0
        )SQL"+empty_where+type_filter,int64_t(settings.max_extract_bytes),settings.ocr_min_image_bytes,type,type);
    } else if (only_errors) {
        const auto type=ctx.params.value("mime_type",std::string{});
        db::run("UPDATE parts SET extract_status='pending', extract_error=NULL WHERE extract_status='error'"+
                type_filter,type,type);
    } else {
        auto s = db::q("SELECT id FROM parts WHERE text_content IS NOT NULL AND is_body=0");
        while (s.step()) db::run("DELETE FROM parts_fts WHERE rowid=?", s.i64(0));
        db::run("UPDATE parts SET extract_status='pending', extract_error=NULL, text_content=NULL, extracted_at=NULL "
                "WHERE is_body=0 AND extract_status IN ('done','error','skipped') AND content_type NOT LIKE 'multipart/%'");
    }
    int64_t n = db::changes();
    tx.commit();
    return {{{"parts", n}}, std::to_string(n) + " allegati rimessi in coda per l'indicizzazione"};
}

}  // namespace archive
