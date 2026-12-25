#include "platform.h"
#include "jobs.h"

#include <algorithm>
#include <chrono>
#include <mutex>
#include <thread>

#include "log.h"
#include "config.h"
#include "filters.h"
#include "util.h"

namespace jobs {
#include "safety.inc"

static std::map<std::string, Handler> g_handlers;
static std::mutex g_claim;

// Once cleanup is waiting for SQLite, don't let an importer immediately
// reacquire the writer lock for its next batch. Never hold this gate while
// processing messages, paused, or committing the current transaction.
static std::mutex history_gate;
std::unique_ptr<db::Tx> begin_import_batch() {
    std::lock_guard<std::mutex> gate(history_gate);
    return std::make_unique<db::Tx>();
}
int clean_history(bool errors) {
    std::lock_guard<std::mutex> gate(history_gate);
    db::run(errors ? "DELETE FROM jobs WHERE status='error'"
                   : "DELETE FROM jobs WHERE status IN ('done','cancelled')");
    return db::changes();
}
// Days after which completed and cancelled jobs leave the list automatically (0 = never).
int history_days() {
    try { return std::clamp(std::stoi(db::meta_get("jobs_retention","0")),0,3650); } catch (...) { return 0; }
}
void set_history_days(int days) { db::meta_set("jobs_retention",std::to_string(days)); }
int clean_old_history() {
    int days=history_days();
    if (!days) return 0;
    std::lock_guard<std::mutex> gate(history_gate);
    db::run("DELETE FROM jobs WHERE status IN ('done','cancelled') AND finished_at IS NOT NULL AND finished_at<?",
            int64_t(util::now()-days*int64_t(86400)));
    return db::changes();
}

// Notifications must not queue behind an import holding the SQLite write lock.
static std::mutex stops_mutex;
static std::map<int64_t,bool> stops;
bool request_stop(int64_t id) {
    std::lock_guard<std::mutex> lock(stops_mutex);
    auto it=stops.find(id);
    if (it==stops.end()) return false;
    return it->second=true;
}
bool stopping(int64_t id) {
    std::lock_guard<std::mutex> lock(stops_mutex);
    auto it=stops.find(id);
    return it!=stops.end() && it->second;
}
struct StopRegistration {
    int64_t key;
    explicit StopRegistration(int64_t id):key(id) {
        if (key) { std::lock_guard<std::mutex> lock(stops_mutex); stops[key]=false; }
    }
    bool close(bool final=false) {
        if (!key) return false;
        std::lock_guard<std::mutex> lock(stops_mutex);
        if (!final && stops.at(key)) return true;
        auto node=stops.extract(key);
        key=0;
        return node.mapped();
    }
    ~StopRegistration() { close(true); }
};

static int64_t now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Call inside the same transaction as the new message. Keep the existing
// sync_members table and sync_filters key to resume jobs from version 1.2.4.
void Ctx::reserve_for_filters(int64_t email_id) {
    db::run("UPDATE emails SET filters_applied=1 WHERE id=?",email_id);
    db::run("INSERT INTO sync_members(job_id,email_id) VALUES(?,?)",id,email_id);
}

void Ctx::note(const std::string& line) {
    time_t t = time(nullptr);
    struct tm lt;
    localtime_s(&lt, &t);
    char b[32];
    strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S ", &lt);
    logbuf_ += b + line + "\n";
    logn_++;
}

void Ctx::log(const std::string& line) {
    note(line);
    flush(logn_ > 50);
}

void Ctx::update(std::optional<int64_t> p, std::optional<int64_t> t, std::optional<std::string> m, bool force) {
    if (p) progress = *p;
    if (t) total = t;
    if (m) message = *m;
    flush(force);
}

void Ctx::flush(bool force) {
    if (stopping(id)) throw Cancelled();
    int64_t n = now_ms();
    if (!force && n - last_ms_ < 1500) return;
    last_ms_ = n;
    space_check();
    std::string lg;
    lg.swap(logbuf_);
    logn_ = 0;
    // Smooth rates over recent active samples. Pauses and input changes reset the window.
    std::optional<std::string> live;
    if (streaming) {
        if (sample_ms_ && n>sample_ms_ && progress>=sample_bytes_) {
            double dt=double(n-sample_ms_)/1000;
            double weight=byte_rate_>0 ? dt/(dt+5) : 1;
            byte_rate_+=weight*((progress-sample_bytes_)/dt-byte_rate_);
            mail_rate_+=weight*((processed_mail-sample_mail_)/dt-mail_rate_);
            json rate={{"bytes_sec",byte_rate_},{"mail_sec",mail_rate_}};
            if (total && progress<*total && byte_rate_>=1)
                rate["remaining_sec"]=double(*total-progress)/byte_rate_;
            live=rate.dump();
        } else {
            byte_rate_=mail_rate_=0;
            live="{}";
        }
        sample_ms_=n;
        sample_bytes_=progress;
        sample_mail_=processed_mail;
    } else sample_ms_=0;
    auto s = db::q("UPDATE jobs SET progress=?, total=?, message=?, log=substr(log || ?, -200000),"
                   "result=coalesce(?,result) WHERE id=? RETURNING cancel_requested");
    s.args(progress, total, util::truncate_utf8(message, 1000), lg, live, id);
    bool cancel = s.step() && s.i64(0);
    s.exec();
    if (cancel) throw Cancelled();
    if (params.contains("path") && sqlite3_get_autocommit(db::conn())) checkpoint();
}

// Pause only between transactions. No SQLite cursor or write lock survives the sleep.
bool Ctx::checkpoint() {
    bool waited=false;
    for (;;) {
        if (stopping(id)) throw Cancelled();
        auto row=db::row("SELECT status,cancel_requested FROM jobs WHERE id=?",id);
        if (row.is_null() || row["cancel_requested"]==1) throw Cancelled();
        if (row["status"]=="pausing") {
            db::run("UPDATE jobs SET status='paused' WHERE id=? AND status='pausing'",id);
        } else if (row["status"]!="paused") return waited;
        sample_ms_=0;
        waited=true;
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
}

int64_t enqueue(const std::string& type, const json& params) {
    db::run("INSERT INTO jobs(type, params, created_at) VALUES (?,?,?)", type, params.dump(), util::now());
    return db::last_id();
}

void register_handler(const std::string& type, Handler h) { g_handlers[type] = std::move(h); }

void recover_after_restart() {
    db::run("UPDATE jobs SET status='held',message='STOP · Review interrupted filters' WHERE status IN ('running','paused','pausing') AND (json_type(params,'$.sync_filters') IS NOT NULL OR type='filter_run')");

    db::run("UPDATE jobs SET status='queued',params=json_remove(params,'$.retention_days','$.auto_filters') "
            "WHERE status IN ('running','paused','pausing') AND type IN ('imap_sync','import_path','integrity') "
            "AND cancel_requested=0 AND json_type(params,'$.sync_filters') IS NULL");
    db::run("UPDATE jobs SET status='error', message='interrotto dalla chiusura del programma', finished_at=? WHERE status IN ('running','paused','pausing')",
            util::now());
}

static void finish(int64_t id, const std::string& status, const std::string& message, const json& result = nullptr,
                   const std::string& log_tail = "") {
    db::run("UPDATE jobs SET status=?, message=?, result=?, finished_at=?, log=substr(log || ?, -200000) WHERE id=?", status,
            util::truncate_utf8(message, 2000), result.is_null() ? std::optional<std::string>() : std::optional<std::string>(result.dump()),
            util::now(), log_tail, id);
}

static void loop() {
    while (true) {
        int64_t id = 0;
        std::string type;
        json params;
        std::optional<StopRegistration> active;
        std::optional<Ctx> running;
        auto unsaved = [&] { return running ? running->unsaved() : std::string(); };
        try {
            {
                std::lock_guard<std::mutex> g(g_claim);
                auto s = db::q("UPDATE jobs SET status='running', started_at=? WHERE id = (SELECT id FROM jobs WHERE status='queued' "
                               "ORDER BY id LIMIT 1) RETURNING id, type, params", util::now());
                if (s.step()) {
                    id = s.i64(0);
                    type = s.str(1);
                    params = json::parse(s.str(2), nullptr, false);
                    json_strip_nulls(params);
                }
                s.exec();
            }
            if (!id) {
                std::this_thread::sleep_for(std::chrono::milliseconds(700));
                continue;
            }
            auto it = g_handlers.find(type);
            if (it == g_handlers.end()) throw std::runtime_error("tipo di lavoro sconosciuto: " + type);
            LOG("avvio lavoro " << id << " " << type);
            Ctx& ctx = running.emplace(id, params.is_discarded() ? json::object() : params);
            active.emplace((type=="import_path" || type=="imap_sync" || type=="integrity") && !params.contains("sync_filters") ? id : 0);
            space_check();
            auto [result, msg] = it->second(ctx);
            ctx.flush(true);
            if (type=="imap_sync" || type=="import_path" || type=="integrity") ctx.checkpoint();
            if (active->close()) throw Cancelled();
            if (type=="imap_sync" || type=="import_path" || type=="deposit") {
                db::Tx tx;
                if (!params.contains("sync_filters") &&
                    db::scalar("SELECT EXISTS(SELECT 1 FROM sync_members WHERE job_id=?)",id) &&
                    db::scalar("SELECT EXISTS(SELECT 1 FROM filters WHERE enabled=1 AND json_array_length(actions)>0)")) {
                    bool automatic=type=="imap_sync" && params.value("automatic",false) &&
                        params.value("auto_filters",false) &&
                        db::scalar("SELECT count(*) FROM accounts WHERE id=? AND enabled=1 AND sync_minutes>0 AND auto_filters=1",
                                   params.at("account_id").get<int64_t>());
                    if (automatic) filters::queue_automatic(id,params,result,msg);
                    else db::run("UPDATE jobs SET status='waiting',message=?,result=? WHERE id=?",msg,result.dump(),id);
                    tx.commit();
                    continue;
                }
                db::run("DELETE FROM sync_members WHERE job_id=?",id);
                if (!params.contains("sync_filters") && params.value("automatic",false) &&
                    result.value("permanently_deleted",0)==0 && result.value("moved_to_trash",0)==0 && result.value("cleanup_skipped",0)==0 &&
                    result.value("new",0)==0 && result.value("errors",0)==0)
                    db::run("DELETE FROM jobs WHERE id=?",id);
                else finish(id,"done",msg,result);
                tx.commit();
            } else finish(id, "done", msg, result);
            LOG("lavoro " << id << " completato: " << msg);
        } catch (const Cancelled&) {
            finish(id, "cancelled", "annullato dall'utente", nullptr, unsaved());
            LOG("lavoro " << id << " annullato");
        } catch (const std::exception& e) {
            LOG("lavoro " << id << " in errore: " << e.what());
            if (id) {
                try { finish(id, "error", e.what(), nullptr, unsaved() + "ERRORE: " + e.what() + "\n"); } catch (...) {}
            } else {
                std::this_thread::sleep_for(std::chrono::seconds(3));
            }
        }
    }
}

// Both the timer and manual requests check and enqueue under BEGIN IMMEDIATE.
int64_t queue_sync(json params, bool automatic) {
    auto id=params.at("account_id").get<int64_t>();
    db::Tx tx;
    auto row=db::row("SELECT name,takeout_at,sync_minutes,enabled,next_check,sync_range,auto_filters,retention_mode,retention_days,retention_scope,coalesce(sync_cursor,last_sync_at) AS cursor, "
        "CASE WHEN auth_type='oauth2_ms' THEN oauth_enc IS NOT NULL WHEN auth_type='external' THEN cert_path<>'' "
        "ELSE secret_enc IS NOT NULL END AS ready FROM accounts WHERE id=?",id);
    if (row.is_null()) throw std::runtime_error("account IMAP non valido");
    auto interval=row["sync_minutes"].get<int64_t>();
    auto now=util::now();
    if (automatic && (!interval || row["enabled"]==0 || row["ready"]==0 || row["next_check"].get<int64_t>()>now)) return 0;
    if (db::scalar("SELECT EXISTS(SELECT 1 FROM jobs WHERE type='imap_sync' AND status IN ('queued','running','pausing','paused','indexing') "
                   "AND json_extract(params,'$.account_id')=?)",id)) return 0;
    if(db::scalar("SELECT count(*) FROM jobs WHERE type IN ('import_path','takeout_link') AND status IN ('queued','running','pausing','paused') AND json_extract(params,'$.gmail_account_id')=?",id))return 0;
    if(!automatic && !row["takeout_at"].is_null() && row["cursor"].is_number() &&
       !params.value("full",false) && !params.contains("date_from") && !params.contains("date_to"))
        params["date_from"]=util::fmt_iso_utc(row["cursor"].get<int64_t>()-3600);
    params["account_name"]=row["name"];
    params["automatic"]=automatic;
    if (row["retention_days"]>0 && (row["retention_scope"]=="all" || row["retention_scope"]==(automatic?"automatic":"manual")))
    {
        params["retention_days"]=row["retention_days"];
        params["retention_mode"]=row["retention_mode"];
    }
    if (automatic) {
        auto range=row["sync_range"].get<std::string>();
        params["sync_range"]=range;
        params["auto_filters"]=row["auto_filters"]==1;
        if (range=="last") {
            if (!row["cursor"].is_null()) params["date_from"]=util::fmt_iso_utc(row["cursor"].get<int64_t>()-3600);
        } else if (range!="all") {
            auto hours=range=="24h"?24:range=="7d"?168:720;
            params["date_from"]=util::fmt_iso_utc(now-hours*3600);
        }
    }
    auto job=enqueue("imap_sync",params);
    db::run("UPDATE accounts SET next_check=? WHERE id=?",now+interval*60,id);
    tx.commit();
    return job;
}

static void scheduler() {
    int64_t last_cleanup=0;
    for (;;) {
        try {schedule_checks();}catch(const std::exception& e){LOG("Maintenance: "<<e.what());}
        if (util::now()-last_cleanup>=600) {
            last_cleanup=util::now();
            try { if (int n=clean_old_history()) LOG("Attività vecchie tolte dall'elenco: "<<n); }
            catch (const std::exception& e) { LOG("Pulizia attività: "<<e.what()); }
        }
        try {
            auto due=db::rows("SELECT id FROM accounts WHERE enabled=1 AND sync_minutes>0 AND next_check<=? "
                              "AND (CASE WHEN auth_type='oauth2_ms' THEN oauth_enc IS NOT NULL WHEN auth_type='external' THEN cert_path<>'' "
                              "ELSE secret_enc IS NOT NULL END)",util::now());
            for (auto& row:due) queue_sync({{"account_id",row["id"]}},true);
        } catch (const std::exception& e) { LOG("timer IMAP: "<<e.what()); }
        std::this_thread::sleep_for(std::chrono::seconds(5));
    }
}

void start_workers(int n) {
    std::thread(scheduler).detach();
    for (int i = 0; i < n; i++) std::thread(loop).detach();
}

}  // namespace jobs
