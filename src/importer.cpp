#include "platform.h"
// Importazione da file e cartelle: eml, emlx, mbox (anche Google Takeout), msg, pst (readpst), zip, tar/tgz.
#include "importer.h"
#include <bzlib.h>
#include <lzma.h>

#include <algorithm>
#include <fstream>
#include <chrono>
#include <cerrno>
#include <cstring>
#include <streambuf>
#include <charconv>
#include <limits>
#include <regex>
#include <map>

#include "config.h"
#include "log.h"
#include "miniz.h"
#include "msg.h"
#include "store.h"
#include "util.h"

namespace importer {

namespace {

struct Importer {
    jobs::Ctx* ctx;
    std::string label_root;
    int64_t n_new = 0, n_dup = 0, n_err = 0;
    int64_t bytes_done = 0, missing_stores = 0, skipped_deleted = 0;
    int pending = 0;
    std::unique_ptr<db::Tx> tx;
    std::chrono::steady_clock::time_point last_commit=std::chrono::steady_clock::now();
    int archive_depth=0;
    std::string tar_entry;
    void volumes(const fs::path& path){
        std::regex part(R"((.*takeout.*)-([0-9]{3,5})\.(zip|tgz|tar\.gz))",std::regex::icase);
        std::string group;
        std::vector<int> seq;
        auto inspect=[&](const fs::path& f){
            auto name=util::lower(util::path_u8(f.filename()));
            std::smatch m;
            if(!std::regex_match(name,m,part))return;
            if((!group.empty() && group!=m[1].str()) || !fs::file_size(f))throw std::runtime_error("Takeout: "+name);
            group=m[1].str();seq.push_back(std::stoi(m[2]));
        };
        if(fs::is_regular_file(path))inspect(path);
        else for(auto& f:fs::recursive_directory_iterator(path)){
            if(ctx)ctx->check_cancel();
            if(!f.is_symlink() && f.is_regular_file())inspect(f.path());
        }
        std::sort(seq.begin(),seq.end());
        for(size_t i=0;i<seq.size();i++)if(seq[i]!=int(i+1))throw std::runtime_error("Takeout: incomplete or duplicate volumes");
    }
    void unknown(const std::string& name){
        if(!gmail_id || util::iends(name,"archive_browser.html"))return;
        ++n_err;
        if(ctx && n_err<=20)ctx->log("Takeout: "+name);
    }
    int64_t gmail_id=0,latest=0;
    bool gmail_labels=false;

    void inspect_takeout(const std::string& raw){
        auto head=util::lower(raw.substr(0,65536));
        auto end=head.find("\r\n\r\n");
        if(end==std::string::npos)end=head.find("\n\n");
        if(end!=std::string::npos)head.resize(end);
        head="\n"+util::replace_all(head,"\r","");
        if(head.find("\nx-gmail-labels:")==std::string::npos)return;
        gmail_labels=true;
        head=util::replace_all(util::replace_all(head,"\n "," "),"\n\t"," ");
        for(auto& line:util::split(head,'\n')){
            if(!util::istarts(line,"x-received: by ") &&
               !(util::istarts(line,"received:") && line.find("by mx.google.com ")!=std::string::npos)) continue;
            auto pos=line.rfind(';');
            int64_t t;
            if(pos!=std::string::npos && util::parse_rfc2822_date(line.substr(pos+1),t) && t<=util::now() && t>0){
                latest=std::max(latest,t);
                return;
            }
        }
    }

    std::string summary() const {
        std::string counts = "nuove " + std::to_string(n_new) + ", già presenti " + std::to_string(n_dup) + ", errori " + std::to_string(n_err);
        if (missing_stores) counts += ", indici senza posta locale " + std::to_string(missing_stores);
        if (skipped_deleted) counts += ", messaggi già eliminati " + std::to_string(skipped_deleted);
        if (!tar_entry.empty()) return "TAR · "+counts+" · "+tar_entry;
        return archive_depth ? "2/2 · Importazione · "+counts : counts;
    }

    // Google Takeout: X-Gmail-Labels diventa una cartella per etichetta
    std::vector<std::string> vfolders(const std::string& raw, const std::string& vfolder) {
        std::string head = raw.substr(0, 16384);
        size_t p = 0;
        std::string val;
        while (true) {
            p = head.find("X-Gmail-Labels:", p);
            if (p == std::string::npos) return {vfolder};
            if (p == 0 || head[p - 1] == '\n') break;
            p++;
        }
        size_t e = p + 15;
        while (true) {
            size_t nl = head.find('\n', e);
            if (nl == std::string::npos) { val += head.substr(e); break; }
            val += head.substr(e, nl - e);
            if (nl + 1 < head.size() && (head[nl + 1] == ' ' || head[nl + 1] == '\t')) { e = nl + 1; continue; }
            break;
        }
        val = util::to_utf8(util::trim(util::replace_all(val, "\r", "")), "utf-8");
        std::vector<std::string> labels;
        std::string cur;
        bool q = false;
        for (char c : val) {
            if (c == '"') { q = !q; continue; }
            if (c == ',' && !q) { labels.push_back(util::trim(cur)); cur.clear(); continue; }
            cur += c;
        }
        labels.push_back(util::trim(cur));
        std::vector<std::string> out;
        for (auto& l : labels) if (!l.empty()) out.push_back(label_root + "/" + util::replace_all(l, "\\", "/"));
        return out.empty() ? std::vector<std::string>{vfolder} : out;
    }

    std::ofstream* staging=nullptr;
    bool indexed=false;
    int64_t consumed=0,skip=0,offset=0;
    std::string chain,expected,stamp;
    void restore(const fs::path& path) {
        if(fs::is_regular_file(path))
            stamp=std::to_string(fs::file_size(path))+":"+std::to_string(fs::last_write_time(path).time_since_epoch().count());
        if(!ctx->params.contains("resume"))return;
        auto r=ctx->params.at("resume");
        if(stamp!=r.at("stamp"))throw std::runtime_error("Import source changed");
        offset=r.at("offset"); skip=r.at("count"); expected=r.at("chain");
        n_new=r.at("new"); n_dup=r.at("dup");
        if(offset){
            consumed=skip; skip=0; chain=expected;
            latest=r.at("latest");gmail_labels=r.at("labels");skipped_deleted=r.at("deleted");
        }
    }

    void ingest(const std::string& raw, const std::string& vfolder, const std::string& source_path, bool keep_folder = false,
                bool seen = false, bool flagged = false) {
        if (ctx) ctx->check_cancel();
        if (raw.empty()) return;
        if(staging){
            *staging<<nlohmann::json::array({raw.size(),vfolder,source_path,keep_folder,seen,flagged,util::sha256_hex(raw)}).dump()<<'\n';
            staging->write(raw.data(),raw.size());
            return;
        }
        if(gmail_id){
            if(raw.find("\n\n")==raw.npos && raw.find("\r\n\r\n")==raw.npos)unknown(source_path);
            inspect_takeout(raw);
        }
        chain=util::sha256_hex(chain+util::sha256_hex(raw));
        ++consumed;
        if(skip){
            if(!--skip && chain!=expected)throw std::runtime_error("Import prefix changed");
            return;
        }
        std::vector<store::Location> locs;
        for (auto& v : (keep_folder ? std::vector<std::string>{vfolder} : vfolders(raw, vfolder))) {
            store::Location l;
            l.vfolder = v;
            l.source_type = "file";
            if(gmail_id){l.source_type="takeout";l.account_id=gmail_id;}
            l.source_path = source_path;
            locs.push_back(l);
        }
        if (!tx) tx = jobs::begin_import_batch();
        try {
            db::exec("SAVEPOINT msg");
            auto r = store::store_message(raw, locs, {}, seen, flagged);
            if (r.is_new && ctx) ctx->reserve_for_filters(r.id);
            db::exec("RELEASE msg");
            (r.is_new ? n_new : n_dup)++;
        } catch (const std::exception& e) {
            try { db::exec("ROLLBACK TO msg; RELEASE msg"); } catch (...) {}
            n_err++;
            if (ctx) ctx->log("ERRORE " + source_path + ": " + e.what());
        }
        if (ctx) ctx->processed_mail=n_new+n_dup;
        if (++pending >= 200 || std::chrono::steady_clock::now()-last_commit >= std::chrono::seconds(1)) commit();
        if (ctx) ctx->update(bytes_done, {}, summary());
    }

