#include "platform.h"
#include "jobs.h"

#include <chrono>
#include <mutex>
#include <thread>

#include "log.h"
#include "util.h"

namespace jobs {

static std::map<std::string, Handler> g_handlers;
static std::mutex g_claim;

static int64_t now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Call inside the same transaction as the new message. Keep the existing
// sync_members table and sync_filters key to resume jobs from version 1.2.4.
void Ctx::reserve_for_filters(int64_t email_id) {
    db::run("UPDATE emails SET filters_applied=1 WHERE id=?",email_id);
    db::run("INSERT INTO sync_members(job_id,email_id) VALUES(?,?)",id,email_id);
}

void Ctx::log(const std::string& line) {
    time_t t = time(nullptr);
    struct tm lt;
    localtime_s(&lt, &t);
    char b[32];
    strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S ", &lt);
    logbuf_ += b + line + "\n";
    logn_++;
    flush(logn_ > 50);
}

void Ctx::update(std::optional<int64_t> p, std::optional<int64_t> t, std::optional<std::string> m, bool force) {
    if (p) progress = *p;
    if (t) total = t;
    if (m) message = *m;
    flush(force);
}

void Ctx::flush(bool force) {
    int64_t n = now_ms();
    if (!force && n - last_ms_ < 1500) return;
    last_ms_ = n;
    std::string lg;
    lg.swap(logbuf_);
    logn_ = 0;
    auto s = db::q("UPDATE jobs SET progress=?, total=?, message=?, log=substr(log || ?, -200000) WHERE id=? RETURNING cancel_requested");
    s.args(progress, total, util::truncate_utf8(message, 1000), lg, id);
    bool cancel = s.step() && s.i64(0);
    s.exec();
    if (cancel) throw Cancelled();
}

int64_t enqueue(const std::string& type, const json& params) {
    db::run("INSERT INTO jobs(type, params, created_at) VALUES (?,?,?)", type, params.dump(), util::now());
    return db::last_id();
}

void register_handler(const std::string& type, Handler h) { g_handlers[type] = std::move(h); }

void recover_after_restart() {
    db::run("UPDATE jobs SET status='error', message='interrotto dalla chiusura del programma', finished_at=? WHERE status='running'",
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
            Ctx ctx(id, params.is_discarded() ? json::object() : params);
            auto [result, msg] = it->second(ctx);
            ctx.flush(true);
            if (type=="imap_sync" || type=="import_path") {
                db::Tx tx;
                if (!params.contains("sync_filters") &&
                    db::scalar("SELECT EXISTS(SELECT 1 FROM sync_members WHERE job_id=?)",id) &&
                    db::scalar("SELECT EXISTS(SELECT 1 FROM filters WHERE enabled=1 AND json_array_length(actions)>0)")) {
                    db::run("UPDATE jobs SET status='waiting',message=?,result=? WHERE id=?",msg,result.dump(),id);
                    tx.commit();
                    continue;
                }
                db::run("DELETE FROM sync_members WHERE job_id=?",id);
                finish(id,"done",msg,result);
                tx.commit();
            } else finish(id, "done", msg, result);
            LOG("lavoro " << id << " completato: " << msg);
        } catch (const Cancelled&) {
            finish(id, "cancelled", "annullato dall'utente");
        } catch (const std::exception& e) {
            LOG("lavoro " << id << " in errore: " << e.what());
            if (id) {
                try { finish(id, "error", e.what(), nullptr, std::string("ERRORE: ") + e.what() + "\n"); } catch (...) {}
            } else {
                std::this_thread::sleep_for(std::chrono::seconds(3));
            }
        }
    }
}

void start_workers(int n) {
    for (int i = 0; i < n; i++) std::thread(loop).detach();
}

}  // namespace jobs
