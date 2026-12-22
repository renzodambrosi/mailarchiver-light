#include "search.h"
#include "addresses.h"

#include <map>
#include "mime.h"
#include "re2/re2.h"

#include "store.h"
#include "util.h"

#include <memory>
namespace search {

namespace {

const std::map<std::string, std::string> SORTS = {
    {"date", "e.date"}, {"from", "ulower(e.from_addr)"}, {"to", "ulower(e.to_addrs)"}, {"cc", "ulower(e.cc_addrs)"},
    {"bcc", "ulower(e.bcc_addrs)"}, {"subject", "ulower(e.subject)"}, {"attachments", "ulower(e.attachments)"}};

const std::map<std::string, std::string> ADDR_COLS = {
    {"from", "from_addr"}, {"to", "to_addrs"}, {"cc", "cc_addrs"}, {"bcc", "bcc_addrs"}};

struct Q {
    std::vector<json> args;
    std::string p(json v) { args.push_back(std::move(v)); return "?"; }
};

std::string like_escape(const std::string& v) {
    std::string r;
    for (char c : v) {
        if (c == '\\' || c == '%' || c == '_') r += '\\';
        r += c;
    }
    return r;
}

size_t utf8_len(const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s) if ((c & 0xC0) != 0x80) n++;
    return n;
}

// "contiene" su una o più colonne di intestazione: indice a trigrammi se il testo ha almeno 3 caratteri
std::string contains(Q& q, const std::vector<std::string>& cols, const std::string& value) {
    if (utf8_len(value) >= 3) {
        std::string phrase = "\"" + util::replace_all(value, "\"", "\"\"") + "\"";
        std::string expr = cols.size() == 1 ? cols[0] + " : " + phrase : "{" + util::join(cols, " ") + "} : " + phrase;
        return "e.id IN (SELECT rowid FROM hdr_fts WHERE hdr_fts MATCH " + q.p(expr) + ")";
    }
    std::vector<std::string> ors;
    std::string lk = "%" + like_escape(util::lower(value)) + "%";
    for (auto& c : cols) ors.push_back("ulower(e." + c + ") LIKE " + q.p(lk) + " ESCAPE '\\'");
    return "(" + util::join(ors, " OR ") + ")";
}

std::string fts(Q& q, const std::string& table, const std::string& column, const std::string& value, bool email_rowid) {
    std::string expr = store::fts_query(value);
    if (expr.empty()) return "0";
    if (!column.empty()) expr = column + " : (" + expr + ")";
    if (email_rowid) return "e.id IN (SELECT rowid FROM " + table + " WHERE " + table + " MATCH " + q.p(expr) + ")";
    return "e.id IN (SELECT p.email_id FROM parts p WHERE p.id IN (SELECT rowid FROM " + table + " WHERE " + table +
           " MATCH " + q.p(expr) + "))";
}

const std::vector<std::string> HDR_ALL = {"subject", "from_addr", "to_addrs", "cc_addrs", "bcc_addrs", "attachments"};

std::string free_text(Q& q, const std::string& text) {
    std::vector<std::string> ors = {fts(q, "body_fts", "", text, true), fts(q, "parts_fts", "", text, false)};
    std::string t = util::trim(text);
    while (!t.empty() && t.front() == '"') t.erase(0, 1);
    while (!t.empty() && t.back() == '"') t.pop_back();
    if (utf8_len(t) >= 3 && t.find_first_of(" \"") == std::string::npos) ors.push_back(contains(q, HDR_ALL, t));
    return "(" + util::join(ors, " OR ") + ")";
}

#include "expression.inc"

std::string field(Q& q, const std::string& f, std::string value) {
    value = util::trim(value);
    if (value.empty()) return "";
    if(f=="message_min" || f=="message_max" || f=="part_min" || f=="part_max" || f=="thread"){
        if(value.size()>18 || value.find_first_not_of("0123456789")!=std::string::npos)
            throw std::runtime_error("Expected a positive integer");
        auto n=std::stoll(value);
        if(f=="thread"){
            q.p(n);
            return R"SQL(e.id IN (WITH RECURSIVE
            tokens(id,rest,token) AS (
              SELECT id,lower(coalesce(references_hdr,'')||' '||coalesce(in_reply_to,'')),msgid_norm
              FROM emails WHERE purged_at IS NULL
              UNION ALL SELECT id,substr(rest,instr(rest,'>')+1),
                trim(substr(rest,instr(rest,'<')+1,instr(rest,'>')-instr(rest,'<')-1))
              FROM tokens WHERE instr(rest,'<')>0 AND instr(rest,'>')>instr(rest,'<')),
            links AS MATERIALIZED (SELECT id,token FROM tokens WHERE token<>''),
            chain(id) AS (SELECT ? UNION SELECT b.id FROM chain c JOIN links a ON a.id=c.id JOIN links b ON b.token=a.token)
            SELECT id FROM chain))SQL";
        }
        if(n>9000000000000000LL)throw std::runtime_error("Size too large");
        std::string op=util::iends(f,"min")?">=":"<=";
        auto bound=q.p(n*1024);
        if(f.rfind("message",0)==0)return "e.raw_size"+op+bound;
        return "e.id IN (SELECT email_id FROM parts WHERE is_attachment=1 AND size"+op+bound+")";
    }
    if(f=="duplicate_of"){
        if(value.empty()||value.find_first_not_of("0123456789")!=std::string::npos)return "0";
        return "e.id IN (SELECT d.id FROM emails d JOIN emails a ON d.msgid_norm=a.msgid_norm AND coalesce(d.from_addr,'')=coalesce(a.from_addr,'') WHERE a.id="+q.p(value)+" AND a.msgid_norm<>'' AND d.purged_at IS NULL)";
    }
    if(f=="extension"||f=="mime"){
        value=util::lower(util::trim(value));
        if(f=="extension"){
            if(value.empty())return "0";
            if(value.front()!='.')value="."+value;
            auto suffix=q.p(value);
            return "e.id IN (SELECT email_id FROM parts WHERE is_attachment=1 AND substr(lower(filename),-length("+suffix+"))="+q.p(value)+")";
        }
        return "e.id IN (SELECT email_id FROM parts WHERE is_attachment=1 AND lower(content_type)="+q.p(value)+")";
    }
    const bool domain=f=="sender_domain" || f=="recipient_domain" || f=="all_domain";
    if (domain || f=="all" || f=="sender" || f=="recipient") {
        int role=(f=="all" || f=="all_domain") ? addresses::combined_role(domain) : addresses::role_id(f=="recipient" || f=="recipient_domain",domain);
        return "e.id IN (SELECT email_id FROM email_addresses WHERE role="+std::to_string(role)+
               " AND address=ulower("+q.p(value)+"))";
    }
    auto ac = ADDR_COLS.find(f);
    if (ac != ADDR_COLS.end()) return contains(q, {ac->second}, value);
    if (f == "subject") return contains(q, {"subject"}, value);
    if (f == "text") return fts(q, "body_fts", "body", value, true);
    if (f == "attachments") {
        // ordine esplicito: i parametri vanno legati nello stesso ordine in cui compaiono nel testo SQL
        std::string a = fts(q, "parts_fts", "", value, false);
        std::string b = contains(q, {"attachments"}, value);
        return "(" + a + " OR " + b + ")";
    }
    if (f == "folder")
        return "e.id IN (SELECT email_id FROM email_locations WHERE hidden = 0 AND ulower(vfolder) LIKE " +
               q.p("%" + like_escape(util::lower(value)) + "%") + " ESCAPE '\\')";
    if (f == "any") return free_text(q, value);
    return "";
}

