#include "extract.h"
#include "jobs.h"
#include <curl/curl.h>
#ifndef _WIN32
#include <unistd.h>
#endif

#include <algorithm>
#include <chrono>
#include <map>
#include <mutex>
#include <regex>
#include <set>
#include <thread>

#include "config.h"
#include "db.h"
#include "lang.h"
#include "log.h"
#include "mime.h"
#include "miniz.h"
#include "msg.h"
#include "oldoffice.h"
#include "store.h"
#include "util.h"

namespace extract {

namespace {

const std::map<std::string, std::string> EXT_MIME = {
    {".pdf", "application/pdf"}, {".txt", "text/plain"}, {".csv", "text/csv"}, {".htm", "text/html"},
    {".html", "text/html"}, {".eml", "message/rfc822"}, {".msg", "application/vnd.ms-outlook"},
    {".jpg", "image/jpeg"}, {".jpeg", "image/jpeg"}, {".png", "image/png"}, {".gif", "image/gif"},
    {".tif", "image/tiff"}, {".tiff", "image/tiff"}, {".bmp", "image/bmp"}, {".webp", "image/webp"},
    {".ics", "text/calendar"}, {".vcf", "text/vcard"}, {".xml", "text/xml"}, {".json", "text/plain"},
    {".md", "text/plain"}, {".log", "text/plain"}, {".rtf", "application/rtf"}, {".svg", "image/svg+xml"},
    {".svgz", "image/svg+xml"}, {".dxf", "image/vnd.dxf"}, {".eps", "application/postscript"},
    {".ps", "application/postscript"}, {".zip", "application/zip"},
    {".docx", "application/vnd.openxmlformats-officedocument.wordprocessingml.document"},
    {".docm", "application/vnd.openxmlformats-officedocument.wordprocessingml.document"},
    {".xlsx", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet"},
    {".xlsm", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet"},
    {".pptx", "application/vnd.openxmlformats-officedocument.presentationml.presentation"},
    {".odt", "application/vnd.oasis.opendocument.text"}, {".ods", "application/vnd.oasis.opendocument.spreadsheet"},
    {".odp", "application/vnd.oasis.opendocument.presentation"}, {".doc", "application/msword"},
    {".xls", "application/vnd.ms-excel"}, {".ppt", "application/vnd.ms-powerpoint"},
};

std::string ext_of(const std::string& fn) {
    size_t d = fn.rfind('.');
    return d == std::string::npos ? "" : util::lower(fn.substr(d));
}

std::string sniff_type(std::string ct, const std::string& fn, const std::string& data) {
    ct = util::lower(ct.empty() ? "application/octet-stream" : ct);
    std::string ext = ext_of(fn);
    static const std::set<std::string> generic = {"application/octet-stream", "application/x-octet-stream",
        "binary/octet-stream", "application/unknown", "application/download", "application/force-download",
        "application/x-download", "application/x-msdownload"};
    if (generic.count(ct)) {
        auto it = EXT_MIME.find(ext);
        if (it != EXT_MIME.end()) return it->second;
        // firme dei formati più comuni
        if (data.rfind("%PDF", 0) == 0) return "application/pdf";
        if (data.rfind("\x89PNG", 0) == 0) return "image/png";
        if (data.rfind("\xFF\xD8\xFF", 0) == 0) return "image/jpeg";
        if (data.rfind("GIF8", 0) == 0) return "image/gif";
        if (data.rfind("II*", 0) == 0 || data.rfind("MM\0*", 0) == 0) return "image/tiff";
        if (data.rfind("PK\x03\x04", 0) == 0) return "application/zip";
        if (data.rfind("{\\rtf", 0) == 0) return "application/rtf";
        if (data.rfind("%!PS", 0) == 0) return "application/postscript";
        return ct;
    }
    if (ext == ".pdf" && ct.find("pdf") == std::string::npos) return "application/pdf";
    auto it = EXT_MIME.find(ext);
    if ((ct == "application/zip" || ct == "application/x-zip-compressed") && it != EXT_MIME.end()) return it->second;
    return ct;
}

// ---------------------------------------------------------------- OCR (Tesseract)
std::set<std::string> g_tess_langs;
std::once_flag g_tess_once;

const std::set<std::string>& tess_langs() {
    std::call_once(g_tess_once, [] {
        if (settings.tesseract.empty()) return;
        std::string out;
        std::vector<std::string> args{util::path_u8(settings.tesseract), "--list-langs"};
        if (!settings.tessdata.empty()) { args.push_back("--tessdata-dir"); args.push_back(util::path_u8(settings.tessdata)); }
        util::run_process(args, out, 60);
        auto lines = util::split(out, '\n');
        for (size_t i = 0; i < lines.size(); i++) {
            std::string l = util::trim(lines[i]);
            if (l.empty() || l.find(' ') != std::string::npos || l.find(':') != std::string::npos) continue;
            g_tess_langs.insert(l);
        }
        LOG("Tesseract: lingue disponibili " << g_tess_langs.size());
    });
    return g_tess_langs;
}

std::vector<std::string> priority_langs() {
    auto& av = tess_langs();
    std::vector<std::string> out;
    for (auto& iso : settings.lang_priority) {
        std::string t = iso_to_tess(iso);
        if (!t.empty() && av.count(t)) out.push_back(t);
    }
    if (out.empty()) {
        if (av.count("eng")) out.push_back("eng");
        else if (!av.empty()) out.push_back(*av.begin());
    }
    return out;
}

using Clock = std::chrono::steady_clock;
std::string tesseract(const fs::path& img, const std::vector<std::string>& langs, Clock::time_point deadline) {
    std::string out;
    std::vector<std::string> args{util::path_u8(settings.tesseract), util::path_u8(img), "stdout", "-l", util::join(langs, "+"), "--psm", "3"};
    if (!settings.tessdata.empty()) { args.push_back("--tessdata-dir"); args.push_back(util::path_u8(settings.tessdata)); }
    int timeout=settings.extract_timeout;
    if(deadline!=Clock::time_point::max()){
        auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(deadline-Clock::now()).count();
        if(ms<=0)throw std::runtime_error("timeout (OCR)");
        timeout=static_cast<int>((ms+999)/1000);
    }
    int rc = util::run_process(args, out, timeout);
    if (rc == -2) throw std::runtime_error("timeout (OCR)");
    if (rc == -1) throw std::runtime_error("impossibile avviare tesseract");
    if (rc != 0) throw std::runtime_error("Tesseract: OCR fallito");
    return util::sanitize_utf8(out);
}

// OCR di più immagini con scelta della lingua sul primo campione utile
std::pair<std::string, std::string> ocr_images(const std::vector<fs::path>& imgs, int seconds=0) {
    std::vector<std::chrono::steady_clock::duration> budget(imgs.size(),std::chrono::seconds(seconds ? seconds : settings.ocr_image_timeout));
    auto recognize=[&](size_t i,const std::vector<std::string>& languages){
        auto start=Clock::now();
        auto result=tesseract(imgs[i],languages,start+budget[i]);
        budget[i]-=Clock::now()-start;
        return result;
    };
    if (imgs.empty() || settings.tesseract.empty()) return {"", ""};
    auto prio = priority_langs();
    if (prio.empty()) throw std::runtime_error("Tesseract senza lingue (file .traineddata mancanti)");
    auto& av = tess_langs();
    std::vector<std::string> texts, chosen;
    std::string iso_found;
    for (size_t i = 0; i < imgs.size(); i++) {
        if (chosen.empty()) {
            std::string first = recognize(i, prio);
            std::string sample = util::join(texts, "\n") + "\n" + first;
            if (util::trim(sample).size() < 40 && i + 1 < imgs.size()) { texts.push_back(first); continue; }
            std::string iso = lang::detect(sample, settings.lang_priority);
            std::string tl = iso_to_tess(iso);
            if (!iso.empty() && av.count(tl)) {
                chosen = {tl};
                iso_found = iso;
                if (prio != chosen) {
                    texts.clear();
                    for (size_t k = 0; k <= i; k++) texts.push_back(recognize(k, chosen));
                } else texts.push_back(first);
            } else {
                chosen = prio;
                iso_found = settings.lang_priority.empty() ? "" : settings.lang_priority[0];
                texts.push_back(first);
            }
        } else {
            texts.push_back(recognize(i, chosen));
        }
    }
    for (auto& t : texts) t = util::trim(t);
    return {util::join(texts, "\n\f"), iso_found};
}

// ---------------------------------------------------------------- PDF
int pdf_pages_count(const std::string& /*text*/, const std::string& data) {
    // conteggio approssimato degli oggetti "/Type /Page" (non "/Pages"): basta se pdftotext non restituisce nulla
    int n = 0;
    size_t p = 0;
    while ((p = data.find("/Type", p)) != std::string::npos) {
        size_t q = p + 5;
        while (q < data.size() && (data[q] == ' ' || data[q] == '\r' || data[q] == '\n')) q++;
        if (data.compare(q, 5, "/Page") == 0 && (q + 5 >= data.size() || data[q + 5] != 's')) n++;
        p = q;
    }
    return n;
}

Result pdf_extract(const std::string& data) {
    Result r;
    if (settings.pdftotext.empty()) {
        r.status = "skipped";
        r.error = "pdftotext non configurato (vedi manuale: Poppler)";
        return r;
    }
    util::TempDir td(settings.work_dir);
    fs::path p = td.path / L"doc.pdf";
    util::write_file(p, data);
    std::string out;
    int rc = util::run_process({util::path_u8(settings.pdftotext), "-layout", "-enc", "UTF-8", util::path_u8(p), "-"}, out,
                               settings.extract_timeout);
    if (rc == -2) throw std::runtime_error("timeout (pdftotext)");
    std::vector<std::string> pages = util::split(util::sanitize_utf8(out), '\f');
    if (!pages.empty() && util::trim(pages.back()).empty()) pages.pop_back();
    if (pages.empty()) {
        if (out.find("Incorrect password") != std::string::npos || out.find("password") != std::string::npos)
            throw std::runtime_error("PDF protetto da password");
        int n = pdf_pages_count(out, data);
        pages.assign(size_t(std::max(n, 0)), "");
    }
    std::vector<int> weak;
    for (size_t i = 0; i < pages.size(); i++)
        if ((int)util::trim(pages[i]).size() < settings.pdf_min_chars_per_page) weak.push_back(int(i) + 1);
    r.method = "pdftotext";
    if (settings.ocr_enabled && !weak.empty() && !settings.tesseract.empty() && !settings.pdftoppm.empty()) {
        std::vector<std::pair<int, fs::path>> imgs;
        for (int pg : weak) {
            if ((int)imgs.size() >= settings.ocr_max_pdf_pages) break;
            fs::path prefix = td.path / (L"pg" + std::to_wstring(pg));
            std::string o;
            int rc2 = util::run_process({util::path_u8(settings.pdftoppm), "-r", std::to_string(settings.ocr_dpi), "-gray", "-png",
                                         "-f", std::to_string(pg), "-l", std::to_string(pg), "-singlefile", util::path_u8(p),
                                         util::path_u8(prefix)}, o, settings.extract_timeout);
            if (rc2 == -2) throw std::runtime_error("timeout (pdftoppm)");
            fs::path png = prefix;
            png += L".png";
            std::error_code ec;
            if (fs::exists(png, ec)) imgs.push_back({pg, png});
        }
        std::vector<fs::path> paths;
        for (auto& [_, q] : imgs) paths.push_back(q);
        auto [text, iso] = ocr_images(paths);
        auto parts = util::split(text, '\f');
        for (size_t k = 0; k < imgs.size() && k < parts.size(); k++) {
            std::string t = util::trim(parts[k]);
            if (!t.empty()) { pages[size_t(imgs[k].first - 1)] = t; r.ocr = true; }
        }
        if (r.ocr) { r.method += "+ocr"; r.lang = iso; }
    }
    r.text = util::join(pages, "\n\f");
    return r;
}

// Some libtiff/Leptonica builds return success even when a strip lies past EOF.
// Validate classic TIFF directory and strip/tile bounds before invoking OCR.
// Delegate BigTIFF and non-TIFF codecs to the external decoder.
void check_image(const std::string& data) {
    const size_t size=data.size();
    if (size<2 || (data.compare(0,2,"II") && data.compare(0,2,"MM"))) return;
    auto require=[](bool ok){
        if(!ok) throw std::runtime_error("TIFF: truncated or invalid image data");
    };
    const bool little=data[0]=='I';
    auto read=[&](size_t offset, size_t width)->size_t{
        require(offset<=size && width<=size-offset);
        size_t value=0;
        for(size_t i=0;i<width;++i)
            value=(value<<8) | static_cast<unsigned char>(data[offset+(little?width-i-1:i)]);
        return value;
    };
    if(read(2,2)!=42) return;
    size_t dir=read(4,4);
    std::set<size_t> visited;
    size_t budget=size;
    require(dir!=0);
    while(dir){
        require(dir>=8 && visited.size()<65536 && visited.insert(dir).second);
        const size_t count=read(dir,2);
        require(count<=budget/12);
        budget-=count*12;
        struct Table {size_t pos=0, width=0, n=0;};
        Table offsets, lengths;
        for(size_t i=0;i<count;++i){
            const auto entry=dir+2+i*12;
            const auto tag=read(entry,2);
            if(tag!=273 && tag!=279 && tag!=324 && tag!=325)continue;
            const auto type=read(entry+2,2);
            require(type==3 || type==4);
            const size_t width=type==3?2:4;
            const auto n=read(entry+4,4);
            require(n && n<=budget/width);
            budget-=n*width;
            const auto pos=n*width<=4?entry+8:read(entry+8,4);
            require(pos<=size && n*width<=size-pos);
            auto& dst=(tag==273 || tag==324)?offsets:lengths;
            dst={pos,width,n};
        }
        // Some uncompressed single-strip files omit byte counts.
        if(offsets.n && lengths.n){
            require(offsets.n==lengths.n);
            for(size_t i=0;i<offsets.n;++i){
                auto start=read(offsets.pos+i*offsets.width,offsets.width);
                auto bytes=read(lengths.pos+i*lengths.width,lengths.width);
                require(start<=size && bytes<=size-start);
            }
        }
        dir=read(dir+2+count*12,4);
    }
}

Result image_extract(const std::string& data, const std::string& type) {
    Result r;
    if (!settings.ocr_enabled) { r.status = "skipped"; r.error = "OCR disabilitato"; return r; }
    if (settings.tesseract.empty()) { r.status = "skipped"; r.error = "tesseract non configurato (vedi manuale)"; return r; }
    if ((int)data.size() < settings.ocr_min_image_bytes) { r.status = "skipped"; r.error = "immagine troppo piccola per OCR"; return r; }
    static const std::map<std::string, std::wstring> EXT = {{"image/jpeg", L".jpg"}, {"image/jpg", L".jpg"}, {"image/pjpeg", L".jpg"},
        {"image/png", L".png"}, {"image/gif", L".gif"}, {"image/tiff", L".tif"}, {"image/bmp", L".bmp"}, {"image/x-ms-bmp", L".bmp"},
        {"image/webp", L".webp"}};
    auto it = EXT.find(type);
    if (it == EXT.end()) { r.status = "skipped"; r.error = "formato immagine non leggibile per l'OCR (" + type + ")"; return r; }
    util::TempDir td(settings.work_dir);
    fs::path p = td.path / (L"img" + it->second);
    check_image(data);
    if(!util::write_file(p, data))throw std::runtime_error("OCR: temporary image write failed");
    // Never use a sender-provided path, extension or decoder. Rasterize in a
    // separate, bounded process and hand only its normalized result to OCR.
    if(!settings.magick.empty()) {
        // Preserve all TIFF pages; other images (including animations) use their first frame.
        const bool pages=type=="image/tiff";
        auto png=td.path/(pages?"decoded.tiff":"decoded.png");
        std::string err;
        std::string coder=util::path_u8(p.extension()).substr(1);
        auto rc=util::run_process({util::path_u8(settings.magick),"-limit","thread","1",
            "-limit","memory","128MiB","-limit","map","256MiB","-limit","disk","256MiB",
            "-limit","width","32000","-limit","height","32000",
            coder+":"+util::path_u8(p)+(pages?"":"[0]"),"-auto-orient","-strip","-resize","5000x5000>",
            (pages?"TIFF:":"PNG:")+util::path_u8(png)},err,settings.ocr_image_timeout,4096,td.path);
        if(rc==-2) throw std::runtime_error("timeout (image decode)");
        if(rc || !fs::is_regular_file(png) || !fs::file_size(png) || fs::file_size(png)>settings.max_extract_bytes)
            throw std::runtime_error("ImageMagick: image decode failed");
        p=png;
    }
    auto [text, iso] = ocr_images({p}, settings.ocr_image_timeout);
    r.text = text;
    r.lang = iso;
    r.method = "ocr";
    r.ocr = true;
    return r;
}

// ---------------------------------------------------------------- XML / Office / OpenDocument
std::string xml_text(const std::string& xml, const std::set<std::string>& para_tags) {
    std::string out;
    out.reserve(xml.size() / 3);
    size_t i = 0;
    while (i < xml.size()) {
        if (xml[i] == '<') {
            size_t e = xml.find('>', i);
            if (e == std::string::npos) break;
            std::string tag = xml.substr(i + 1, e - i - 1);
            bool closing = !tag.empty() && tag[0] == '/';
            std::string name = tag.substr(closing ? 1 : 0, tag.find_first_of(" \t\r\n/", closing ? 1 : 0) - (closing ? 1 : 0));
            if ((closing || (!tag.empty() && tag.back() == '/')) && para_tags.count(name)) out += '\n';
            else if (name == "w:tab" || name == "text:tab" || name == "c" || name == "table:table-cell") out += '\t';
            else if (name == "w:br" || name == "a:br" || name == "text:line-break") out += '\n';
            i = e + 1;
            continue;
        }
        size_t e = xml.find('<', i);
        if (e == std::string::npos) e = xml.size();
        out += util::decode_entities(std::string_view(xml).substr(i, e - i));
        i = e;
    }
    return out;
}

std::string zip_read(mz_zip_archive& za, mz_uint idx, size_t limit) {
    mz_zip_archive_file_stat st;
    if (!mz_zip_reader_file_stat(&za, idx, &st) || st.m_uncomp_size > limit) return {};
    size_t n = 0;
    void* p = mz_zip_reader_extract_to_heap(&za, idx, &n, 0);
    if (!p) return {};
    std::string s((char*)p, n);
    mz_free(p);
    return s;
}

Result extract_inner(const std::string& ct, const std::string& fn, const std::string& charset, const std::string& data, int depth);

// OCR only the media directories, not thumbnails or external references.
void office_images(mz_zip_archive& za,Result& r) {
    if(!settings.ocr_enabled || settings.tesseract.empty()) return;
    std::set<std::string> seen;
    size_t remaining=settings.max_extract_bytes;
    int count=0;
    for(mz_uint i=0;i<mz_zip_reader_get_num_files(&za) && count<settings.ocr_office_limit;i++){
        mz_zip_archive_file_stat st{};
        if(!mz_zip_reader_file_stat(&za,i,&st) || st.m_uncomp_size>remaining ||
           st.m_uncomp_size<size_t(std::max(0,settings.ocr_min_image_bytes))) continue;
        auto name=util::lower(st.m_filename);
        if(name.rfind("word/media/",0) && name.rfind("xl/media/",0) &&
           name.rfind("ppt/media/",0) && name.rfind("pictures/",0)) continue;
        auto bytes=zip_read(za,i,remaining);
        if(bytes.empty()) continue;
        remaining-=bytes.size();
        if(!seen.insert(util::sha256_hex(bytes)).second) continue;
        auto type=sniff_type("application/octet-stream",name,bytes);
        if(type.rfind("image/",0)!=0) continue;
        ++count;
        try {
            auto result=image_extract(bytes,type);
            if(!result.ocr) continue;
            if(!r.ocr) r.method+="+ocr";
            r.ocr=true;
            if(!result.text.empty() && r.text.size()<settings.max_index_chars)
                r.text+="\n"+result.text;
        } catch(const std::exception& e) {
            LOG("OCR Office: "<<e.what());
        }
    }
}

Result office_zip(const std::string& data, const std::string& fn, int depth) {
    Result r;
    mz_zip_archive za{};
    if (!mz_zip_reader_init_mem(&za, data.data(), data.size(), 0)) throw std::runtime_error("file zip/Office danneggiato");
    mz_uint n = mz_zip_reader_get_num_files(&za);
    std::vector<std::pair<std::string, mz_uint>> names;
    for (mz_uint i = 0; i < n; i++) {
        char buf[1024];
        mz_zip_reader_get_filename(&za, i, buf, sizeof buf);
        names.push_back({buf, i});
    }
    static const std::regex office_re(
        "^(word/(document|header\\d*|footer\\d*|footnotes|endnotes|comments)\\.xml|xl/sharedStrings\\.xml|"
        "xl/worksheets/sheet\\d+\\.xml|ppt/slides/slide\\d+\\.xml|ppt/notesSlides/notesSlide\\d+\\.xml|content\\.xml)$");
    std::vector<std::pair<std::string, mz_uint>> targets;
    for (auto& nm : names) if (std::regex_match(nm.first, office_re)) targets.push_back(nm);
    // ordine naturale delle diapositive/fogli (slide2 prima di slide10)
    std::sort(targets.begin(), targets.end(), [](auto& a, auto& b) {
        return a.first.size() != b.first.size() ? a.first.size() < b.first.size() : a.first < b.first;
    });
    const std::set<std::string> para = {"w:p", "a:p", "text:p", "text:h", "row", "si", "table:table-row", "text:list-item"};
    std::string out;
    if (!targets.empty()) {
        for (auto& [name, idx] : targets) {
            std::string xml = zip_read(za, idx, settings.max_extract_bytes);
            // nei fogli Excel i valori numerici restano; il testo è in sharedStrings
            out += xml_text(xml, para) + "\n";
        }
        r.method = "office";
    } else {
        // archivio zip generico: elenco dei file e testo dei documenti contenuti
        r.method = "zip";
        for (auto& [name, idx] : names) {
            out += "[" + name + "]\n";
            if (depth >= 2 || name.empty() || name.back() == '/') continue;
            std::string inner = zip_read(za, idx, 50u * 1024 * 1024);
            if (inner.empty()) continue;
            try {
                Result ir = extract_inner("application/octet-stream", name, "", inner, depth + 1);
                if (ir.status == "done" && !util::trim(ir.text).empty()) out += ir.text + "\n";
            } catch (...) {}
        }
    }
    r.text=std::move(out);
    if(!targets.empty()) office_images(za,r);
    mz_zip_reader_end(&za);
    (void)fn;
    return r;
}

// ---------------------------------------------------------------- RTF
std::string rtf_text(const std::string& rtf) {
    std::string out;
    struct State { bool skip = false; int uc = 1; };
    std::vector<State> stack{State{}};
    size_t i = 0, n = rtf.size();
    int skip_chars = 0;
    std::string pending_bytes;  // \'xx in windows-1252
    auto flush_bytes = [&] {
        if (!pending_bytes.empty()) { out += util::to_utf8(pending_bytes, "windows-1252"); pending_bytes.clear(); }
    };
    static const std::set<std::string> dest_skip = {"fonttbl", "colortbl", "stylesheet", "info", "pict", "object", "header",
        "footer", "headerl", "headerr", "footerl", "footerr", "listtable", "listoverridetable", "themedata", "colorschememapping",
        "datastore", "latentstyles", "rsidtbl", "generator", "xmlnstbl", "mmathPr", "fldinst", "bkmkstart", "bkmkend"};
    while (i < n) {
        char c = rtf[i];
        if (c == '{') { flush_bytes(); stack.push_back(stack.back()); i++; continue; }
        if (c == '}') { flush_bytes(); if (stack.size() > 1) stack.pop_back(); i++; continue; }
        if (c == '\\') {
            i++;
            if (i >= n) break;
            char d = rtf[i];
            if (d == '\'') {
                if (i + 2 < n) {
                    if (skip_chars > 0) skip_chars--;
                    else if (!stack.back().skip) pending_bytes += char(std::stoi(rtf.substr(i + 1, 2), nullptr, 16));
                }
                i += 3;
                continue;
            }
            flush_bytes();
            if (d == '*') { stack.back().skip = true; i++; continue; }
            if (!isalpha((unsigned char)d)) {
                if (!stack.back().skip) {
                    if (d == '\\' || d == '{' || d == '}') out += d;
                    else if (d == '~') out += ' ';
                    else if (d == '\n' || d == '\r') out += '\n';
                }
                i++;
                continue;
            }
            size_t s = i;
            while (i < n && isalpha((unsigned char)rtf[i])) i++;
            std::string word = rtf.substr(s, i - s);
            bool neg = i < n && rtf[i] == '-';
            if (neg) i++;
            size_t ns = i;
            while (i < n && isdigit((unsigned char)rtf[i])) i++;
            bool has_num = i > ns;
            long num = has_num ? atol(rtf.substr(ns, i - ns).c_str()) * (neg ? -1 : 1) : 0;
            if (i < n && rtf[i] == ' ') i++;
            if (dest_skip.count(word)) { stack.back().skip = true; continue; }
            if (stack.back().skip) continue;
            if (word == "par" || word == "line" || word == "sect" || word == "page" || word == "row") out += '\n';
            else if (word == "tab" || word == "cell") out += '\t';
            else if (word == "uc" && has_num) stack.back().uc = int(num);
            else if (word == "u" && has_num) {
                long cp = num < 0 ? num + 65536 : num;
                out += util::narrow(std::wstring(1, wchar_t(cp)));
                skip_chars = stack.back().uc;
            } else if (word == "emdash") out += "\xE2\x80\x94";
            else if (word == "endash") out += "\xE2\x80\x93";
            else if (word == "bullet") out += "\xE2\x80\xA2";
            else if (word == "lquote" || word == "rquote") out += '\'';
            else if (word == "ldblquote" || word == "rdblquote") out += '"';
            continue;
        }
        if (c == '\r' || c == '\n') { i++; continue; }
        if (skip_chars > 0) { skip_chars--; i++; continue; }
        if (!stack.back().skip) { flush_bytes(); out += c; }
        i++;
    }
    flush_bytes();
    return out;
}

// ---------------------------------------------------------------- SVG / DXF / PostScript
std::string svg_text(std::string data) {
    if (data.size() > 2 && (unsigned char)data[0] == 0x1f && (unsigned char)data[1] == 0x8b) {
        size_t outlen = 0;
        size_t p = 10;
        void* out = tinfl_decompress_mem_to_heap(data.data() + p, data.size() - p, &outlen, 0);
        if (out) { data.assign((char*)out, outlen); mz_free(out); }
    }
    // testo dentro <text>, <tspan>, <title>, <desc>, <textPath>, <flowPara> (scansione manuale, senza regex)
    static const std::set<std::string> TAGS = {"text", "tspan", "title", "desc", "textpath", "flowpara"};
    std::string out, cur;
    std::set<std::string> seen;
    int depth = 0;  // profondità dentro elementi di testo
    auto flush = [&] {
        std::string t = util::trim(util::collapse_ws(util::decode_entities(cur)));
        if (!t.empty() && seen.insert(t).second) out += t + "\n";
        cur.clear();
    };
    size_t i = 0;
    while (i < data.size()) {
        if (data[i] == '<') {
            size_t e = data.find('>', i);
            if (e == std::string::npos) break;
            if (data.compare(i, 9, "<![CDATA[") == 0) {
                size_t ce = data.find("]]>", i);
                if (ce == std::string::npos) break;
                if (depth) cur += data.substr(i + 9, ce - i - 9);
                i = ce + 3;
                continue;
            }
            bool closing = i + 1 < data.size() && data[i + 1] == '/';
            size_t ns = i + (closing ? 2 : 1);
            size_t ne = data.find_first_of(" \t\r\n/>", ns);
            std::string name = util::lower(data.substr(ns, ne - ns));
            size_t colon = name.find(':');
            if (colon != std::string::npos) name = name.substr(colon + 1);
            bool selfclose = data[e - 1] == '/';
            if (TAGS.count(name) && !selfclose) {
                if (closing) { if (depth) depth--; if (!depth) flush(); else cur += ' '; }
                else { if (depth) cur += ' '; depth++; }
            }
            i = e + 1;
            continue;
        }
        size_t e = data.find('<', i);
        if (e == std::string::npos) e = data.size();
        if (depth) cur += data.substr(i, e - i);
        i = e;
    }
    return out;
}

std::string mtext_clean(std::string s) {
    s = std::regex_replace(s, std::regex("\\\\P"), "\n");
    s = std::regex_replace(s, std::regex("\\\\[A-Za-z][^;\\\\{}]*;"), "");
    s = std::regex_replace(s, std::regex("\\\\[LlOoKkNn]"), "");
    s = util::replace_all(s, "{", "");
    s = util::replace_all(s, "}", "");
    s = std::regex_replace(s, std::regex("%%[cCdDpP]"), "");
    return s;
}

std::string dxf_text(const std::string& data) {
    // coppie (codice, valore): testo nei codici 1 e 3 di TEXT, MTEXT, ATTRIB, ATTDEF, DIMENSION
    std::string d = util::valid_utf8(data) ? data : util::to_utf8(data, "windows-1252");
    auto lines = util::split(d, '\n');
    std::string out, entity, acc;
    std::set<std::string> seen;
    auto flush = [&] {
        std::string t = util::trim(mtext_clean(acc));
        if (!t.empty() && t != "<>" && seen.insert(t).second) out += t + "\n";
        acc.clear();
    };
    for (size_t i = 0; i + 1 < lines.size(); i += 2) {
        std::string code = util::trim(lines[i]);
        std::string val = lines[i + 1];
        if (!val.empty() && val.back() == '\r') val.pop_back();
        if (code == "0") { flush(); entity = util::trim(val); continue; }
        if (entity == "TEXT" || entity == "MTEXT" || entity == "ATTRIB" || entity == "ATTDEF" || entity == "DIMENSION" ||
            entity == "MULTILEADER") {
            if (code == "3") acc += val;
            else if (code == "1" || code == "304") { acc += val; }
        }
    }
    flush();
    return out;
}

Result ps_extract(const std::string& data, bool eps) {
    Result r;
    if (settings.ghostscript.empty()) { r.status = "skipped"; r.error = "Ghostscript non configurato (vedi manuale)"; return r; }
    util::TempDir td(settings.work_dir);
    fs::path src = td.path / (eps ? L"in.eps" : L"in.ps");
    std::string d = data;
    // EPS binario (intestazione DOS C5D0D3C6): si estrae la sezione PostScript
    if (d.size() > 30 && (unsigned char)d[0] == 0xC5 && (unsigned char)d[1] == 0xD0) {
        auto u32 = [&](size_t o) { return uint32_t((uint8_t)d[o]) | uint32_t((uint8_t)d[o + 1]) << 8 | uint32_t((uint8_t)d[o + 2]) << 16 | uint32_t((uint8_t)d[o + 3]) << 24; };
        uint32_t off = u32(4), len = u32(8);
        if (off + (uint64_t)len <= d.size()) d = d.substr(off, len);
    }
    util::write_file(src, d);
    std::vector<std::string> base{util::path_u8(settings.ghostscript), "-q", "-dSAFER", "-dBATCH", "-dNOPAUSE", "-dNOPROMPT"};
    if (eps) base.push_back("-dEPSCrop");
    std::string out;
    auto a = base;
    a.insert(a.end(), {"-sDEVICE=txtwrite", "-sOutputFile=-", util::path_u8(src)});
    int rc = util::run_process(a, out, settings.extract_timeout);
    if (rc == -2) throw std::runtime_error("timeout (ghostscript)");
    std::string text = util::trim(util::sanitize_utf8(out));
    r.method = "ghostscript";
    if ((int)text.size() >= settings.pdf_min_chars_per_page || !settings.ocr_enabled || settings.tesseract.empty()) {
        r.text = text;
        return r;
    }
    auto b = base;
    fs::path pat = td.path / L"p%03d.png";
    b.insert(b.end(), {"-sDEVICE=pnggray", "-r" + std::to_string(settings.ocr_dpi), "-dLastPage=" + std::to_string(settings.ocr_max_pdf_pages),
                       "-sOutputFile=" + util::path_u8(pat), util::path_u8(src)});
    rc = util::run_process(b, out, settings.extract_timeout);
    if (rc == -2) throw std::runtime_error("timeout (ghostscript)");
    std::vector<fs::path> imgs;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(td.path, ec))
        if (util::iends(util::path_u8(e.path().filename()), ".png")) imgs.push_back(e.path());
    std::sort(imgs.begin(), imgs.end());
    auto [ot, iso] = ocr_images(imgs);
    if (!util::trim(ot).empty()) {
        r.text = (text.empty() ? "" : text + "\n") + ot;
        r.ocr = true;
        r.lang = iso;
        r.method = "ghostscript+ocr";
    } else r.text = text;
    return r;
}

// ---------------------------------------------------------------- LibreOffice (doc, xls, ppt ...)
// Only pass known document types to the external converter. Never use an
// untrusted attachment filename as a path or a command-line option.
struct OfficeFormat { std::string ext, target; };
OfficeFormat office_format(const std::string& fn, const std::string& t) {
    static const std::map<std::string,std::string> formats=[] {
        std::map<std::string,std::string> m;
        for(auto e:{"doc","dot","docx","docm","dotx","dotm","rtf","odt","ott","fodt","odm","wpd","wps","sxw","pages","abw","hwp","lwp","zabw"}) m[e]="odt";
        for(auto e:{"xls","xlt","xlsx","xlsm","xlsb","xltx","xltm","ods","ots","fods","sxc","numbers","wk1","wk3","wk4","wks","dbf","slk","dif"}) m[e]="ods";
        for(auto e:{"ppt","pptx","pptm","pps","ppsx","ppsm","pot","potx","potm","odp","otp","fodp","sxi","key"}) m[e]="odp";
        for(auto e:{"odg","otg","fodg","sxd","pub","vsd","vsdx","vsdm","vdx","cdr","cmx","wpg","emf","wmf","svg","dxf","eps","ps","svgz"}) m[e]="odg";
        return m;
    }();
    auto ext=ext_of(fn);
    auto it=formats.find(ext.empty()?"":ext.substr(1));
    if(it!=formats.end()) return {ext,it->second};
    static const std::map<std::string,std::string> aliases={
        {"application/x-rtf",".rtf"},{"text/rtf",".rtf"},{"application/vnd.visio",".vsd"},
        {"application/vnd.ms-publisher",".pub"},{"application/vnd.wordperfect",".wpd"},
        {"application/vnd.oasis.opendocument.graphics",".odg"},
        {"application/vnd.ms-word.document.macroenabled.12",".docm"},
        {"application/vnd.ms-excel.sheet.binary.macroenabled.12",".xlsb"},
        {"application/vnd.ms-excel.sheet.macroenabled.12",".xlsm"},
        {"application/vnd.ms-powerpoint.presentation.macroenabled.12",".pptm"}
    };
    auto alias=aliases.find(t);
    if(alias!=aliases.end()) return {alias->second,formats.at(alias->second.substr(1))};
    for(const auto& item:EXT_MIME) if(item.second==t){
        auto match=formats.find(item.first.substr(1));
        if(match!=formats.end()) return {item.first,match->second};
    }
    return {};
}

std::string convert_document(const std::string& data,const OfficeFormat& fmt) {
    util::TempDir td(settings.work_dir);
    auto in=td.path / util::u8path("documento"+fmt.ext);
    auto dest=td.path / "out";
    fs::create_directory(dest);
    if(!util::write_file(in,data)) throw std::runtime_error("LibreOffice: temporary file write failed");
    auto profile=util::replace_all(util::path_u8(fs::absolute(td.path/"profilo")),"\\","/");
    auto uri=util::replace_all(util::url_encode(profile),"%2F","/");
    if(profile.size()>1 && profile[1]==':') uri="/"+util::replace_all(uri,"%3A",":");
    std::string out;
    int rc;
    if(!settings.office_container.empty()){
        std::vector<std::string> args={settings.office_container,"run","--rm","--pull=never",
            "--network=none","--cap-drop=ALL","--security-opt=no-new-privileges",
            "--read-only","--tmpfs","/tmp:rw,size=512m","--memory=1g","--pids-limit=128"};
#ifndef _WIN32
        for(auto& dir:util::split(std::getenv("PATH")?std::getenv("PATH"):"",':')){
            auto candidate=fs::path(dir)/settings.office_container;
            if(candidate.is_absolute() && access(candidate.c_str(),X_OK)==0){
                args[0]=candidate.string();
                break;
            }
        }
        if(!fs::path(args[0]).is_absolute())throw std::runtime_error("Missing container runtime");
        if(settings.office_container=="podman")args.push_back("--userns=keep-id");
        args.insert(args.end(),{"--user",getuid()?std::to_string(getuid())+":"+std::to_string(getgid()):"65534:65534"});
#else
        args.insert(args.end(),{"--user","65534:65534"});
#endif
        args.insert(args.end(),{"--mount","type=bind,src="+util::path_u8(fs::absolute(in))+",dst=/doc"+fmt.ext+",readonly",
            "--mount","type=bind,src="+util::path_u8(fs::absolute(dest))+",dst=/out",
            "mailarchiver-office:1","timeout",std::to_string(std::max(1,settings.extract_timeout-5)),
            "libreoffice","-env:UserInstallation=file:///tmp/profile","--headless","--norestore",
            "--convert-to",fmt.target,"--outdir","/out","/doc"+fmt.ext});
        rc=util::run_process(args,out,settings.extract_timeout);
        auto result=dest/util::u8path("doc."+fmt.target);
        if(rc==0 && !fs::is_symlink(result) && fs::is_regular_file(result))
            fs::rename(result,dest/util::u8path("documento."+fmt.target));
        else throw std::runtime_error("Office container failed");
    }else rc=util::run_process({util::path_u8(settings.libreoffice),"-env:UserInstallation=file://"+uri,
        "--headless","--norestore","--convert-to",fmt.target,"--outdir",util::path_u8(dest),util::path_u8(in)},
        out,settings.extract_timeout);
    if(rc==-2) throw std::runtime_error("timeout (LibreOffice)");
    auto file=dest/util::u8path("documento."+fmt.target);
    if(rc || !fs::is_regular_file(file)) throw std::runtime_error("LibreOffice non ha convertito il file: "+util::truncate_utf8(out,300));
    if(fs::file_size(file)>settings.max_extract_bytes) throw std::runtime_error("LibreOffice: file convertito troppo grande");
    std::string output;
    if(!util::read_file(file,output)) throw std::runtime_error("LibreOffice: output unreadable");
    return output;
}
Result libreoffice(const std::string& data, const OfficeFormat& fmt, Result* original=nullptr) {
    // ODF content.xml includes all sheets and slides. Read just that entry,
    // without recursively invoking any converters on the generated document.
    auto conv=convert_document(data,fmt);
    mz_zip_archive za{};
    if(!mz_zip_reader_init_mem(&za,conv.data(),conv.size(),0))
        throw std::runtime_error("LibreOffice: documento convertito non leggibile");
    int idx=mz_zip_reader_locate_file(&za,"content.xml",nullptr,0);
    auto xml=idx<0 ? std::string() : zip_read(za,idx,settings.max_extract_bytes);
    Result r;
    r.method="libreoffice";
    r.text=xml_text(xml,{"text:p","text:h","table:table-row","text:list-item"});
    office_images(za,original ? *original : r);
    mz_zip_reader_end(&za);
    if(original) return {};
    if(xml.empty()) throw std::runtime_error("LibreOffice: content.xml non leggibile");
    if(util::trim(r.text).empty()) throw std::runtime_error("LibreOffice: nessun testo estratto");
    return r;
}

std::string email_text(const std::string& raw) {
    mime::Part root = mime::parse(raw);
    auto hv = [&](const char* n) { auto p = root.header(n); return p ? mime::hdecode(*p) : std::string(); };
    std::string out = "Da: " + mime::fmt_addrs(root.header_all("From")) + "\nA: " + mime::fmt_addrs(root.header_all("To")) +
                      "\nCc: " + mime::fmt_addrs(root.header_all("Cc")) + "\nOggetto: " + hv("Subject") + "\nData: " + hv("Date") + "\n\n";
    out += mime::body_text(raw, root);
    root.walk([&](const mime::Part& p) {
        if (!p.is_attachment()) return;
        if (p.content_type.rfind("text/", 0) == 0) out += "\n" + mime::part_text(raw, p);
        else out += "\n[allegato: " + p.filename + "]";
    });
    return out;
}

Result native_extract(const std::string& ct, const std::string& fn, const std::string& charset, const std::string& data, int depth) {
    Result r;
    if (data.empty()) { r.status = "skipped"; return r; }
    if (data.size() > settings.max_extract_bytes) {
        r.status = "skipped";
        r.error = "file troppo grande (" + std::to_string(data.size()) + " byte)";
        return r;
    }
    std::string t = sniff_type(ct, fn, data);
    std::string ext = ext_of(fn);
    if (t == "text/html" || t == "application/xhtml+xml") { r.text = util::html_to_text(util::to_utf8(data, charset)); r.method = "html"; }
    else if (t == "text/rtf" || t == "application/rtf" || t == "application/x-rtf" || data.rfind("{\\rtf", 0) == 0) { r.text = rtf_text(data); r.method = "rtf"; }
    else if (t.rfind("text/", 0) == 0) { r.text = util::to_utf8(data, charset); r.method = "text"; }
    else if (t == "message/rfc822" || t == "message/global" || ext == ".eml") { r.text = email_text(data); r.method = "email"; }
    else if (ext == ".msg" || t == "application/vnd.ms-outlook") { r.text = email_text(msg::to_eml(data)); r.method = "msg"; }
    else if (t == "image/svg+xml" || ext == ".svg" || ext == ".svgz") { r.text = svg_text(data); r.method = "svg"; }
    else if (t == "image/vnd.dxf" || t == "application/dxf" || t == "image/x-dxf" || ext == ".dxf") { r.text = dxf_text(data); r.method = "dxf"; }
    else if (t == "application/postscript" || t == "image/x-eps" || t == "application/eps" || t == "image/eps" ||
             ext == ".eps" || ext == ".ps" || ext == ".epsf") {
        bool eps = data.substr(0, 200).find("EPSF") != std::string::npos || ext == ".eps" || ext == ".epsf" ||
                   (data.size() > 4 && (unsigned char)data[0] == 0xC5);
        return ps_extract(data, eps);
    }
    else if (t == "application/pdf") return pdf_extract(data);
    else if (t.rfind("image/", 0) == 0) return image_extract(data, t);
    else if (data.rfind("PK\x03\x04", 0) == 0) return office_zip(data, fn, depth);
    else if (std::string k = oldoffice::detect(data); !k.empty()) { r.text = oldoffice::extract(data, k); r.method = k; }
    else if (t == "application/msword" || t == "application/vnd.ms-excel" || t == "application/vnd.ms-powerpoint" ||
             ext == ".wpd" || ext == ".pub" || ext == ".vsd")
        { r.status="skipped"; r.error="formato non supportato senza LibreOffice ("+t+")"; }
    else if (t.find("signature") != std::string::npos || t.find("pkcs7") != std::string::npos || ext == ".p7s") { r.status = "skipped"; r.error = "firma digitale"; return r; }
    else { r.status = "skipped"; r.error = "formato non supportato (" + t + ")"; return r; }
    return r;
}

Result extract_inner(const std::string& ct, const std::string& fn, const std::string& charset,
                     const std::string& data, int depth) {
    if((settings.office_container.empty() && settings.libreoffice.empty()) || data.empty() || data.size()>settings.max_extract_bytes)
        return native_extract(ct,fn,charset,data,depth);
    Result r;
    try {
        r=native_extract(ct,fn,charset,data,depth);
        if(r.status=="done" && r.method!="zip" && r.text.find_first_not_of(" \t\n\r\f\v")!=std::string::npos) {
            if(settings.ocr_enabled && settings.ocr_office_limit>0 && !settings.tesseract.empty() &&
               (r.method=="doc" || r.method=="xls" || r.method=="ppt")) {
                try { libreoffice(data,office_format("."+r.method,""),&r); }
                catch(const std::exception& e) { LOG("OCR Office: "<<e.what()); }
            }
            return r;
        }
    } catch(const std::exception& e) {
        r.status="error";
        r.error=e.what();
    }
    auto fmt=office_format(fn,sniff_type(ct,fn,data));
    if(fmt.ext.empty()){
        auto detected=oldoffice::detect(data);
        if(!detected.empty()) fmt=office_format("."+detected,"");
        else if(r.method=="rtf") fmt={".rtf","odt"};
    }
    if(fmt.ext.empty()) return r;
    try { return libreoffice(data,fmt); }
    catch(const std::exception& e) {
        if(r.method=="zip" && !r.text.empty()) return r;
        auto reason=r.status=="error" ? util::truncate_utf8(r.error,400)+" / " : "";
        throw std::runtime_error(reason+e.what());
    }
}

// ---------------------------------------------------------------- lavoratori
void worker() {
    while (true) {
        int64_t part_id = 0;
        try {
            if(jobs::low_space()){std::this_thread::sleep_for(std::chrono::seconds(10));continue;}
            int64_t email_id = 0;
            std::string path, ct, fn, cs;
            {
                auto s = db::q("UPDATE parts SET extract_status='running' WHERE id = (SELECT id FROM parts WHERE extract_status='pending' "
                               "ORDER BY id LIMIT 1) RETURNING id, email_id, path, content_type, filename, charset");
                if (s.step()) {
                    part_id = s.i64(0); email_id = s.i64(1); path = s.str(2); ct = s.str(3); fn = s.str(4); cs = s.str(5);
                }
                s.exec();
            }
            if (!part_id) { std::this_thread::sleep_for(std::chrono::seconds(3)); continue; }
            Result r;
            try {
                std::string raw = store::load_raw(email_id);
                mime::Part root = mime::parse(raw);
                const mime::Part* found = nullptr;
                root.walk([&](const mime::Part& p) { if (!found && p.kind == mime::Part::Leaf && p.path == path) found = &p; });
                if (!found) throw std::runtime_error("parte non trovata nel messaggio");
                r = extract(ct, fn, cs, mime::part_bytes(raw, *found));
            } catch (const std::exception& e) {
                r.status = "error";
                r.error = util::truncate_utf8(e.what(), 1000);
            }
            if (r.status=="error")
                LOG("OCR/index: part=" << part_id << " email=" << email_id << " " << ct << " " << r.error);
            if (!r.text.empty()) {
                r.text = util::truncate_utf8(util::strip_nul(util::sanitize_utf8(r.text)), settings.max_index_chars);
                if (r.lang.empty()) r.lang = lang::detect(util::truncate_utf8(r.text, 5000), settings.lang_priority);
            }
            db::Tx tx;
            // A failed refresh must not erase a previously searchable document.
            if((r.status!="done" || util::trim(r.text).empty()) &&
               db::scalar("SELECT count(*) FROM parts WHERE id=? AND trim(text_content,char(9,10,11,12,13,32,160))<>''",part_id)) {
                db::run("UPDATE parts SET extract_status='error',extract_error=?,extracted_at=? WHERE id=?",
                        r.error.empty() ? std::string("Nessun nuovo testo estratto") : r.error,util::now(),part_id);
                tx.commit();
                continue;
            }
            db::run("UPDATE parts SET extract_status=?, extract_method=?, extract_error=?, text_content=?, text_lang=?, ocr=?, "
                    "extracted_at=? WHERE id=?", r.status, r.method.empty() ? std::optional<std::string>() : r.method,
                    r.error.empty() ? std::optional<std::string>() : r.error, r.text.empty() ? std::optional<std::string>() : r.text,
                    r.lang.empty() ? std::optional<std::string>() : r.lang, r.ocr, util::now(), part_id);
            if (!r.text.empty()) {
                db::run("DELETE FROM parts_fts WHERE rowid=?", part_id);
                db::run("INSERT INTO parts_fts(rowid, text) VALUES (?,?)", part_id, r.text);
            }
            tx.commit();
        } catch (const std::exception& e) {
            LOG("indicizzazione: " << e.what());
            if (part_id) {
                try { db::run("UPDATE parts SET extract_status='error', extract_error=? WHERE id=?", e.what(), part_id); } catch (...) {}
            }
            std::this_thread::sleep_for(std::chrono::seconds(2));
        }
    }
}

}  // namespace

Result extract(const std::string& ct, const std::string& fn, const std::string& charset, const std::string& data) {
    try {
        Result r;
        try { r=extract_inner(ct,fn,charset,data,0); }
        catch(const std::exception& e){ r.status="error"; r.error=e.what(); }
        if((settings.tika_port || !settings.tika.empty()) && !data.empty() && data.size()<=settings.max_extract_bytes &&
           util::trim(r.text).empty() && ct.rfind("image/",0)!=0 && !r.ocr &&
           ct.find("signature")==std::string::npos && r.error!="firma digitale") {
            std::string text;
            if(settings.tika_port){
                auto url="http://127.0.0.1:"+std::to_string(settings.tika_port)+"/tika";
                std::unique_ptr<CURL,decltype(&curl_easy_cleanup)> client(curl_easy_init(),curl_easy_cleanup);
                auto h=client.get();
                if(!h)throw std::runtime_error("Tika HTTP initialization");
                auto list=curl_slist_append(nullptr,"Accept: text/plain");
                std::unique_ptr<curl_slist,decltype(&curl_slist_free_all)> headers(list,curl_slist_free_all);
                curl_easy_setopt(h,CURLOPT_URL,url.c_str());
                curl_easy_setopt(h,CURLOPT_PROXY,"");
                curl_easy_setopt(h,CURLOPT_HTTPHEADER,list);
                curl_easy_setopt(h,CURLOPT_TIMEOUT,long(settings.extract_timeout));
                curl_easy_setopt(h,CURLOPT_CUSTOMREQUEST,"PUT");
                curl_easy_setopt(h,CURLOPT_POSTFIELDS,data.data());
                curl_easy_setopt(h,CURLOPT_POSTFIELDSIZE_LARGE,curl_off_t(data.size()));
                curl_easy_setopt(h,CURLOPT_WRITEDATA,&text);
                curl_easy_setopt(h,CURLOPT_WRITEFUNCTION,+[](char* p,size_t size,size_t count,void* arg)->size_t{
                    auto& t=*static_cast<std::string*>(arg);
                    if(t.size()+size*count>settings.max_index_chars*4)return 0;
                    t.append(p,size*count);
                    return size*count;
                });
                long status=0;
                auto result=curl_easy_perform(h);
                curl_easy_getinfo(h,CURLINFO_RESPONSE_CODE,&status);
                if(result!=CURLE_OK || status/100!=2)throw std::runtime_error("Tika HTTP failed");
            }else{
            if(settings.java.empty() || !fs::is_regular_file(settings.tika))
                throw std::runtime_error("Tika: Java or tika-app JAR missing");
            util::TempDir tmp(settings.work_dir);
            auto input=tmp.path/"attachment.bin";
            if(!util::write_file(input,data)) throw std::runtime_error("Tika: temporary file write failed");
            int rc=util::run_process({util::path_u8(settings.java),"-Xmx512m","-Djava.awt.headless=true",
                "-Dfile.encoding=UTF-8","-jar",util::path_u8(settings.tika),"--text",util::path_u8(input)},
                text,settings.extract_timeout,settings.max_index_chars*4,tmp.path);
            if(rc==-2) throw std::runtime_error("timeout (Apache Tika)");
            if(rc) throw std::runtime_error("Apache Tika failed: "+r.error);
            }
            if(!util::trim(text).empty()){
                r.status="done"; r.error.clear(); r.method="tika";
                r.text=util::truncate_utf8(util::sanitize_utf8(text),settings.max_index_chars);
            }
        }
        return r;
    } catch (const std::exception& e) {
        Result r;
        r.status = "error";
        r.error = util::truncate_utf8(e.what(), 1000);
        return r;
    }
}

std::string document_pdf(const std::string& ct,const std::string& name,const std::string& bytes) {
    if(bytes.empty() || bytes.size()>settings.max_extract_bytes) throw std::runtime_error("Preview size limit");
    if(bytes.compare(0,5,"%PDF-")==0) return bytes;
    auto fmt=office_format(name,ct);
    if(fmt.ext.empty() || fmt.target=="odg") throw std::runtime_error("Unsupported preview format");
    if((settings.office_container.empty() && settings.libreoffice.empty())) throw std::runtime_error("LibreOffice required");
    fmt.target="pdf";
    auto pdf=convert_document(bytes,fmt);
    if(pdf.compare(0,5,"%PDF-")!=0) throw std::runtime_error("Invalid PDF");
    return pdf;
}

void recover_after_restart() { db::run("UPDATE parts SET extract_status='pending' WHERE extract_status='running'"); }

void start_workers(int n) {
    for (int i = 0; i < n; i++) std::thread(worker).detach();
}

std::string error_category(const std::string& msg) {
    std::string m = util::lower(msg);
    auto has = [&](std::initializer_list<const char*> ks) {
        for (auto k : ks) if (m.find(k) != std::string::npos) return true;
        return false;
    };
    if (has({"password", "encrypt", "protected", "cifrat", "protetto"})) return "Protetto da password o cifrato";
    if (has({"timeout", "timed out", "tempo"})) return "Tempo scaduto (file troppo grande o complesso)";
    if (has({"non supportato", "unsupported", "not supported"})) return "Formato non supportato";
    if (has({"non configurato", "impossibile avviare", "tesseract senza"})) return "Programma esterno mancante (vedi manuale)";
    if (has({"memory", "memoria"})) return "Memoria insufficiente";
    return "File danneggiato o non leggibile";
}

}  // namespace extract
