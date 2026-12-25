#include "filters.h"

#include <chrono>
#include <map>
#include <set>
#include <thread>

#include "archive.h"
#include "imap.h"
#include "log.h"
#include "search.h"
#include "store.h"
#include "util.h"

namespace filters {

namespace {

const int BATCH = 2000;
const size_t MAX_ACTIONS = 10;
const std::map<std::string, std::string> LABELS = {{"assign", "Assegna a cartella"}, {"export", "Esporta in un file"},
    {"adel", "Elimina dall'archivio locale"}, {"del", "Elimina dal server IMAP"}};

json validate_action(const std::string& t, const json& p0) {
    json p = p0.is_object() ? p0 : json::object();
    if (t == "assign") {
        try {
            return {{"folder", store::norm_folder(p.value("folder", ""))}, {"exclusive", p.value("exclusive", false)}};
        } catch (const std::exception& e) {
            throw std::runtime_error(e.what());
        }
    }
    if (t == "export") {
        std::string f = p.value("format", "");
        if (!archive::normalize_format(f)) throw std::runtime_error("formato non valido");
        return {{"format", f}};
    }
    if (t == "adel") return {{"mode", p.value("mode", "") == "full" ? "full" : "purge"}};
    if (t == "del") {
        int64_t aid = 0;
        if (p.contains("account_id")) aid = p["account_id"].is_number() ? p["account_id"].get<int64_t>() : atoll(p["account_id"].get<std::string>().c_str());
        if (!db::scalar("SELECT count(*) FROM accounts WHERE id=?", aid)) throw std::runtime_error("account IMAP non valido");
        std::string mode = p.value("mode", "");
        if (mode != "trash" && mode != "permanent") throw std::runtime_error("modalità non valida");
        return {{"account_id", aid}, {"mode", mode}, {"delete_local", p.value("delete_local", false)}};
    }
    throw std::runtime_error("azione non valida");
}

std::string action_detail(const json& a, const std::map<int64_t, std::string>& accnames, bool en) {
    json p = a.value("params", json::object());
    std::string t = a.value("type", "");
    if (t == "assign") return p.value("folder", "") + (p.value("exclusive", false) ? (en ? " (only this folder)" : " (solo questa)") : "");
    if (t == "export") {
        auto fmt=p.value("format","");
        if (fmt=="tgz")return "EML (.tar.gz)";
        if (fmt=="mbox" || fmt=="mbox.gz") return fmt;
        return std::string(fmt=="mbox-folders"?"mbox":"EML")+(en?" by folder (.zip)":" per cartella (.zip)");
    }
    if (t == "adel") return p.value("mode", "") == "full" ? (en ? "complete" : "completa") : (en ? "remove contents (local trash)" : "solo dati (cestino locale)");
    if (t == "del") {
        auto it = accnames.find(p.value("account_id", int64_t(0)));
        return (it == accnames.end() ? std::string("?") : it->second) + " · " +
               (p.value("mode", "") == "permanent" ? (en ? "permanent" : "definitiva") : (en ? "server trash" : "cestino del server")) +
               (p.value("delete_local", false) ? (en ? " \u00b7 also from local archive" : " · anche dall'archivio locale") : "");
    }
    return "";
}

std::string describe(const json& c, bool en) {
    static const std::map<std::string, std::string> english = {{"all","Exact email address"},{"all_domain","Exact domain"},{"sender_domain","Sender domain"},{"recipient_domain","Recipient domain"},{"sender","Exact sender"},{"recipient","Exact recipient"},{"from","From"},{"to","To"},{"cc","CC"},{"bcc","BCC"},
        {"subject","Subject"},{"text","Text"},{"attachments","Attachments"},{"folder","Folder"},{"any","Everywhere"}};
    static const std::map<std::string, std::string> italian = {{"all","Email esatta"},{"all_domain","Dominio esatto"},{"sender_domain","Dominio mittente"},{"recipient_domain","Dominio destinatario"},{"sender","Mittente esatto"},{"recipient","Destinatario esatto"},{"from", "Da"}, {"to", "A"}, {"cc", "CC"}, {"bcc", "CCN"},
        {"subject", "Oggetto"}, {"text", "Testo"}, {"attachments", "Allegati"}, {"folder", "Cartella"}, {"any", "Ovunque"}};
    const auto& names = en ? english : italian;
    std::vector<std::string> parts;
    if (!c.value("q", "").empty()) parts.push_back(std::string(c.contains("q_regex") && c["q_regex"] == true ? "Regex " : "") + (en ? "everywhere \"" : "ovunque \"") + c.value("q", "") + "\"");
    if (c.contains("adv") && c["adv"].is_array()) {
        int i = 0;
        for (auto& a : c["adv"]) {
            std::string f = a.value("field", "");
            auto n = names.find(f);
            std::string s = (n == names.end() ? f : n->second) + (a.value("not", false) ? (en ? " does not contain" : " non contiene") : (en ? " contains" : " contiene")) + " \"" +
                            a.value("value", "") + "\"";
            if (a.contains("regex") && a["regex"] == true) s = "Regex " + s;
            if (i++) s = (util::lower(a.value("op", "")) == "or" ? (en ? "OR " : "O ") : (en ? "AND " : "E ")) + s;
            parts.push_back(s);
        }
    }
    if (!c.value("date_from", "").empty() || !c.value("date_to", "").empty())
        parts.push_back("date " + (c.value("date_from", "").empty() ? std::string("…") : c.value("date_from", "")) + " → " +
                        (c.value("date_to", "").empty() ? std::string("…") : c.value("date_to", "")));
    if (c.value("same_attachment", false)) parts.push_back(en ? "same attachment" : "stesso allegato");
    if (c.value("has_attachments", false)) parts.push_back((en ? "with attachments" : "con allegati"));
    if (!c.value("vfolder", "").empty()) parts.push_back((en ? "folder " : "cartella ") + c.value("vfolder", ""));
    return parts.empty() ? (en ? "all messages" : "tutte le email") : util::join(parts, " · ");
}

bool uses_content(const json& c) {
    if (!util::trim(c.value("q", "")).empty()) return true;
    if (c.contains("adv") && c["adv"].is_array())
        for (auto& a : c["adv"]) {
            std::string f = a.value("field", "");
            if (f == "text" || f == "attachments" || f == "any") return true;
        }
    return false;
}

int apply_pending() {
    json flts = db::rows("SELECT * FROM filters WHERE enabled=1 ORDER BY position, id");
    if (flts.empty()) {
        db::run("UPDATE emails SET filters_applied=1 WHERE id IN (SELECT id FROM emails WHERE filters_applied=0 LIMIT 20000)");
        return db::changes();
    }
    bool wait_index = false;
    for (auto& f : flts) wait_index |= uses_content(f["criteria"]);
    std::vector<int64_t> cand;
    {
        auto s = db::q(std::string("SELECT e.id FROM emails e WHERE e.filters_applied=0 ") +
                       (wait_index ? "AND NOT EXISTS (SELECT 1 FROM parts p WHERE p.email_id=e.id AND p.extract_status IN ('pending','running')) " : "") +
                       "ORDER BY e.id LIMIT " + std::to_string(BATCH));
        while (s.step()) cand.push_back(s.i64(0));
    }
    if (cand.empty()) return 0;
    std::set<int64_t> remaining(cand.begin(), cand.end());
    struct Enq { json f; std::vector<int64_t> ids; };
    std::vector<Enq> todo;
    for (auto& f : flts) {
        if (remaining.empty()) break;
        search::Where w;
        try {
            w = search::build_where(f["criteria"]);
        } catch (const std::exception& e) {
            LOG("filtro " << f.value("name", "") << ": criteri non validi: " << e.what());
            continue;
        }
        std::string in;
        for (auto id : remaining) { if (!in.empty()) in += ','; in += std::to_string(id); }
        auto s = db::q("SELECT e.id FROM emails e WHERE " + w.sql + " AND e.id IN (" + in + ")");
        for (auto& a : w.args) s.bind_json(a);
        std::vector<int64_t> matched;
        while (s.step()) matched.push_back(s.i64(0));
        if (matched.empty()) continue;
        for (auto id : matched) remaining.erase(id);
        todo.push_back({f, matched});
    }
    db::Tx tx;
    for (auto& t : todo) {
        db::run("UPDATE filters SET matched_total = matched_total + ?, last_matched_at=? WHERE id=?", int64_t(t.ids.size()),
                util::now(), t.f["id"].get<int64_t>());
        if (t.f["actions"].is_array() && !t.f["actions"].empty())
            jobs::enqueue("filter_run", {{"filter", t.f["name"]}, {"filter_id", t.f["id"]}, {"email_ids", t.ids}, {"actions", t.f["actions"]}});
    }
    auto up = db::q("UPDATE emails SET filters_applied=1 WHERE id=?");
    for (auto id : cand) { up.reset(); up.args(id).exec(); }
    tx.commit();
    return int(cand.size());
}

}  // namespace

bool is_terminal(const json& a) {
    std::string t = a.value("type", "");
    return t == "adel" || (t == "del" && a.value("params", json::object()).value("delete_local", false));
}

json validate_actions(const json& actions) {
    json out = json::array();
    if (actions.size() > MAX_ACTIONS) throw std::runtime_error("al massimo " + std::to_string(MAX_ACTIONS) + " azioni per filtro");
    for (auto& a : actions) {
        std::string t = a.value("type", "");
        if (!LABELS.count(t)) throw std::runtime_error("azione non valida");
        if (!out.empty() && is_terminal(out.back()))
            throw std::runtime_error("dopo un'azione che elimina le email dall'archivio non si possono aggiungere altre azioni");
        out.push_back({{"type", t}, {"params", validate_action(t, a.value("params", json::object()))}});
    }
    return out;
}

json clean_criteria(const json& c) {
    json out = json::object();
    for (auto k : {"q", "date_from", "date_to", "vfolder"})
        if (c.contains(k) && c[k].is_string() && !c[k].get<std::string>().empty()) out[k] = c[k];
    for (auto k : {"q_regex","legacy_search","same_attachment"}) if (c.contains(k) && c[k] == true) out[k] = true;
    if (c.contains("has_attachments") && c["has_attachments"] == true) out["has_attachments"] = true;
    json adv = json::array();
    if (c.contains("adv") && c["adv"].is_array())
        for (auto& a : c["adv"])
            if (!util::trim(a.value("value", "")).empty()) adv.push_back(a);
    out["adv"] = adv;
    return out;
}

json list(bool en) {
    json rows = db::rows("SELECT * FROM filters ORDER BY position, id");
    std::map<int64_t, std::string> accnames;
    {
        auto s = db::q("SELECT id, name FROM accounts");
        while (s.step()) accnames[s.i64(0)] = s.str(1);
    }
    for (auto& f : rows) {
        json acts = json::array();
        for (auto& a : f["actions"]) {
            json x = a;
            static const std::map<std::string,std::string> english = {{"assign","Assign to folder"},{"export","Export to file"},
                {"adel","Delete from local archive"},{"del","Delete from IMAP server"}};
            const auto& labels = en ? english : LABELS;
            auto l = labels.find(a.value("type", ""));
            x["label"] = l == labels.end() ? a.value("type", "") : l->second;
            x["detail"] = action_detail(a, accnames, en);
            acts.push_back(x);
        }
        f["summary"] = describe(f["criteria"], en);
        f["can_add"] = !(acts.size() && is_terminal(acts.back()));
        f["actions"] = acts;
        f["enabled"] = f["enabled"].get<int64_t>() != 0;
        if (!f["last_matched_at"].is_null()) f["last_matched_at"] = util::fmt_iso_utc(f["last_matched_at"].get<int64_t>());
        f["created_at"] = util::fmt_iso_utc(f["created_at"].get<int64_t>());
    }
    return {{"filters", rows}, {"pending", db::scalar("SELECT count(*) FROM emails WHERE filters_applied=0")}};
}

std::pair<json, std::string> filter_run_job(jobs::Ctx& ctx) {
    json base = ctx.params;
    json actions = base.value("actions", json::array());
    std::vector<int64_t> ids;
    if (base.contains("criteria") && base["criteria"].is_object()) {
        ids = search::resolve_ids(base["criteria"]);
        ctx.log("Applica adesso: la ricerca del filtro trova " + std::to_string(ids.size()) + " email");
    } else if (base.contains("email_ids")) {
        for (auto& x : base["email_ids"]) ids.push_back(x.get<int64_t>());
    }
    if (ids.empty()) return {{{"emails", 0}}, "nessuna email corrisponde al filtro"};
    json steps = json::array();
    std::vector<std::string> msgs;
    size_t i = 0;
    try {
        for (auto& a : actions) {
            i++;
            std::string t = a.value("type", "");
            json params = a.value("params", json::object());
            params["email_ids"] = ids;
            params["filter"] = base.value("filter", "");
            if (t == "export") params["prefix"] = "filtro";
            if (t == "del") params["dry_run"] = false;
            ctx.params = params;
            std::string label = LABELS.count(t) ? LABELS.at(t) : t;
            std::string head = "azione " + std::to_string(i) + "/" + std::to_string(actions.size()) + ": " + label;
            ctx.log("--- " + head);
            ctx.update({}, {}, head, true);
            std::pair<json, std::string> r;
            if (t == "assign") r = archive::assign_folder_job(ctx);
            else if (t == "export") r = archive::export_selection_job(ctx);
            else if (t == "adel") r = archive::archive_delete_job(ctx);
            else if (t == "del") r = imap::delete_job(ctx);
            else throw std::runtime_error("azione sconosciuta: " + t);
            ctx.log(r.second);
            steps.push_back({{"type", t}, {"result", r.first}, {"message", r.second}});
            msgs.push_back(std::to_string(i) + ") " + r.second);
        }
    } catch (...) {
        ctx.params = base;
        throw;
    }
    ctx.params = base;
    return {{{"emails", ids.size()}, {"steps", steps}}, std::to_string(ids.size()) + " email · " + util::join(msgs, " · ")};
}

namespace {
struct Preview {
    json data;
    std::vector<std::pair<int64_t,int64_t>> targets;
};

Preview plan(int64_t job, bool en) {
    Preview p;
    auto rules=list(en)["filters"];
    json rows=json::array();
    bool needs_index=false;
    for (auto& f:rules) if (f["enabled"]==true) {
        needs_index |= uses_content(f["criteria"]);
        rows.push_back({{"id",f["id"]},{"name",f["name"]},{"criteria",f["criteria"]},
                        {"actions",f["actions"]},{"count",0}});
    }
    if (needs_index && db::scalar("SELECT EXISTS(SELECT 1 FROM sync_members m JOIN parts p ON p.email_id=m.email_id "
                                "WHERE m.job_id=? AND p.extract_status IN ('pending','running'))",job)) {
        p.data={{"indexing",true}};
        return p;
    }
    auto total=db::scalar("SELECT count(*) FROM sync_members m JOIN emails e ON e.id=m.email_id "
                          "WHERE m.job_id=? AND e.purged_at IS NULL",job);
    std::set<int64_t> seen;
    std::string digest=std::to_string(job)+":"+std::to_string(total);
    for (auto& f:rows) {
        auto w=search::build_where(f["criteria"]);
        auto q=db::q("SELECT e.id FROM sync_members m JOIN emails e ON e.id=m.email_id "
                     "WHERE m.job_id=? AND e.purged_at IS NULL AND ("+w.sql+") ORDER BY e.id");
        q.bind(job);
        for (auto& a:w.args) q.bind_json(a);
        auto fid=f["id"].get<int64_t>();
        auto before=p.targets.size();
        while(q.step()) {
            auto id=q.i64(0);
            if (seen.insert(id).second) p.targets.emplace_back(id,fid);
        }
        f["count"]=p.targets.size()-before;
        json acts=json::array();
        for (auto& a:f["actions"]) {
            json item={{"type",a["type"]},{"params",a["params"]}};
            if (a["type"]=="del")
                item["server"]=db::row("SELECT name,host,port,username FROM accounts WHERE id=?",a["params"]["account_id"].get<int64_t>());
            acts.push_back(item);
        }
        digest+=json::array({fid,f["name"],f["criteria"],acts}).dump();
    }
    if (!p.targets.empty()) {
        for(auto& target:p.targets)
            digest+=":"+std::to_string(target.first)+"/"+std::to_string(target.second);
    }
    p.data={{"filters",rows},{"total",total},{"unmatched",total-int64_t(seen.size())},{"token",util::sha256_hex(digest)}};
    return p;
}
}

json preview_batch(int64_t job,bool en) {
    db::exec("BEGIN");
    try {
        if (!db::scalar("SELECT count(*) FROM jobs WHERE id=? AND status='waiting' AND type IN ('imap_sync','import_path','deposit')",job))
            throw std::runtime_error("attività non in attesa");
        auto p=plan(job,en);
        db::exec("COMMIT");
        return p.data;
    } catch (...) { db::exec("ROLLBACK"); throw; }
}

// Called inside the sync completion transaction. Reuse the same job and
// snapshot the rule order before waiting for attachment extraction.
void queue_automatic(int64_t job,json params,const json& result,const std::string& message) {
    auto rules=db::rows("SELECT id,name,criteria,actions FROM filters WHERE enabled=1 ORDER BY position,id");
    auto limit=jobs::protection().at("limit").get<int64_t>();
    const auto members=db::scalar("SELECT count(*) FROM sync_members WHERE job_id=?",job);
    if(members>limit){
        for(auto& rule:rules)for(auto& a:rule["actions"])if(a["type"]=="del"||a["type"]=="adel"){
            db::run("UPDATE jobs SET status='waiting',result=?,message=? WHERE id=?",result.dump(),
                    "STOP · "+std::to_string(members)+" nuove email con filtri di eliminazione attivi, soglia "+std::to_string(limit)+". Controlla con Applica filtri oppure alza la soglia in Esporta → Protezione dati e pianificazione",job);
            return;
        }
    }
    bool indexing=false;
    for (auto& f:rules) indexing |= uses_content(f["criteria"]);
    if (indexing)
        indexing=db::scalar("SELECT EXISTS(SELECT 1 FROM sync_members m JOIN parts p ON p.email_id=m.email_id "
                            "WHERE m.job_id=? AND p.extract_status IN ('pending','running'))",job);
    params["sync_filters"]=rules;
    db::run("UPDATE jobs SET status=?,params=?,result=?,message=?,progress=0,total=NULL WHERE id=?",
            indexing?"indexing":"queued",params.dump(),result.dump(),message,job);
}

bool confirm_batch(int64_t job, bool apply, const std::string& token) {
    db::Tx tx;
    auto row=db::row("SELECT params FROM jobs WHERE id=? AND type IN ('imap_sync','import_path','deposit') AND status='waiting'",job);
    if (row.is_null()) return false;
    if (!apply) {
        db::run("DELETE FROM sync_members WHERE job_id=?",job);
        db::run("UPDATE jobs SET status='done',finished_at=?,log=log||? WHERE id=?",util::now(),
                "Conclusa senza filtri\n",job);
    } else {
        auto p=plan(job,false);
        if (token.empty() || p.data.value("token","")!=token) return false;
        // Freeze both the rules and exact first-match membership before any action runs.
        auto upd=db::q("UPDATE sync_members SET matched=? WHERE job_id=? AND email_id=?");
        for (auto& target:p.targets) {
            upd.reset();
            upd.args(target.second,job,target.first).exec();
        }
        row["params"]["sync_filters"]=p.data["filters"];
        row["params"]["planned"]=true;
        db::run("UPDATE jobs SET status='queued',params=?,progress=0,total=NULL,cancel_requested=0 WHERE id=?",
                row["params"].dump(),job);
    }
    tx.commit();
    return true;
}

std::pair<json,std::string> run_batch_filters(jobs::Ctx& ctx) {
    auto rules=ctx.params.at("sync_filters");
    const bool planned=ctx.params.value("planned",false);
    json result=db::row("SELECT result FROM jobs WHERE id=?",ctx.id)["result"];
    result["filters"]=json::array();
    int64_t count=0;
    for (auto& f:rules) {
        ctx.check_cancel();
        std::vector<int64_t> ids;
        if (planned) {
            auto q=db::q("SELECT m.email_id FROM sync_members m JOIN emails e ON e.id=m.email_id "
                         "WHERE m.job_id=? AND m.matched=? AND e.purged_at IS NULL ORDER BY m.email_id",
                         ctx.id,f["id"].get<int64_t>());
            while(q.step()) ids.push_back(q.i64(0));
            if (ids.size()!=f.at("count").get<size_t>()) throw std::runtime_error("anteprima non più valida");
        } else {
            auto w=search::build_where(f["criteria"]);
            auto q=db::q("SELECT e.id FROM sync_members m JOIN emails e ON e.id=m.email_id "
                         "WHERE m.job_id=? AND m.matched=0 AND e.purged_at IS NULL AND ("+w.sql+")");
            q.bind(ctx.id);
            for (auto& a:w.args) q.bind_json(a);
            while(q.step()) ids.push_back(q.i64(0));
        }
        if (ids.empty()) continue;
        {
            db::Tx tx;
            auto upd=db::q("UPDATE sync_members SET matched=1 WHERE job_id=? AND email_id=?");
            if (!planned) for (auto id:ids) { upd.reset(); upd.args(ctx.id,id).exec(); }
            db::run("UPDATE filters SET matched_total=matched_total+?,last_matched_at=? WHERE id=?",
                    int64_t(ids.size()),util::now(),f["id"].get<int64_t>());
            tx.commit();
        }
        ctx.log(f["name"].get<std::string>()+" · "+std::to_string(ids.size())+" email");
        if (f["actions"].empty()) continue;
        ctx.params={{"filter",f["name"]},{"email_ids",ids},{"actions",f["actions"]}};
        auto r=filter_run_job(ctx);
        r.first["filter"]=f["name"];
        result["filters"].push_back(r.first);
        count+=int64_t(ids.size());
    }
    return {result,"nuove "+std::to_string(result.at("new").get<int64_t>())+" · "+std::to_string(count)+" email con azioni"};
}

void start_loop() {
    std::thread([] {
        while (true) {
            try {
                if (db::scalar("SELECT EXISTS(SELECT 1 FROM jobs WHERE status='indexing')"))
                    db::run("UPDATE jobs SET status='queued' WHERE status='indexing' AND NOT EXISTS "
                            "(SELECT 1 FROM sync_members m JOIN parts p ON p.email_id=m.email_id "
                            "WHERE m.job_id=jobs.id AND p.extract_status IN ('pending','running'))");
                if(db::scalar("SELECT EXISTS(SELECT 1 FROM jobs WHERE status='collecting' AND type='deposit')")) {
                    db::Tx tx;
                    for(auto& row:db::rows("SELECT id,result FROM jobs WHERE status='collecting' AND type='deposit' "
                                           "AND json_extract(params,'$.last_append')<=?",util::now()-15)) {
                        if(db::meta_get("deposit_auto","0")=="1")
                            queue_automatic(row["id"].get<int64_t>(),json::object(),row["result"],"IMAP APPEND");
                        else db::run("UPDATE jobs SET status='waiting' WHERE id=?",row["id"].get<int64_t>());
                    }
                    tx.commit();
                }
                int n = apply_pending();
                if (n) {
                    LOG("filtri: esaminate " << n << " email nuove");
                    continue;
                }
            } catch (const std::exception& e) {
                LOG("filtri: " << e.what());
            }
            std::this_thread::sleep_for(std::chrono::seconds(15));
        }
    }).detach();
}

}  // namespace filters