    void commit() {
        if (tx) {
            if(ctx && !n_err && !missing_stores && !skip){
                nlohmann::json point={{"cache",indexed},{"stamp",stamp},{"count",consumed},{"chain",chain},{"offset",offset},
                    {"new",n_new},{"dup",n_dup},{"latest",latest},{"labels",gmail_labels},{"deleted",skipped_deleted}};
                db::run("UPDATE jobs SET params=json_set(params,'$.resume',json(?)) WHERE id=?",point.dump(),ctx->id);
            }
            tx->commit(); tx.reset(); }
        pending = 0;
        last_commit=std::chrono::steady_clock::now();
        if (ctx) ctx->checkpoint();
    }
};

const std::vector<std::string> EML_EXT = {".eml", ".email", ".mht", ".rfc822"};
const std::vector<std::string> MBOX_EXT = {".mbox", ".mbx", ".mbs"};

bool has_ext(const std::string& low, const std::vector<std::string>& exts) {
    for (auto& e : exts) if (util::iends(low, e)) return true;
    return false;
}

std::string head_of(const fs::path& p, size_t n) {
    std::ifstream f(p, std::ios::binary);
    std::string s(n, '\0');
    f.read(s.data(), (std::streamsize)n);
    s.resize(size_t(f.gcount()));
    return s;
}

bool email_header(const std::string& h) {
    if (h.rfind("From ", 0) == 0 || h.empty()) return false;
    static const std::regex HDR("^[A-Za-z0-9-]{1,76}:[ \t]?.*");
    int checked = 0;
    for (auto& line : util::split(h, '\n')) {
        std::string l = line;
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (l.empty()) break;
        if (checked >= 3) break;
        if (l[0] == ' ' || l[0] == '\t') { checked++; continue; }
        if (!std::regex_match(l, HDR)) return false;
        checked++;
    }
    return checked > 0;
}

bool looks_like_eml(const fs::path& p) { return email_header(head_of(p,2048)); }

// Thunderbird: .msf is the index, the sibling without that suffix is the store.
// Never follow an index to a symlink outside the selected directory.
bool regular_store(const fs::path& file) {
    std::error_code ec;
    return fs::is_regular_file(fs::symlink_status(file, ec));
}

fs::path store_for_index(const fs::path& index) {
    auto stem = index.stem();
    if (stem == index.filename() || stem == "." || stem == "..") return {};
    return index.parent_path() / stem;
}

bool thunderbird_store(const fs::path& file) {
    auto index = file;
    index += ".msf";
    if (regular_store(index)) return true;
    if (util::iends(util::path_u8(file.parent_path().filename()), ".sbd")) return head_of(file,5) == "From ";
    if (file.has_extension()) return false;
    return head_of(file,5) == "From ";
}

std::string folder_name(const fs::path& dir) {
    auto name = util::path_u8(dir.filename());
    if (name.size() > 4 && util::iends(name, ".sbd")) name.resize(name.size()-4);
    return name;
}

unsigned mozilla_status(const std::string& raw) {
    // Read only top-level headers. Never inspect a forwarded message's flags.
    size_t pos = 0;
    while (pos < raw.size()) {
        auto end = raw.find('\n', pos);
        if (end == std::string::npos || end == pos || raw[pos] == '\r') break;
        constexpr std::string_view key = "X-Mozilla-Status:";
        if (end-pos >= key.size() && util::iequals(std::string_view(raw).substr(pos,key.size()),key)) {
            auto value = util::trim(raw.substr(pos+key.size(),end-pos-key.size()));
            if (value.size()!=4 || value.find_first_not_of("0123456789abcdefABCDEF")!=std::string::npos) return 0;
            return unsigned(std::stoul(value,nullptr,16));
        }
        pos = end+1;
    }
    return 0;
}

bool expunged(const std::string& raw) { return (mozilla_status(raw) & 8) != 0; }

// Maildir stores one unmodified message per file. Thunderbird uses cur/ and
// tmp/ and may omit new/. A copied cur/ can also arrive without its .msf.
bool real_dir(const fs::path& path) {
    std::error_code ec;
    return fs::is_directory(fs::symlink_status(path,ec));
}

bool is_maildir(const fs::path& path) {
    if (path.empty() || !real_dir(path)) return false;
    bool cur = real_dir(path / "cur"), fresh = real_dir(path / "new");
    if (!cur && !fresh) return false;
    auto index = path;
    index += ".msf";
    if ((cur && fresh) || real_dir(path / "tmp") || regular_store(index)) return true;
    // A folder merely called "new" is common. For a partial export require
    // actual messages in cur before treating the parent as a mailbox.
    if (!cur) return false;
    std::error_code ec;
    for (fs::directory_iterator it(path/"cur",ec), end; !ec && it!=end; it.increment(ec)) {
        if (regular_store(it->path()) && looks_like_eml(it->path())) return true;
    }
    return false;
}

bool maildir_bucket(const fs::path& dir) {
    auto name = dir.filename();
    return (name == "cur" || name == "new" || name == "tmp") && is_maildir(dir.parent_path());
}

void maildir_message(Importer& imp, const fs::path& file, const std::string& folder) {
    if (imp.ctx) imp.ctx->check_cancel();
    const auto name = util::path_u8(file.filename());
    if (name.empty() || name.front() == '.') return;
    std::error_code ec;
    auto size = fs::file_size(file,ec);
    if (!ec) imp.bytes_done += int64_t(size);
    std::string flags;
    auto sep = name.rfind(":2,");
    if (sep == std::string::npos) sep = name.rfind("!2,");
    if (sep != std::string::npos) flags = name.substr(sep+3);
    if (flags.find('T') != std::string::npos) { ++imp.skipped_deleted; return; }
    std::string raw;
    if (ec || !util::read_file(file,raw) || raw.size()!=size) {
        ++imp.n_err;
        if (imp.ctx) imp.ctx->log("Maildir: impossibile aprire " + util::path_u8(file));
        return;
    }
    if (expunged(raw)) { ++imp.skipped_deleted; return; }
    // Ignore metadata and broken files without a valid message header block.
    bool message = false;
    for (size_t pos=0; pos<raw.size();) {
        auto end = raw.find('\n',pos);
        auto line = std::string_view(raw).substr(pos,end-pos);
        if (line.empty() || line=="\r") break;
        auto colon = line.find(':');
        if (colon<32) {
            auto field = util::lower(std::string(line.substr(0,colon)));
            if (field=="from" || field=="to" || field=="date" || field=="message-id" ||
                field=="subject" || field=="received" || field=="mime-version" || field=="content-type") {
                message = true;
                break;
            }
        }
        if (end==std::string::npos) break;
        pos=end+1;
    }
    if (!message) {
        if (imp.ctx) imp.ctx->log("Maildir: ignorato (formato non riconosciuto): " + util::path_u8(file));
        return;
    }
    auto status = mozilla_status(raw);
    imp.ingest(raw,folder,util::path_u8(file),true,
               (status & 1) || flags.find('S')!=std::string::npos,
               (status & 4) || flags.find('F')!=std::string::npos);
}

// Process buckets incrementally, avoiding a list of millions of paths.
void read_bucket(Importer& imp, const fs::path& dir, const std::string& folder) {
    if (!real_dir(dir)) return;
    for (const auto& entry : fs::directory_iterator(dir)) {
        if (regular_store(entry.path())) maildir_message(imp,entry.path(),folder);
    }
}

// Confirm separators with a header lookahead. Some Thunderbird stores do not
// leave an empty line between records. Preserve ordinary "From ..." body lines.
bool next_is_header(std::istream& in) {
    auto pos = in.tellg();
    if (pos == std::streampos(-1)) return false;
    char c;
    bool ok = false;
    for (int i=0; i<128 && in.get(c); ++i) {
        if (c == ':') { ok = i>0; break; }
        if (c <= ' ' || c > '~') break;
    }
    in.clear();
    in.seekg(pos);
    if (!in) throw std::runtime_error("Thunderbird: cannot read mailbox");
    return ok;
}

// mbox (mboxrd): i messaggi iniziano con "From " dopo una riga vuota
template <class Emit>
void iter_mbox(std::istream& in, Emit&& emit, const std::function<void(int64_t)>& progress, bool thunderbird = false, int64_t* next=nullptr) {
    std::string buf, line;
    bool started = false, prev_blank = true;
    auto finish = [&] {
        if (buf.size() >= 4 && buf.compare(buf.size() - 4, 4, "\r\n\r\n") == 0) buf.resize(buf.size() - 2);
        else if (buf.size() >= 2 && buf.compare(buf.size() - 2, 2, "\n\n") == 0) buf.resize(buf.size() - 1);
        emit(buf);
        buf.clear();
    };
    while (std::getline(in, line)) {
        bool had_nl = !in.eof();
        if (had_nl) line += '\n';
        if (line.rfind("From ", 0) == 0 &&
            (!started || (thunderbird ? ((prev_blank || line.rfind("From - ",0)==0 ||
                line.find(':')!=std::string::npos) && next_is_header(in)) : prev_blank))) {
            if (started) { if(next)*next=int64_t(in.tellg())-int64_t(line.size()); finish(); progress((int64_t)in.tellg()); }
            started = true;
            prev_blank = false;
            continue;
        }
        if (started) {
            // mboxrd: ">From " -> "From ", ">>From " -> ">From "
            size_t k = 0;
            while (k < line.size() && line[k] == '>') k++;
            if (k > 0 && line.compare(k, 5, "From ") == 0) line.erase(0, 1);
            buf += line;
        }
        prev_blank = line == "\n" || line == "\r\n";
    }
    if (started && !buf.empty()) { if(next)*next=0; finish(); }
}

std::string emlx_body(const std::string& data) {
    size_t nl = data.find('\n');
    if (nl == std::string::npos) return data;
    size_t n = (size_t)atoll(data.substr(0, nl).c_str());
    return data.substr(nl + 1, n);
}

// ---------------------------------------------------------------- archivi
bool inside(const fs::path& base, const fs::path& p) {
    auto rel = p.lexically_normal().lexically_relative(base.lexically_normal());
    return !rel.empty() && *rel.begin() != "..";
}

void extract_zip(const fs::path& zip, const fs::path& dest, jobs::Ctx* ctx) {
    mz_zip_archive za{};
    std::string zp = util::path_u8(zip);
    // miniz apre i file con fopen: per i nomi Unicode si legge con le API wide e si apre dalla memoria se piccolo,
    // altrimenti tramite FILE* aperto con _wfopen
    FILE* f = open_path(zip, "rb");
    if (!f) throw std::runtime_error("impossibile aprire " + zp);
    _fseeki64(f, 0, SEEK_END);
    auto size = _ftelli64(f);
    _fseeki64(f, 0, SEEK_SET);
    if (!mz_zip_reader_init_cfile(&za, f, (mz_uint64)size, 0)) { fclose(f); throw std::runtime_error("zip non valido: " + zp); }
    struct ZipGuard {
        mz_zip_archive* za; FILE* f;
        ~ZipGuard() { mz_zip_reader_end(za); fclose(f); }
    } guard{&za,f};
    mz_uint n = mz_zip_reader_get_num_files(&za);
    for (mz_uint i = 0; i < n; i++) {
        if (ctx) ctx->update(_ftelli64(f),{}, "1/2 · Estrazione ZIP");
        mz_zip_archive_file_stat st;
        if(!mz_zip_reader_file_stat(&za,i,&st))throw std::runtime_error("ZIP metadata");
        if(st.m_is_directory)continue;
        std::string name = st.m_filename;
        // i nomi senza flag UTF-8 sono spesso in CP437/1252
        if (!(st.m_bit_flag & (1 << 11)) && !util::valid_utf8(name)) name = util::to_utf8(name, "cp850");
        fs::path target = (dest / util::u8path(util::replace_all(name, "\\", "/"))).lexically_normal();
        if (!inside(dest, target))throw std::runtime_error("ZIP path");
        std::error_code ec;
        fs::create_directories(target.parent_path(), ec);
        FILE* out = open_path(target, "wb");
        if (!out)throw std::runtime_error("ZIP output");
        struct Sink { FILE* file; jobs::Ctx* ctx; } sink{out,ctx};
        bool ok=mz_zip_reader_extract_to_callback(&za,i,[](void* arg,mz_uint64,const void* bytes,size_t n)->size_t{
            auto& target=*static_cast<Sink*>(arg);
            if (target.ctx && jobs::stopping(target.ctx->id)) return 0;
            return fwrite(bytes,1,n,target.file);
        },&sink,0);
        if (fclose(out)) ok=false;
        if (ctx) ctx->check_cancel();
        if(!ok)throw std::runtime_error("ZIP CRC: "+name);
    }

}

// Lettura a flusso di un file, eventualmente compresso con gzip (anche più membri concatenati)
bool extra_tar(const std::string& low) {
    return util::iends(low,".tar.bz2") || util::iends(low,".tbz2") || util::iends(low,".tar.xz");
}
class Reader {
public:
    explicit Reader(const fs::path& p) {
        f_ = open_path(p, "rb");
        if (!f_) throw std::runtime_error("impossibile aprire " + util::path_u8(p));
        unsigned char m[2] = {0, 0};
        size_t n = fread(m, 1, 2, f_);
        _fseeki64(f_, 0, SEEK_SET);
        gz_ = n == 2 && m[0] == 0x1f && m[1] == 0x8b;
        if (gz_) {
            try { if(!start_member())throw std::runtime_error("Invalid gzip"); }
            catch(...){fclose(f_);throw;}
        } else if (auto name=util::lower(util::path_u8(p));util::iends(name,".gz")||util::iends(name,".tgz")){
            fclose(f_);
            throw std::runtime_error("Missing gzip header");
        }
        else if (extra_tar(util::lower(util::path_u8(p)))) {
            xz_=n==2 && m[0]==0xfd && m[1]==0x37;
            bz_=n==2 && m[0]=='B' && m[1]=='Z';
            if (!(xz_ && lzma_stream_decoder(&lz_,256ull<<20,LZMA_CONCATENATED)==LZMA_OK)
                && !(bz_ && BZ2_bzDecompressInit(&bzstream_,0,0)==BZ_OK)) {
                fclose(f_);
                throw std::runtime_error("Invalid XZ/BZip2 header");
            }
        }
    }
    ~Reader() {
        if(xz_) lzma_end(&lz_);
        if(bz_) BZ2_bzDecompressEnd(&bzstream_);
        if (gz_ && init_) mz_inflateEnd(&zs_);
        if (f_) fclose(f_);
    }
    bool needs_trailer() const { return gz_ || xz_ || bz_; }
    int64_t position() const { return _ftelli64(f_)-int64_t(xz_ ? lz_.avail_in : bz_ ? bzstream_.avail_in : gz_ ? zs_.avail_in : 0); }
    // legge esattamente n byte (meno solo a fine file)
    size_t read(char* out, size_t n) {
        size_t got = 0;
        while (got < n) {
            size_t r = (xz_ || bz_) ? decompress(out+got,n-got) : gz_ ? read_gz(out + got, n - got) : fread(out + got, 1, n - got, f_);
            if (r == 0) break;
            got += r;
        }
        return got;
    }
    void skip(size_t n) {
        char buf[65536];
        while (n) {
            size_t k = read(buf, std::min(n, sizeof buf));
            if (!k) throw std::runtime_error("Archivio TAR incompleto");
            n -= k;
        }
    }

private:
    FILE* f_ = nullptr;
    bool gz_ = false, init_ = false, eof_ = false;
    bool xz_=false, bz_=false, finished_=false;
    lzma_stream lz_=LZMA_STREAM_INIT;
    bz_stream bzstream_{};
    size_t decompress(char* dst,size_t count) {
        const unsigned cap=unsigned(std::min<size_t>(count,65536));
        while(!finished_) {
            if(!(xz_ ? lz_.avail_in : bzstream_.avail_in)) {
                auto k=fread(in_,1,sizeof in_,f_);
                if(ferror(f_)) throw std::runtime_error("Archive read error");
                if(xz_) { lz_.next_in=in_; lz_.avail_in=k; }
                else { bzstream_.next_in=(char*)in_; bzstream_.avail_in=unsigned(k); }
            }
            unsigned used;
            if(xz_) {
                lz_.next_out=(uint8_t*)dst; lz_.avail_out=cap;
                auto rc=lzma_code(&lz_,feof(f_)?LZMA_FINISH:LZMA_RUN);
                finished_=rc==LZMA_STREAM_END;
                if(!finished_ && rc!=LZMA_OK) throw std::runtime_error("Invalid XZ stream");
                used=cap-lz_.avail_out;
            } else {
                bzstream_.next_out=dst; bzstream_.avail_out=cap;
                auto rc=BZ2_bzDecompress(&bzstream_);
                finished_=rc==BZ_STREAM_END;
                used=cap-bzstream_.avail_out;
                if(!finished_ && (rc!=BZ_OK || (!used && feof(f_) && !bzstream_.avail_in)))
                    throw std::runtime_error("Invalid BZip2 stream");
            }
            if(used) return used;
        }
        return 0;
    }
    mz_stream zs_{};
    unsigned char in_[1 << 16];