std::string jstr(const json& p, const char* k) {
    auto it = p.find(k);
    return it != p.end() && it->is_string() ? it->get<std::string>() : std::string();
}
bool jbool(const json& p, const char* k) {
    auto it = p.find(k);
    if (it == p.end() || it->is_null()) return false;
    if (it->is_boolean()) return it->get<bool>();
    if (it->is_number()) return it->get<double>() != 0;
    return false;
}
bool part_field(const std::string& f) {
    return f=="part_min" || f=="part_max" || f=="extension" || f=="mime" || f=="attachments";
}

// The group occupies the first attachment criterion's place in the outer expression.
std::string matching_part(Q& q, const json& rules) {
    std::string expr;
    for(const auto& rule:rules){
        auto f=jstr(rule,"field"), v=util::trim(jstr(rule,"value"));
        if(!part_field(f) || v.empty())continue;
        std::string sub;
        if(f=="attachments"){
            auto query=store::fts_query(v);
            sub="instr(ulower(coalesce(p.filename,'')),ulower("+q.p(v)+"))>0";
            if(!query.empty())sub+=" OR p.id IN (SELECT rowid FROM parts_fts WHERE parts_fts MATCH "+q.p(query)+")";
        }else if(f=="mime"){
            sub="lower(coalesce(p.content_type,''))="+q.p(util::lower(v));
        }else if(f=="extension"){
            v=util::lower(v);
            if(v.front()!='.')v="."+v;
            auto suffix=q.p(v);
            sub="substr(lower(coalesce(p.filename,'')),-length("+suffix+"))="+q.p(v);
        }else{
            if(v.size()>18 || v.find_first_not_of("0123456789")!=std::string::npos || std::stoll(v)>9000000000000000LL)
                throw std::runtime_error("Invalid size");
            sub=std::string("p.size")+(f=="part_min"?">=":"<=")+q.p(std::stoll(v)*1024);
        }
        sub=(jbool(rule,"not")?"NOT (":"(")+sub+")";
        auto op=util::lower(jstr(rule,"op"))=="or"?" OR ":" AND ";
        expr=expr.empty()?sub:"("+expr+op+sub+")";
    }
    return "e.id IN (SELECT p.email_id FROM parts p WHERE p.is_attachment=1 AND ("+expr+"))";
}

