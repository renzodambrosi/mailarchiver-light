// Coda dei lavori (tabella jobs): importazioni, sincronizzazioni, esportazioni...
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>

#include "db.h"

namespace jobs {
json protection();
bool low_space();
void space_check();

std::unique_ptr<db::Tx> begin_import_batch();
int clean_history(bool errors);
int history_days();
void set_history_days(int days);
int clean_old_history();
bool request_stop(int64_t id);
bool stopping(int64_t id);

struct Cancelled : std::exception {};

class Ctx {
public:
    explicit Ctx(int64_t id, json params) : id(id), params(std::move(params)) {}
    int64_t id;
    json params;
    int64_t progress = 0;
    std::optional<int64_t> total;
    std::string message;

    bool streaming=false;
    int64_t processed_mail=0;
    void reserve_for_filters(int64_t email_id);
    void log(const std::string& line);
    void note(const std::string& line);  // come log, ma senza scrivere subito: non lancia mai Cancelled
    std::string unsaved() const { return logbuf_; }
    void update(std::optional<int64_t> progress, std::optional<int64_t> total = {}, std::optional<std::string> message = {},
                bool force = false);
    void flush(bool force = false);  // scrive su DB; lancia Cancelled se richiesto
    bool checkpoint();
    void check_cancel() { flush(); }

private:
    std::string logbuf_;
    int logn_ = 0;
    int64_t last_ms_ = 0;
    int64_t sample_ms_=0, sample_bytes_=0, sample_mail_=0;
    double byte_rate_=0, mail_rate_=0;
};

// Il gestore ritorna (risultato JSON, messaggio)
using Handler = std::function<std::pair<json, std::string>(Ctx&)>;

int64_t enqueue(const std::string& type, const json& params = json::object());
void register_handler(const std::string& type, Handler h);
int64_t queue_sync(json params,bool automatic);
void start_workers(int n);
void recover_after_restart();

}  // namespace jobs