    void fill() {
        if (zs_.avail_in == 0) {
            size_t k = fread(in_, 1, sizeof in_, f_);
            zs_.next_in = in_;
            zs_.avail_in = (unsigned)k;
        }
    }
    int getb() {
        fill();
        if (!zs_.avail_in) return -1;
        zs_.avail_in--;
        return *zs_.next_in++;
    }
    uint32_t crc_=0, length_=0;
    uint32_t word(){
        uint32_t v=0;
        for(int i=0;i<4;i++){int b=getb();if(b<0)throw std::runtime_error("Truncated gzip");v|=uint32_t(b)<<(8*i);}
        return v;
    }
    bool start_member() {
        crc_=length_=0;
        if (init_) { mz_inflateEnd(&zs_); init_ = false; }
        int a = getb(), b = getb();
        if (a != 0x1f || b != 0x8b) return false;
        if(getb()!=8)throw std::runtime_error("Invalid gzip");
        int flg = getb();
        if(flg & 224)throw std::runtime_error("Invalid gzip flags");
        for (int i = 0; i < 6; i++) getb();
        if (flg & 4) { int lo=getb(),hi=getb(); if(hi<0)throw std::runtime_error("Truncated gzip"); for (int i=0;i<lo+hi*256;i++)getb(); }
        if (flg & 8) while (getb() > 0) {}
        if (flg & 16) while (getb() > 0) {}
        if (flg & 2) { getb(); getb(); }
        if (mz_inflateInit2(&zs_, -MZ_DEFAULT_WINDOW_BITS) != MZ_OK) return false;
        init_ = true;
        return true;
    }
    size_t read_gz(char* out, size_t n) {
        while (!eof_) {
            fill();
            zs_.next_out = (unsigned char*)out;
            zs_.avail_out = (unsigned)std::min<size_t>(n, 1 << 30);
            int r = mz_inflate(&zs_, MZ_NO_FLUSH);
            size_t produced = std::min<size_t>(n, 1 << 30) - zs_.avail_out;
            crc_=mz_crc32(crc_,reinterpret_cast<const unsigned char*>(out),produced);
            length_+=uint32_t(produced);
            if (r == MZ_STREAM_END) {
                if(word()!=crc_ || word()!=length_)throw std::runtime_error("Invalid gzip CRC or size");
                fill();
                if(!zs_.avail_in)eof_=true;else if(!start_member())throw std::runtime_error("Invalid gzip trailer");
                if (produced) return produced;
                continue;
            }
            if (r != MZ_OK && r != MZ_BUF_ERROR) throw std::runtime_error("archivio gzip danneggiato");
            if (produced) return produced;
            if (r == MZ_BUF_ERROR && zs_.avail_in == 0 && feof(f_)) throw std::runtime_error("Truncated gzip");
        }
        return 0;
    }
};

class GzipMailbox final : public std::streambuf {
    Reader reader;
    char data[65536];
public:
    explicit GzipMailbox(const fs::path& file) : reader(file) {}
    int64_t position() const { return reader.position(); }
    int_type underflow() override {
        auto n=reader.read(data,sizeof data);
        if (!n) return traits_type::eof();
        setg(data,data,data+n);
        return traits_type::to_int_type(*data);
    }
};

// POSIX PAX stores the actual size in a decimal record. GNU tar can use
// a signed base-256 field instead of the traditional 11 octal digits.
size_t tar_number(std::string_view v,int base) {
    size_t n=0;
    auto parsed=std::from_chars(v.data(),v.data()+v.size(),n,base);
    if (parsed.ec!=std::errc{} || parsed.ptr!=v.data()+v.size())
        throw std::runtime_error("TAR: invalid numeric field");
    return n;
}

size_t tar_size(const char* field) {
    const auto* b=reinterpret_cast<const unsigned char*>(field);
    if (b[0]&0x80) {
        if (b[0]!=0x80) throw std::runtime_error("TAR: invalid binary size");
        size_t size=0;
        for (int i=1;i<12;i++) {
            if (size>std::numeric_limits<size_t>::max()/256)
                throw std::runtime_error("TAR: size overflow");
            size=size*256+b[i];
        }
        return size;
    }
    auto octal=util::trim(std::string(field,strnlen(field,12)));
    return octal.empty()?0:tar_number(octal,8);
}

void pax_fields(const std::string& data,std::string& name,std::optional<size_t>& size) {
    std::string_view v(data);
    while (!v.empty()) {
        auto sep=v.find(' ');
        if (sep==v.npos) throw std::runtime_error("TAR: invalid PAX record");
        size_t length=tar_number(v.substr(0,sep),10);
        if (length<=sep+2 || length>v.size() || v[length-1]!='\n')
            throw std::runtime_error("TAR: invalid PAX record length");
        auto kv=v.substr(sep+1,length-sep-2);
        if (kv.substr(0,5)=="path=") name=std::string(kv.substr(5));
        if (kv.substr(0,5)=="size=") size=tar_number(kv.substr(5),10);
        v.remove_prefix(length);
    }
}

// Forward-only input for one component. Keep 128 bytes across refills for
// Thunderbird header lookahead. Neither padding nor the next header is exposed.
class TarInput final : public std::streambuf {
    Reader& rd;
    Importer& imp;
    const int64_t base;
    const size_t length;
    size_t loaded=0;
    std::vector<char> buf;
    size_t position() const { return loaded-size_t(egptr()-gptr()); }
    int_type underflow() override {
        if (gptr()<egptr()) return traits_type::to_int_type(*gptr());
        if (loaded==length) return traits_type::eof();
        size_t keep=std::min<size_t>(128,gptr()-eback());
        auto ptr=buf.data()+keep;
        std::memmove(buf.data(),gptr()-keep,keep);
        auto n=std::min<size_t>(65536,length-loaded);
        auto got=rd.read(ptr,n);
        loaded+=got;
        if (got!=n) throw std::runtime_error("Archivio TAR incompleto: "+imp.tar_entry+
            " ("+std::to_string(loaded)+"/"+std::to_string(length)+" B)");
        setg(buf.data(),ptr,ptr+n);
        imp.bytes_done=base+rd.position();
        if (imp.tx && std::chrono::steady_clock::now()-imp.last_commit>=std::chrono::seconds(1))
            imp.commit();
        if (imp.ctx) imp.ctx->update(imp.bytes_done,{},imp.summary());
        return traits_type::to_int_type(*ptr);
    }
    pos_type seekoff(off_type delta,std::ios_base::seekdir dir,std::ios_base::openmode) override {
        return dir==std::ios::cur && delta==0 ? pos_type(position()) : pos_type(-1);
    }
    pos_type seekpos(pos_type pos,std::ios_base::openmode) override {
        auto back=off_type(position())-off_type(pos);
        if (back<0 || back>gptr()-eback()) return pos_type(-1);
        gbump(-int(back));
        return pos;
    }
public:
    TarInput(Reader& reader,Importer& importer,int64_t offset,size_t size)
        : rd(reader),imp(importer),base(offset),length(size),buf(65536+128) {
        setg(buf.data(),buf.data(),buf.data());
    }
    std::string head() {
        if (sgetc()==traits_type::eof()) return {};
        return std::string(gptr(),std::min<size_t>(egptr()-gptr(),2048));
    }
    void drain() {
        while (sgetc()!=traits_type::eof()) gbump(int(egptr()-gptr()));
    }
};

void import_file(Importer&,const fs::path&,const std::string&);

void read_tar_entry(Importer& imp,TarInput& input,const fs::path& relative,const std::string& root,
                    const std::string& src) {
    auto name=util::path_u8(relative.filename());
    auto low=util::lower(name);
    auto parent=relative.parent_path();
    auto bucket=parent.filename();
    bool maildir=bucket=="cur" || bucket=="new";
    if (bucket=="tmp" || util::iends(low,".msf") || (maildir && name.front()=='.')) return;
    std::string folder=root;
    for (auto& dir:(maildir ? parent.parent_path() : parent)) folder+="/"+folder_name(dir);
    auto head=input.head();
    if (head.empty()) return;
    std::istream in(&input);
    in.exceptions(std::ios::badbit);
    const bool mbox=has_ext(low,MBOX_EXT);
    if (mbox || head.rfind("From ",0)==0) {
        const bool tb=!mbox && (!relative.has_extension() || util::iends(util::path_u8(bucket),".sbd"));
        if (mbox) for (auto& ext:MBOX_EXT) if (util::iends(low,ext)) { name.resize(name.size()-ext.size()); break; }
        folder+="/"+name;
        iter_mbox(in,[&](const std::string& raw) {
            if (tb && expunged(raw)) { ++imp.skipped_deleted; return; }
            imp.ingest(raw,folder,src,tb && raw.substr(0,16384).find("X-Gmail-Labels:")==std::string::npos);
        },[](int64_t){},tb);
        return;
    }
    const auto ext=util::lower(util::path_u8(relative.extension()));
    if (ext==".pst" || ext==".ost" || ext==".zip" || ext==".tgz" || ext==".tar" || extra_tar(low) || util::iends(low,".tar.gz")) {
        // Only formats requiring a file-based reader are spooled, one at a time.
        imp.commit();
        util::TempDir tmp(settings.work_dir);
        auto suffix=util::iends(low,".tar.gz") || ext==".bz2" || ext==".xz" ? ".tar"+ext : ext;
        auto local=tmp.path/util::u8path(util::safe_filename(name.substr(0,name.size()-suffix.size()))+suffix);
        if (imp.ctx) imp.ctx->log("File temporaneo: "+util::path_u8(local));
        std::ofstream out(local,std::ios::binary);
        out.exceptions(std::ios::failbit|std::ios::badbit);
        std::vector<char> block(65536);
        while (in.read(block.data(),block.size()) || in.gcount()) out.write(block.data(),in.gcount());
        out.close();
        auto base=imp.bytes_done;
        import_file(imp,local,folder);
        imp.bytes_done=base;
        return;
    }
    if (ext!=".msg" && ext!=".emlx" && !has_ext(low,EML_EXT) && !email_header(head)) {imp.unknown(name);return;}
    std::string data((std::istreambuf_iterator<char>(in)),std::istreambuf_iterator<char>());
    if (ext==".msg") {
        try { imp.ingest(msg::to_eml(data),folder,src); }
        catch (const jobs::Cancelled&) { throw; }
        catch (const std::exception& e) { ++imp.n_err; if (imp.ctx) imp.ctx->log("ERRORE "+src+": "+e.what()); }
    } else if (ext==".emlx") imp.ingest(emlx_body(data),folder,src);
    else if (maildir) {
        auto at=name.rfind(":2,");
        if (at==name.npos) at=name.rfind("!2,");
        auto flags=at==name.npos ? std::string() : name.substr(at+3);
        auto status=mozilla_status(data);
        if ((status&8) || flags.find('T')!=flags.npos) { ++imp.skipped_deleted; return; }
        imp.ingest(data,folder,src,true,(status&1)||flags.find('S')!=flags.npos,
                   (status&4)||flags.find('F')!=flags.npos);
    } else imp.ingest(data,folder,src);
}

void stream_tar(Importer& imp,const fs::path& file,const std::string& root) {
    Reader rd(file);
    auto base=imp.bytes_done;
    auto src=util::path_u8(file);
    struct Restore {
        Importer& imp;
        int64_t base;
        std::string entry;
        bool streaming;
        ~Restore() {
            imp.bytes_done=base;
            imp.tar_entry=std::move(entry);
            if (imp.ctx) imp.ctx->streaming=streaming;
        }
    } restore{imp,base,imp.tar_entry,imp.ctx && imp.ctx->streaming};
    if (imp.ctx) {
        imp.ctx->streaming=true;
        imp.ctx->log("TAR streaming: "+src);
        imp.ctx->update(base,{},"TAR · "+src,true);
    }
    char h[512];
    std::string longname;
    std::optional<size_t> extendedSize;
    for (;;) {
        auto bytes=rd.read(h,sizeof h);
        if (!bytes) throw std::runtime_error("Missing TAR trailer");
        if (bytes!=sizeof h) throw std::runtime_error("Archivio TAR incompleto");
        if (std::all_of(h,h+512,[](char c){ return c==0; })) {
            if(rd.read(h,512)!=512 || !std::all_of(h,h+512,[](char c){return !c;}))
                throw std::runtime_error("Invalid TAR trailer");
            if(rd.needs_trailer()) {
                char padding[65536];
                while(auto n=rd.read(padding,sizeof padding)){
                    if(imp.ctx)imp.ctx->check_cancel();
                    if(!std::all_of(padding,padding+n,[](char c){return !c;}))throw std::runtime_error("Invalid TAR padding");
                }
            }
            break;
        }
        unsigned checksum=0;
        int signedSum=0;
        for (int i=0;i<512;i++) {
            auto c=(i>=148 && i<156)?32:static_cast<unsigned char>(h[i]);
            checksum+=c;
            signedSum+=static_cast<signed char>(c);
        }
        auto stored=tar_number(util::trim(std::string(h+148,strnlen(h+148,8))),8);
        if (stored!=checksum && stored!=size_t(signedSum))
            throw std::runtime_error("TAR: invalid header checksum");
        std::string name(h,strnlen(h,100));
        char type=h[156];
        size_t size=tar_size(h+124);
        if (type=='L' || type=='x') {
            if (size>16*1024*1024) throw std::runtime_error("TAR: oversized metadata");
            std::string content(size,'\0');
            if (rd.read(content.data(),size)!=size) throw std::runtime_error("Archivio TAR incompleto");
            rd.skip((512-size%512)%512);
            if (type=='L') longname=std::string(content.c_str());
            else pax_fields(content,longname,extendedSize);
            continue;
        }
        if (extendedSize) { size=*extendedSize; extendedSize.reset(); }
        if (size>size_t(INT64_MAX)-511) throw std::runtime_error("TAR: size overflow");
        if (!longname.empty()) { name=longname; longname.clear(); }
        else if (std::string_view(h+257,6)==std::string_view("ustar\0",6) && h[345])
            name=std::string(h+345,strnlen(h+345,155))+"/"+name;
        size_t padded=(size+511)/512*512;
        if ((type!='0' && type!='\0') || name.empty() || name.back()=='/' || name.find('\0')!=name.npos) {
            rd.skip(padded); continue;
        }
        auto relative=util::u8path(util::replace_all(name,"\\","/")).lexically_normal();
        imp.tar_entry=util::truncate_utf8(util::sanitize_utf8(name),240);
        TarInput input(rd,imp,base,size);
        if (!relative.has_root_path() && !relative.empty() && !relative.filename().empty() &&
            relative!="." && *relative.begin()!="..")
            read_tar_entry(imp,input,relative,root,src+"!/"+util::sanitize_utf8(name));
        input.drain();
        rd.skip(padded-size);
        if (imp.ctx) imp.ctx->check_cancel();
    }
}

void import_path(Importer& imp, const fs::path& path, const std::string& vfolder);
int64_t walk_size(const fs::path&,jobs::Ctx*);

void import_pst(Importer& imp, const fs::path& fp, const std::string& vfolder) {
    if (settings.readpst.empty())
        throw std::runtime_error("per i file PST serve readpst.exe (vedi manuale, sezione PST) oppure converti il PST in mbox");
    util::TempDir tmp(settings.work_dir);
    if (imp.ctx) imp.ctx->log("converto PST " + util::path_u8(fp) + " con readpst");
    std::string out;
    int rc = util::run_process({util::path_u8(settings.readpst), "-e", "-D", "-8", "-b", "-q", "-t", "e", "-o",
                                util::path_u8(tmp.path), util::path_u8(fp)}, out, 24 * 3600,64*1024*1024,{},[&]{
                                    return imp.ctx && jobs::stopping(imp.ctx->id);
                                });
    if (imp.ctx) imp.ctx->check_cancel();
    if (rc != 0) throw std::runtime_error("readpst: " + util::truncate_utf8(out, 500));
    std::string name = util::path_u8(fp.stem());
    int64_t base = imp.bytes_done;
    std::error_code ec;
    std::vector<fs::path> files;
    for (auto it = fs::recursive_directory_iterator(tmp.path, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
        if (it->is_regular_file(ec)) files.push_back(it->path());
    std::sort(files.begin(), files.end());
    for (auto& p : files) {
        auto rel = p.parent_path().lexically_relative(tmp.path);
        std::string vf = vfolder + "/" + name + (rel.empty() || rel == "." ? "" : "/" + util::replace_all(util::path_u8(rel), "\\", "/"));
        std::string data;
        util::read_file(p, data);
        if (data.rfind("From ", 0) == 0) {
            std::istringstream in(data);
            iter_mbox(in, [&](const std::string& raw) { imp.ingest(raw, vf, util::path_u8(fp)); }, [](int64_t) {});
        } else {
            imp.ingest(data, vf, util::path_u8(fp));
        }
        if (imp.ctx) imp.ctx->check_cancel();
    }
    imp.bytes_done = base;
}

void import_file(Importer& imp, const fs::path& fp, const std::string& vfolder) {
    std::string name = util::path_u8(fp.filename());
    std::string low = util::lower(name);
    std::error_code ec;
    int64_t size = (int64_t)fs::file_size(fp, ec);
    if (ec) size = 0;
    std::string src = util::path_u8(fp);
    try {
        bool tb = thunderbird_store(fp);
        if (util::iends(low,".msf")) {
            // In a tree walk the sibling store has its own entry.
            auto mb = store_for_index(fp);
            if (!is_maildir(mb) && (!regular_store(mb) || fs::file_size(mb,ec)==0)) {
                ++imp.missing_stores;
                if (imp.ctx) imp.ctx->log("Indice Thunderbird senza posta locale: " + src);
            }
        } else if (util::iends(low,".mbox.gz") || util::iends(low,".mbx.gz")) {
            GzipMailbox buffer(fp);
            std::istream input(&buffer);
            input.exceptions(std::ios::badbit);
            auto folder=vfolder+"/"+name.substr(0,name.size()-(util::iends(low,".mbx.gz")?7:8));
            auto base=imp.bytes_done;
            iter_mbox(input,[&](const std::string& raw){
                if(imp.ctx)imp.ctx->check_cancel();
                imp.ingest(raw,folder,src);
            },[&](int64_t){imp.bytes_done=base+buffer.position();});
            imp.bytes_done=base;
        } else if (tb || has_ext(low,MBOX_EXT) || head_of(fp,5) == "From ") {
            std::string base_name = name;
            if (!tb) for (auto& e : MBOX_EXT) if (util::iends(base_name,e)) base_name.resize(base_name.size()-e.size());
            std::string vf = vfolder + "/" + base_name;
            int64_t base = imp.bytes_done;
            std::ifstream in(fp,std::ios::binary);
            if (!in) throw std::runtime_error("impossibile aprire " + src);
            if (tb && size && head_of(fp,5) != "From ")
                throw std::runtime_error("Casella Thunderbird non in formato mbox");
            bool direct=imp.ctx && src==imp.ctx->params.value("path","");
            if(direct && imp.offset && !in.seekg(imp.offset))throw std::runtime_error("Invalid mbox offset");
            iter_mbox(in,[&](const std::string& raw) {
                if (imp.ctx) imp.ctx->check_cancel();
                if (tb && expunged(raw)) { ++imp.skipped_deleted; return; }
                imp.ingest(raw,vf,src,tb);
            },[&](int64_t pos) { if (pos>0) imp.bytes_done = base+pos; },tb,direct?&imp.offset:nullptr);
            if (in.bad()) throw std::runtime_error("Errore di lettura mbox");
            imp.bytes_done = base;
        } else if (util::iends(low,".tgz") || extra_tar(low) || util::iends(low,".tar.gz") || util::iends(low,".tar")) {
            imp.commit();
            auto stem=name.substr(0,name.find('.'));
            stream_tar(imp,fp,vfolder+"/"+(stem.empty()?"archivio":stem));
            imp.commit();
        } else if (util::iends(low, ".zip")) {
            imp.commit();
            util::TempDir tmp(settings.work_dir);
            // Each nested archive has its own compressed and expanded byte totals.
            struct Phase {
                Importer& imp;
                int64_t base;
                std::optional<int64_t> total;
                ~Phase() {
                    --imp.archive_depth;
                    imp.bytes_done=base;
                    if (imp.ctx) imp.ctx->total=total;
                }
            } phase{imp,imp.bytes_done,imp.ctx ? imp.ctx->total : std::nullopt};
            ++imp.archive_depth;
            if (imp.ctx) {
                imp.ctx->log("estraggo archivio "+src+" → "+util::path_u8(tmp.path));
                imp.ctx->update(0,size,"1/2 · Estrazione",true);
            }
            extract_zip(fp, tmp.path, imp.ctx);
            imp.bytes_done=0;
            if (imp.ctx) imp.ctx->update(0,walk_size(tmp.path,imp.ctx),imp.summary(),true);
            std::string stem = name.substr(0, name.find('.'));
            import_path(imp, tmp.path, vfolder + "/" + (stem.empty() ? "archivio" : stem));
            imp.commit();
        } else if (util::iends(low, ".pst") || util::iends(low, ".ost")) {
            imp.commit();
            import_pst(imp, fp, vfolder);
        } else if (util::iends(low, ".msg")) {
            std::string data;
            util::read_file(fp, data);
            imp.ingest(msg::to_eml(data), vfolder, src);
        } else if (util::iends(low, ".emlx")) {
            std::string data;
            util::read_file(fp,data);
            imp.ingest(emlx_body(data), vfolder, src);
        } else if (has_ext(low, EML_EXT) || looks_like_eml(fp)) {
            std::string data;
            util::read_file(fp, data);
            imp.ingest(data, vfolder, src);
        } else {
            imp.unknown(src);
            if (imp.ctx) imp.ctx->log("ignorato (formato non riconosciuto): " + src);
        }
    } catch (const jobs::Cancelled&) {
        throw;
    } catch (const std::exception& e) {
        if (imp.ctx && imp.archive_depth==0 && imp.ctx->params.value("path","")==src &&
            (util::iends(low,".tgz") || extra_tar(low) || util::iends(low,".tar.gz") || util::iends(low,".tar") || util::iends(low,".zip") || util::iends(low,".mbox.gz") || util::iends(low,".mbx.gz"))) throw;
        imp.n_err++;
        if (imp.ctx) imp.ctx->log("ERRORE " + src + ": " + e.what());
    }
    imp.bytes_done += size;
    if (imp.ctx) imp.ctx->update(imp.bytes_done, {}, imp.summary());
}

void import_path(Importer& imp, const fs::path& path, const std::string& vfolder) {
    std::error_code ec;
    if (!fs::is_directory(path, ec)) { import_file(imp, path, vfolder); return; }
    const bool maildir = is_maildir(path);
    if (maildir) {
        if (imp.ctx) imp.ctx->log("Maildir: " + util::path_u8(path));
        read_bucket(imp,path/"cur",vfolder);
        read_bucket(imp,path/"new",vfolder);
    }
    // file della cartella, poi sottocartelle (ordinati)
    std::vector<fs::path> files, dirs;
    for (auto& e : fs::directory_iterator(path, fs::directory_options::skip_permission_denied, ec)) {
        if (e.is_symlink(ec)) continue;
        if (maildir) {
            auto name = e.path().filename();
            if (name=="cur" || name=="new" || name=="tmp") continue;
            if (e.is_regular_file(ec)) continue; // mailbox metadata
        }
        if (e.is_directory(ec)) dirs.push_back(e.path());
        else if (e.is_regular_file(ec)) files.push_back(e.path());
    }
    std::sort(files.begin(), files.end());
    std::sort(dirs.begin(), dirs.end());
    for (auto& f : files) {
        if (imp.ctx) imp.ctx->check_cancel();
        import_file(imp, f, vfolder);
    }
    for (auto& d : dirs) import_path(imp, d, vfolder + "/" + folder_name(d));
}

int64_t walk_size(const fs::path& p,jobs::Ctx* ctx) {
    std::error_code ec;
    if (fs::is_regular_file(p, ec)) return (int64_t)fs::file_size(p, ec);
    int64_t total = 0;
    for (auto it = fs::recursive_directory_iterator(p, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ctx) ctx->check_cancel();
        if (it->is_symlink(ec)) continue;
        if (it->is_directory(ec) && it->path().filename()=="tmp" && maildir_bucket(it->path())) {
            it.disable_recursion_pending();
            continue;
        }
        if (it->is_regular_file(ec)) total += (int64_t)it->file_size(ec);
    }
    return total;
}

}  // namespace

std::pair<json, std::string> run_import_job(jobs::Ctx& ctx) {
    fs::path path = util::u8path(ctx.params.at("path").get<std::string>());
    std::string vfolder = ctx.params.value("vfolder", "");
    if (vfolder.empty()) vfolder = "Import/" + util::path_u8(path.filename());
    std::error_code ec;
    if (!fs::exists(path, ec)) throw std::runtime_error("percorso inesistente: " + util::path_u8(path));
    bool index = fs::is_regular_file(path,ec) && util::iends(util::path_u8(path.filename()),".msf");
    if (index) {
        auto mb = store_for_index(path);
        if (!is_maildir(mb) && (!regular_store(mb) || fs::file_size(mb,ec)==0))
            throw std::runtime_error("Indice Thunderbird senza posta locale: " + util::path_u8(path));
        path = mb;
    }
    bool single = fs::is_regular_file(path,ec);
    auto bucket = single ? path.parent_path() : path;
    bool direct_bucket = maildir_bucket(bucket);
    bool direct_maildir = !single && is_maildir(path);
    if (direct_bucket && bucket.filename()=="tmp")
        throw std::runtime_error("Maildir: cartella temporanea esclusa");
    if (!ctx.params.value("explicit_vfolder",false)) {
        if (direct_bucket) vfolder = "Import/" + folder_name(bucket.parent_path());
        else if (direct_maildir) vfolder = "Import/" + folder_name(path);
        else if (index || (single && thunderbird_store(path))) vfolder = "Import";
        else if (fs::is_directory(path,ec) && util::iends(vfolder,".sbd")) vfolder.resize(vfolder.size()-4);
    }
    else if (direct_bucket || direct_maildir) {
        vfolder += "/" + folder_name(direct_bucket ? bucket.parent_path() : path);
    }
    ctx.update(0, walk_size(path,&ctx), "avvio", true);
    Importer imp{&ctx, ctx.params.value("explicit_vfolder", false) ? vfolder : "Gmail"};
    if(ctx.params.contains("portable_resume") && !ctx.params.contains("resume")){
        auto point=ctx.params.at("portable_resume");
        auto offset=point.at("offset").get<int64_t>();
        auto count=point.at("count").get<int64_t>();
        auto stamp=point.at("stamp").get<std::string>();
        if(!single || offset<=0 || uint64_t(offset)>fs::file_size(path) ||
           std::to_string(fs::file_size(path))!=stamp.substr(0,stamp.find(':')))
            throw std::runtime_error("Import source changed");
        std::ifstream input(path,std::ios::binary);
        int64_t next=0,n=0;
        std::string digest;
        struct Verified {};
        try{
            iter_mbox(input,[&](const std::string& raw){
                ctx.check_cancel();
                digest=util::sha256_hex(digest+util::sha256_hex(raw));
                if(++n==count)throw Verified{};
            },[](int64_t){},false,&next);
        }catch(const Verified&){}
        if(!next && input.eof())next=fs::file_size(path);
        if(n!=count || next!=offset || digest!=point.at("chain"))
            throw std::runtime_error("Import prefix changed");
        point["stamp"]=std::to_string(fs::file_size(path))+":"+std::to_string(fs::last_write_time(path).time_since_epoch().count());
        for(auto k:{"new","dup","latest","deleted"})point[k]=0;
        point["labels"]=false;
        ctx.params["resume"]=point;
        ctx.log("Resume MBOX · "+std::to_string(offset));
    }
    imp.restore(path);
    auto lower=util::lower(util::path_u8(path.filename()));
    imp.indexed=single && ctx.params.value("cache_stream",false) &&
        (extra_tar(lower) || util::iends(lower,".tgz") || util::iends(lower,".tar.gz") ||
         util::iends(lower,".zip") || util::iends(lower,".mbox.gz") || util::iends(lower,".mbx.gz"));
    auto cache=settings.work_dir/("resume-"+std::to_string(ctx.id)+"-"+util::sha256_hex(imp.stamp+util::path_u8(path)));
    auto partial=cache; partial+=".part";
    struct Cleanup{
        fs::path file,partial;
        bool active;
        ~Cleanup(){if(active){std::error_code ec;fs::remove(file,ec);fs::remove(partial,ec);}}
    } cleanup{cache,partial,imp.indexed};
    imp.gmail_id=ctx.params.value("gmail_account_id",int64_t(0));
    if(imp.gmail_id)imp.volumes(path);
    try {
        if(imp.indexed){
            if(!fs::exists(cache)){
                ctx.update(0,{}, "1/2 · Cache",true);
                std::ofstream out(partial,std::ios::binary|std::ios::trunc);
                out.exceptions(std::ios::badbit|std::ios::failbit);
#ifndef _WIN32
                fs::permissions(partial,fs::perms::owner_all,fs::perm_options::replace);
#endif
                imp.staging=&out;
                import_path(imp,path,vfolder);
                imp.staging=nullptr;
                if(imp.n_err || imp.missing_stores)throw std::runtime_error("Incomplete cache");
                out.close();
                fs::rename(partial,cache);
            }
            auto length=fs::file_size(cache);
            if(uint64_t(imp.offset)>length)throw std::runtime_error("Invalid cache offset");
            ctx.update(imp.offset,int64_t(length),"2/2 · Import",true);
            std::ifstream in(cache,std::ios::binary);
            if(!in.seekg(imp.offset))throw std::runtime_error("Cache unavailable");
            std::string header;
            while(std::getline(in,header)){
                ctx.check_cancel();
                auto row=nlohmann::json::parse(header);
                auto size=row.at(0).get<size_t>();
                if(size>length-uint64_t(in.tellg()))throw std::runtime_error("Truncated cache");
                std::string raw(size,'\0');
                if(!in.read(raw.data(),size)||util::sha256_hex(raw)!=row.at(6))
                    throw std::runtime_error("Invalid cache");
                imp.bytes_done=imp.offset=int64_t(in.tellg());
                imp.ingest(raw,row.at(1),row.at(2),row.at(3),row.at(4),row.at(5));
            }
            if(in.bad())throw std::runtime_error("Cache read failed");
        }else if (direct_bucket && single) maildir_message(imp,path,vfolder);
        else if (direct_bucket) read_bucket(imp,path,vfolder);
        else import_path(imp, path, vfolder);
        if(imp.skip)throw std::runtime_error("Incomplete import prefix");
        imp.commit();
    } catch (...) {
        try { imp.commit(); } catch (...) {}
        throw;
    }
    ctx.update(ctx.total ? *ctx.total : 0, {}, {}, true);
    if(imp.gmail_id){
        int64_t start=ctx.params.value("takeout_start",int64_t(0));
        if(!start && imp.gmail_labels && imp.latest>172800)start=imp.latest-172800;
        if(start && !imp.skipped_deleted && !imp.n_err && !imp.missing_stores && imp.n_new+imp.n_dup>0){
            auto identity=ctx.params.at("gmail_identity");
            db::run("UPDATE accounts SET sync_cursor=?,takeout_at=? WHERE id=? AND provider='gmail' AND host=? AND username=?",
                    start,start,imp.gmail_id,identity.at("host").get<std::string>(),identity.at("username").get<std::string>());
            if(!db::scalar("SELECT changes()"))throw std::runtime_error("Gmail: account changed");
            ctx.log("Takeout · Gmail → "+util::fmt_iso_utc(start));
        }else ctx.log("Takeout: no checkpoint");
    }
    return {{{"new", imp.n_new}, {"duplicates", imp.n_dup}, {"errors", imp.n_err}, {"missing_stores", imp.missing_stores}, {"skipped_deleted", imp.skipped_deleted}}, imp.summary()};
}


// Scan only local headers. The confirmation binds the account, cursor and
// exact message set. Links carry no UID and never authorize remote deletion.
std::pair<json,std::string> existing_takeout(jobs::Ctx& ctx) {
    auto& p=ctx.params;
    const auto aid=p.at("gmail_account_id").get<int64_t>();
    const auto folder=p.at("folder").get<std::string>();
    const auto identity=p.at("identity");
    auto account=[&](){
        return db::row("SELECT username,host,port,coalesce(takeout_at,0) AS takeout_at,coalesce(sync_cursor,0) AS sync_cursor,coalesce(last_sync_at,0) AS last_sync_at FROM accounts WHERE id=? AND provider='gmail'",aid);
    };
    if(account()!=identity)throw std::runtime_error("Gmail account changed");
    const auto preview=p.value("preview",int64_t(0));
    const std::string source=
        " FROM emails e WHERE e.purged_at IS NULL AND EXISTS (SELECT 1 FROM email_locations l "
        "WHERE l.email_id=e.id AND l.hidden=0 AND (l.vfolder=?1 OR instr(l.vfolder,?1||'/')=1)) "
        "AND EXISTS (SELECT 1 FROM email_locations f WHERE f.email_id=e.id AND f.source_type IN ('file','takeout'))";
    auto count=[&](){return db::scalar("SELECT count(*)"+source,folder);};
    auto total=count();
    int64_t last=0,n=0,latest=0,dated=0;
    std::string digest;
    std::vector<int64_t> ids;
    ctx.update(0,total,folder,true);
    for(;;){
        auto before=last;
        {
            auto q=db::q("SELECT e.id,e.raw_sha256,substr(e.skel,1,70000)"+source+
                         " AND e.id>?2 ORDER BY e.id LIMIT 256",folder,last);
            while(q.step()){
                last=q.i64(0);++n;
                auto data=q.blob(2);
                mz_stream z{};
                if(mz_inflateInit(&z)!=MZ_OK)throw std::runtime_error("Takeout: inflate");
                char head[65536];
                z.next_in=(const unsigned char*)data.data();z.avail_in=(unsigned)data.size();
                z.next_out=(unsigned char*)head;z.avail_out=sizeof head;
                int rc=mz_inflate(&z,MZ_NO_FLUSH);
                auto size=z.total_out;
                mz_inflateEnd(&z);
                if(rc!=MZ_STREAM_END && !(rc==MZ_OK && size==sizeof head))
                    throw std::runtime_error("Takeout: invalid compressed header");
                Importer info{nullptr,""};
                info.inspect_takeout(std::string(head,size));
                if(!info.gmail_labels)continue;
                ids.push_back(last);
                digest=util::sha256_hex(digest+std::to_string(last)+":"+q.str(1));
                if(info.latest){++dated;latest=std::max(latest,info.latest);}
            }
        }
        ctx.update(n,total,folder);
        if(last==before)break;
    }
    int64_t since=latest>172800?latest-172800:0;
    json result={{"count",ids.size()},{"scanned",n},{"dated",dated},{"digest",digest},
        {"latest",latest?util::fmt_iso_utc(latest):""},{"since",since?util::fmt_iso_utc(since):""}};
    if(!preview)return {result,"Takeout: "+std::to_string(ids.size())+" / "+std::to_string(n)};
    ctx.flush(true);
    db::Tx tx;
    auto prior=db::row("SELECT result FROM jobs WHERE id=? AND status='done' AND type='takeout_link'",preview);
    if(ids.empty() || prior.is_null() || prior.at("result")!=result || account()!=identity || count()!=n)
        throw std::runtime_error("Takeout: repeat preview");
    since=p.value("since",since);
    if(since<=0 || since>util::now())throw std::runtime_error("Takeout: invalid date");
    db::exec("DROP TABLE IF EXISTS temp.takeout_ids;CREATE TEMP TABLE takeout_ids(id INTEGER PRIMARY KEY)");
    for(auto id:ids)db::run("INSERT INTO takeout_ids VALUES(?)",id);
    if(db::scalar("SELECT count(*)"+source+" AND e.id IN (SELECT id FROM takeout_ids)",folder)!=int64_t(ids.size()) ||
       db::scalar("SELECT EXISTS(SELECT 1 FROM email_locations l JOIN takeout_ids t ON t.id=l.email_id "
                  "WHERE l.source_type='takeout' AND l.account_id<>?)",aid))
        throw std::runtime_error("Takeout: folder changed or linked to another account");
    db::run("INSERT INTO email_locations(email_id,vfolder,source_type,account_id,hidden,created_at) "
            "SELECT id,?,'takeout',?,1,? FROM takeout_ids t WHERE NOT EXISTS "
            "(SELECT 1 FROM email_locations l WHERE l.email_id=t.id AND l.account_id=? AND l.source_type='takeout')",
            folder,aid,util::now(),aid);
    db::exec("DROP TABLE temp.takeout_ids");
    db::run("UPDATE accounts SET sync_cursor=?,takeout_at=? WHERE id=?",since,since,aid);
    tx.commit();
    result["applied"]=util::fmt_iso_utc(since);
    return {result,"Gmail · "+std::to_string(ids.size())+" → "+util::fmt_iso_utc(since)};
}
}  // namespace importer