int64_t jint(const json& p, const char* k, int64_t def) {
    auto it = p.find(k);
    if (it == p.end()) return def;
    if (it->is_number()) return it->get<int64_t>();
    if (it->is_string()) { try { return std::stoll(it->get<std::string>()); } catch (...) {} }
    return def;
}

int64_t day_start(const std::string& d, int add_days = 0) {
    int y = 0, m = 0, dd = 0;
    if (sscanf(d.c_str(), "%d-%d-%d", &y, &m, &dd) != 3) throw std::runtime_error("data non valida: " + d);
    return util::local_midnight(y, m, dd + add_days);
}

void bind_all(db::Stmt& s, const std::vector<json>& args) {
    for (auto& a : args) s.bind_json(a);
}

}  // namespace

void register_functions(sqlite3* c) {
    sqlite3_create_function(c,"ma_match",-1,SQLITE_UTF8|SQLITE_DIRECTONLY,nullptr,match_sql,nullptr,nullptr);
    sqlite3_create_function(c,"ma_body",2,SQLITE_UTF8|SQLITE_DIRECTONLY,c,match_sql,nullptr,nullptr);
}

Where build_where(const json& params) {
    Q q;
    std::vector<std::string> conds;
    bool legacy = jbool(params,"legacy_search");
    auto text = jstr(params,"q");
    if (!util::trim(text).empty()) conds.push_back(expression(q,text,false,jbool(params,"q_regex"),legacy));
    std::string expr;
    if (params.contains("adv") && params["adv"].is_array()) {
        bool grouped=false;
        for (auto& c : params["adv"]) {
            auto name = jstr(c,"field"), value = jstr(c,"value");
            if (util::trim(value).empty()) continue;
            std::string sub;
            if(jbool(params,"same_attachment") && part_field(name)){
                if(grouped)continue;
                grouped=true;
                sub=matching_part(q,params["adv"]);
            }else{
                sub=name=="text"?expression(q,value,true,jbool(c,"regex"),legacy):field(q,name,value);
                if(sub.empty())continue;
                if(jbool(c,"not"))sub="NOT "+sub;
            }
            std::string op = util::lower(jstr(c, "op")) == "or" ? "OR" : "AND";
            expr = expr.empty() ? sub : "(" + expr + " " + op + " " + sub + ")";
        }
    }
    if (!expr.empty()) conds.push_back(expr);
    if (!jstr(params, "date_from").empty()) conds.push_back("e.date >= " + q.p(day_start(jstr(params, "date_from"))));
    if (!jstr(params, "date_to").empty()) conds.push_back("e.date < " + q.p(day_start(jstr(params, "date_to"), 1)));
    if (jbool(params, "has_attachments")) conds.push_back("e.attachment_count > 0");
    std::string vf = jstr(params, "vfolder");
    if (!vf.empty())
    {
        std::string p1 = q.p(vf), p2 = q.p(int64_t(vf.size() + 1)), p3 = q.p(vf + "/");  // in ordine
        conds.push_back("e.id IN (SELECT email_id FROM email_locations WHERE hidden = 0 AND (vfolder = " + p1 +
                        " OR substr(vfolder, 1, " + p2 + ") = " + p3 + "))");
    }
    conds.push_back(jbool(params, "trash") ? "e.purged_at IS NOT NULL" : "e.purged_at IS NULL");
    return {util::join(conds, " AND "), q.args};
}

int64_t count(const json& params) {
    Where w = build_where(params);
    auto s = db::q("SELECT count(*) FROM emails e WHERE " + w.sql);
    bind_all(s, w.args);
    return s.step() ? s.i64(0) : 0;
}

// Disk-backed connected components. Keep only the requested page in memory.
static int64_t conversations(const Where& w,const std::string& order,int64_t offset,int64_t size,
    std::map<int64_t,std::vector<int64_t>>& members){
    sqlite3* ptr=nullptr;
    auto rc=sqlite3_open("",&ptr);
    std::unique_ptr<sqlite3,decltype(&sqlite3_close)> temp(ptr,sqlite3_close);
    if(rc!=SQLITE_OK||sqlite3_exec(ptr,R"(
        PRAGMA temp_store=FILE; PRAGMA cache_size=-4096; PRAGMA journal_mode=OFF;
        CREATE TABLE links(token TEXT PRIMARY KEY,g INTEGER) WITHOUT ROWID;
        CREATE INDEX lg ON links(g);
        CREATE TABLE msgs(id INTEGER,g INTEGER);
        CREATE INDEX mg ON msgs(g);
        BEGIN;
    )",nullptr,nullptr,nullptr)!=SQLITE_OK)throw std::runtime_error("Cannot create thread index");
    auto q=db::q("SELECT e.id,e.msgid_norm,e.references_hdr,e.in_reply_to FROM emails e WHERE "+w.sql+order);
    bind_all(q,w.args);
    db::Stmt lookup(ptr,"SELECT g FROM links WHERE token=?");
    db::Stmt put(ptr,"INSERT INTO links VALUES(?,?)");
    db::Stmt moveLinks(ptr,"UPDATE links SET g=? WHERE g=?");
    db::Stmt moveMsgs(ptr,"UPDATE msgs SET g=? WHERE g=?");
    db::Stmt insert(ptr,"INSERT INTO msgs VALUES(?,?)");
    int64_t seq=0;
    while(q.step()){
        auto group=++seq;
        auto link=[&](const std::string& key){
            if(key.empty())return;
            lookup.reset();
            if(!lookup.bind(key).step()){
                put.reset();put.args(key,group).exec();
                return;
            }
            auto other=lookup.i64(0);
            lookup.reset();
            if(other==group)return;
            auto first=std::min(other,group),last=std::max(other,group);
            moveLinks.reset();moveLinks.args(first,last).exec();
            moveMsgs.reset();moveMsgs.args(first,last).exec();
            group=first;
        };
        link(q.str(1));
        auto refs=q.str(2)+" "+q.str(3);
        size_t pos=0;
        while((pos=refs.find('<',pos))!=refs.npos){
            auto end=refs.find('>',++pos);
            if(end==refs.npos)break;
            link(util::lower(util::trim(refs.substr(pos,end-pos))));
            pos=end+1;
        }
        insert.reset();insert.args(q.i64(0),group).exec();
    }
    db::Stmt total(ptr,"SELECT count(DISTINCT g) FROM msgs");
    total.step();
    db::Stmt heads(ptr,"SELECT g,id FROM msgs WHERE rowid=g ORDER BY rowid LIMIT ? OFFSET ?");
    heads.args(size,offset);
    db::Stmt children(ptr,"SELECT id FROM msgs WHERE g=? ORDER BY rowid");
    while(heads.step()){
        auto& page=members[heads.i64(1)];
        children.reset();children.bind(heads.i64(0));
        while(children.step())page.push_back(children.i64(0));
    }
    return total.i64(0);
}

json search(const json& params, bool with_count) {
    Where w = build_where(params);
    std::string sk = jstr(params, "sort");
    auto it = SORTS.find(sk.empty() ? "date" : sk);
    std::string sort = it == SORTS.end() ? "e.date" : it->second;
    std::string dir = util::lower(jstr(params, "dir")) == "asc" ? "ASC" : "DESC";
    int64_t size = std::max<int64_t>(1, std::min<int64_t>(jint(params, "size", 50), 500));
    int64_t page = std::max<int64_t>(1, jint(params, "page", 1));
    json out = {{"page", page}, {"size", size}, {"total", nullptr}};
    std::map<int64_t,std::vector<int64_t>> members;
    int64_t offset=(page-1)*size;
    if(jbool(params,"group_threads")){
        out["total"]=conversations(w," ORDER BY "+sort+" "+dir+" NULLS LAST,e.id "+dir,offset,size,members);
        json heads=json::array();
        for(auto& pair:members)heads.push_back(pair.first);
        w.sql="e.id IN (SELECT value FROM json_each(?))";
        w.args={heads.dump()};
        offset=0;
    }else{
        if(with_count)out["total"]=count(params);
        if(params.contains("subset")&&params["subset"].is_array()){
            w.sql="("+w.sql+") AND e.id IN (SELECT value FROM json_each(?))";
            w.args.push_back(params["subset"].dump());
        }
    }
    auto s = db::q("SELECT e.id, e.date, e.from_addr, e.to_addrs, e.cc_addrs, e.bcc_addrs, e.subject, e.attachments, "
                   "e.attachment_count, e.seen, e.flagged, e.purged_at IS NOT NULL,e.raw_size FROM emails e WHERE " + w.sql +
                   " ORDER BY " + sort + " " + dir + " NULLS LAST, e.id " + dir + " LIMIT ? OFFSET ?");
    bind_all(s, w.args);
    s.args(size, offset);
    json items = json::array();
    while (s.step()) {
        items.push_back({{"id", s.i64(0)}, {"date", s.null(1) ? json(nullptr) : json(util::fmt_local(s.i64(1)))},
                         {"from_addr", s.str(2)}, {"to_addrs", s.str(3)}, {"cc_addrs", s.str(4)}, {"bcc_addrs", s.str(5)},
                         {"subject", s.str(6)}, {"attachments", s.str(7)}, {"attachment_count", s.i64(8)},
                         {"seen", s.i64(9) != 0}, {"flagged", s.i64(10) != 0}, {"purged", s.i64(11) != 0},{"raw_size",s.i64(12)}});
        if(!members.empty())items.back()["members"]=members.at(s.i64(0));
    }
    out["items"] = items;
    if(jbool(params,"attachment_preview")){
        for(auto& item:out["items"]){
            item["parts"]=db::rows(R"(SELECT p.path,p.filename,p.size,e.raw_sha256 FROM parts p
                JOIN emails e ON e.id=p.email_id WHERE e.id=? AND p.is_attachment AND p.path<>'' AND NOT p.is_body)",item.at("id").get<int64_t>());
        }
    }
    return out;
}

std::vector<int64_t> resolve_ids(const json& params) {
    Where w = build_where(params);
    auto s = db::q("SELECT e.id FROM emails e WHERE " + w.sql + " ORDER BY e.id");
    bind_all(s, w.args);
    std::vector<int64_t> out;
    while (s.step()) out.push_back(s.i64(0));
    return out;
}

std::vector<int64_t> resolve_target_ids(const json& params) {
    if (params.contains("email_ids") && params["email_ids"].is_array() && !params["email_ids"].empty()) {
        std::vector<int64_t> out;
        for (auto& x : params["email_ids"]) out.push_back(x.is_number() ? x.get<int64_t>() : std::stoll(x.get<std::string>()));
        return out;
    }
    if (params.contains("search") && params["search"].is_object()) return resolve_ids(params["search"]);
    throw std::runtime_error("nessuna email selezionata");
}

}  // namespace search
