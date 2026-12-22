#include "db.h"
#include "search.h"

#include <chrono>
#include <mutex>
#include <thread>

#include "log.h"

std::string lower_unicode(const char* p, int n);  // in fondo al file

namespace db {

static std::string g_path;

Stmt::Stmt(sqlite3* c, std::string_view sql) : c_(c) {
    if (sqlite3_prepare_v2(c, sql.data(), (int)sql.size(), &s_, nullptr) != SQLITE_OK)
        throw Error(std::string("SQL: ") + sqlite3_errmsg(c) + " :: " + std::string(sql.substr(0, 200)));
}
Stmt::~Stmt() { if (s_) sqlite3_finalize(s_); }

Stmt& Stmt::bind(int64_t v) { sqlite3_bind_int64(s_, ++idx_, v); return *this; }
Stmt& Stmt::bind(double v) { sqlite3_bind_double(s_, ++idx_, v); return *this; }
Stmt& Stmt::bind(const std::string& v) { sqlite3_bind_text(s_, ++idx_, v.data(), (int)v.size(), SQLITE_TRANSIENT); return *this; }
Stmt& Stmt::bind(std::string_view v) { sqlite3_bind_text(s_, ++idx_, v.data(), (int)v.size(), SQLITE_TRANSIENT); return *this; }
Stmt& Stmt::bind(Null) { sqlite3_bind_null(s_, ++idx_); return *this; }
Stmt& Stmt::bind_blob(std::string_view v) {
    sqlite3_bind_blob64(s_, ++idx_, v.data(), v.size(), SQLITE_TRANSIENT);
    return *this;
}
Stmt& Stmt::bind_json(const json& j) {
    if (j.is_null()) return bind(Null{});
    if (j.is_boolean()) return bind(j.get<bool>());
    if (j.is_number_integer() || j.is_number_unsigned()) return bind(j.get<int64_t>());
    if (j.is_number_float()) return bind(j.get<double>());
    if (j.is_string()) return bind(j.get<std::string>());
    return bind(j.dump());
}

bool Stmt::step() {
    for (int attempt = 0;; attempt++) {
        int r = sqlite3_step(s_);
        if (r == SQLITE_ROW) return true;
        if (r == SQLITE_DONE) return false;
        if ((r == SQLITE_BUSY || r == SQLITE_LOCKED) && attempt < 600) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            sqlite3_reset(s_);
            continue;
        }
        throw Error(std::string("SQL: ") + sqlite3_errmsg(c_));
    }
}
void Stmt::exec() { while (step()) {} }
void Stmt::reset() { sqlite3_reset(s_); sqlite3_clear_bindings(s_); idx_ = 0; }
int64_t Stmt::i64(int c) const { return sqlite3_column_int64(s_, c); }
double Stmt::dbl(int c) const { return sqlite3_column_double(s_, c); }
std::string Stmt::str(int c) const {
    auto p = (const char*)sqlite3_column_text(s_, c);
    return p ? std::string(p, sqlite3_column_bytes(s_, c)) : std::string();
}
std::string Stmt::blob(int c) const {
    auto p = (const char*)sqlite3_column_blob(s_, c);
    return p ? std::string(p, sqlite3_column_bytes(s_, c)) : std::string();
}
bool Stmt::null(int c) const { return sqlite3_column_type(s_, c) == SQLITE_NULL; }
int Stmt::cols() const { return sqlite3_column_count(s_); }
std::string Stmt::colname(int c) const { return sqlite3_column_name(s_, c); }

json Stmt::row_json() const {
    json o = json::object();
    for (int i = 0; i < cols(); i++) {
        std::string n = colname(i);
        switch (sqlite3_column_type(s_, i)) {
            case SQLITE_NULL: o[n] = nullptr; break;
            case SQLITE_INTEGER: o[n] = i64(i); break;
            case SQLITE_FLOAT: o[n] = dbl(i); break;
            case SQLITE_BLOB: o[n] = nullptr; break;
            default: {
                std::string s = str(i);
                // colonne JSON: params/result/criteria/actions
                if ((n == "params" || n == "result" || n == "criteria" || n == "actions" || n == "action_params") &&
                    !s.empty() && (s[0] == '{' || s[0] == '[')) {
                    try { json v = json::parse(s); json_strip_nulls(v); o[n] = std::move(v); break; } catch (...) {}
                }
                o[n] = s;
            }
        }
    }
    return o;
}

// ---------------------------------------------------------------- connessioni
namespace {
struct Conn {
    sqlite3* c = nullptr;
    ~Conn() { if (c) sqlite3_close_v2(c); }
};
thread_local Conn t_conn;

// lower() di SQLite gestisce solo ASCII: questa versione gestisce l'Unicode (usata per ordinamenti)
void ulower(sqlite3_context* ctx, int, sqlite3_value** v) {
    auto p = (const char*)sqlite3_value_text(v[0]);
    if (!p) { sqlite3_result_null(ctx); return; }
    int n = sqlite3_value_bytes(v[0]);
    // conversione via Windows (CharLowerBuffW)
    std::string r = lower_unicode(p, n);
    sqlite3_result_text(ctx, r.data(), (int)r.size(), SQLITE_TRANSIENT);
}
}  // namespace

sqlite3* conn() {
    if (!t_conn.c) {
        if (g_path.empty()) throw Error("database non aperto");
        if (sqlite3_open_v2(g_path.c_str(), &t_conn.c, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX, nullptr) != SQLITE_OK)
            throw Error(std::string("apertura database: ") + sqlite3_errmsg(t_conn.c));
        sqlite3_busy_timeout(t_conn.c, 60000);
        sqlite3_exec(t_conn.c, "PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA foreign_keys=ON; "
                               "PRAGMA temp_store=MEMORY; PRAGMA cache_size=-65536; PRAGMA mmap_size=268435456;",
                     nullptr, nullptr, nullptr);
        search::register_functions(t_conn.c);
        sqlite3_create_function(t_conn.c, "ulower", 1, SQLITE_UTF8 | SQLITE_DETERMINISTIC, nullptr, ulower, nullptr, nullptr);
    }
    return t_conn.c;
}

void open(const std::string& path_u8) { g_path = path_u8; conn(); }
int64_t last_id() { return sqlite3_last_insert_rowid(conn()); }
int changes() { return sqlite3_changes(conn()); }

void exec(std::string_view sql) {
    char* err = nullptr;
    std::string s(sql);
    for (int attempt = 0;; attempt++) {
        int r = sqlite3_exec(conn(), s.c_str(), nullptr, nullptr, &err);
        if (r == SQLITE_OK) return;
        std::string m = err ? err : "errore";
        sqlite3_free(err);
        err = nullptr;
        if ((r == SQLITE_BUSY || r == SQLITE_LOCKED) && attempt < 600) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }
        throw Error("SQL: " + m + " :: " + s.substr(0, 200));
    }
}

Tx::Tx() { exec("BEGIN IMMEDIATE"); }
Tx::~Tx() {
    if (!done_) {
        try { exec("ROLLBACK"); } catch (...) {}
    }
}
void Tx::commit() { exec("COMMIT"); done_ = true; }

std::string meta_get(const std::string& key, const std::string& def) {
    auto s = q("SELECT value FROM meta WHERE key=?", key);
    return s.step() ? s.str(0) : def;
}
void meta_set(const std::string& key, const std::string& value) {
    run("INSERT INTO meta(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value", key, value);
}

// ---------------------------------------------------------------- schema
static const char* SCHEMA = R"SQL(
CREATE TABLE IF NOT EXISTS meta (key TEXT PRIMARY KEY, value TEXT);

-- Allegati (contenuto decodificato) deduplicati per hash
CREATE TABLE IF NOT EXISTS blobs (
  sha256 TEXT PRIMARY KEY,
  size   INTEGER NOT NULL,
  data   BLOB NOT NULL
) WITHOUT ROWID;

-- Messaggi: "scheletro" compresso (il messaggio originale senza gli allegati estratti in blobs) + segmenti.
-- Ricostruzione byte per byte identica, verificata con raw_sha256 al momento dell'archiviazione.
CREATE TABLE IF NOT EXISTS emails (
  id               INTEGER PRIMARY KEY,
  raw_sha256       TEXT NOT NULL UNIQUE,
  raw_size         INTEGER NOT NULL,
  skel             BLOB,
  segs             TEXT,
  message_id       TEXT,
  msgid_norm       TEXT,
  date             INTEGER,
  date_header      TEXT,
  subject          TEXT NOT NULL DEFAULT '',
  from_addr        TEXT NOT NULL DEFAULT '',
  to_addrs         TEXT NOT NULL DEFAULT '',
  cc_addrs         TEXT NOT NULL DEFAULT '',
  bcc_addrs        TEXT NOT NULL DEFAULT '',
  reply_to         TEXT NOT NULL DEFAULT '',
  in_reply_to      TEXT,
  references_hdr   TEXT,
  attachments      TEXT NOT NULL DEFAULT '',
  attachment_count INTEGER NOT NULL DEFAULT 0,
  lang             TEXT,
  preview          TEXT,
  seen             INTEGER NOT NULL DEFAULT 0,
  flagged          INTEGER NOT NULL DEFAULT 0,
  imported_at      INTEGER NOT NULL,
  purged_at        INTEGER,
  purged_headers   BLOB,
  filters_applied  INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX IF NOT EXISTS emails_date_idx ON emails (date DESC, id DESC);
CREATE INDEX IF NOT EXISTS emails_msgid_idx ON emails (msgid_norm);
CREATE INDEX IF NOT EXISTS emails_purged_idx ON emails (purged_at) WHERE purged_at IS NOT NULL;
CREATE INDEX IF NOT EXISTS emails_filters_idx ON emails (id) WHERE filters_applied = 0;

CREATE TABLE IF NOT EXISTS smart_folders (name TEXT PRIMARY KEY, criteria TEXT NOT NULL);
CREATE TABLE IF NOT EXISTS email_blobs (
  email_id INTEGER NOT NULL REFERENCES emails(id) ON DELETE CASCADE,
  sha256   TEXT NOT NULL,
  PRIMARY KEY (email_id, sha256)
) WITHOUT ROWID;
CREATE INDEX IF NOT EXISTS email_blobs_sha_idx ON email_blobs (sha256);

-- Parti foglia del MIME (corpi e allegati): metadati e testo estratto
CREATE TABLE IF NOT EXISTS parts (
  id             INTEGER PRIMARY KEY,
  email_id       INTEGER NOT NULL REFERENCES emails(id) ON DELETE CASCADE,
  path           TEXT NOT NULL,
  content_type   TEXT,
  charset        TEXT,
  filename       TEXT,
  disposition    TEXT,
  content_id     TEXT,
  size           INTEGER,
  is_attachment  INTEGER NOT NULL DEFAULT 0,
  is_body        INTEGER NOT NULL DEFAULT 0,
  extract_status TEXT NOT NULL DEFAULT 'none',   -- none|pending|running|done|error|skipped
  extract_method TEXT,
  extract_error  TEXT,
  text_content   TEXT,
  text_lang      TEXT,
  ocr            INTEGER NOT NULL DEFAULT 0,
  extracted_at   INTEGER,
  UNIQUE (email_id, path)
);
CREATE INDEX IF NOT EXISTS parts_ocr_idx ON parts(id DESC,content_type) WHERE ocr=1;
CREATE INDEX IF NOT EXISTS parts_pending_idx ON parts (id) WHERE extract_status = 'pending';
CREATE INDEX IF NOT EXISTS parts_running_idx ON parts (id) WHERE extract_status = 'running';
CREATE INDEX IF NOT EXISTS parts_error_idx ON parts (id) WHERE extract_status = 'error';
CREATE INDEX IF NOT EXISTS parts_extracted_idx ON parts (extracted_at) WHERE extracted_at IS NOT NULL;

-- Ricerca a parole (accenti ignorati): testo del corpo per email, testo degli allegati per parte
CREATE VIRTUAL TABLE IF NOT EXISTS body_fts USING fts5(hdr, body, content='', contentless_delete=1,
  tokenize='unicode61 remove_diacritics 2');
CREATE VIRTUAL TABLE IF NOT EXISTS parts_fts USING fts5(text, content='', contentless_delete=1,
  tokenize='unicode61 remove_diacritics 2');
-- Ricerca "contiene" (trigrammi) su intestazioni e nomi degli allegati
CREATE VIRTUAL TABLE IF NOT EXISTS hdr_fts USING fts5(subject, from_addr, to_addrs, cc_addrs, bcc_addrs, attachments,
  content='emails', content_rowid='id', tokenize='trigram remove_diacritics 1');
CREATE TRIGGER IF NOT EXISTS emails_ai AFTER INSERT ON emails BEGIN
  INSERT INTO hdr_fts(rowid, subject, from_addr, to_addrs, cc_addrs, bcc_addrs, attachments)
  VALUES (new.id, new.subject, new.from_addr, new.to_addrs, new.cc_addrs, new.bcc_addrs, new.attachments);
END;
CREATE TRIGGER IF NOT EXISTS emails_ad AFTER DELETE ON emails BEGIN
  INSERT INTO hdr_fts(hdr_fts, rowid, subject, from_addr, to_addrs, cc_addrs, bcc_addrs, attachments)
  VALUES ('delete', old.id, old.subject, old.from_addr, old.to_addrs, old.cc_addrs, old.bcc_addrs, old.attachments);
END;

CREATE TABLE IF NOT EXISTS accounts (
  id              INTEGER PRIMARY KEY,
  name            TEXT NOT NULL UNIQUE,
  provider        TEXT NOT NULL DEFAULT 'generic',
  host            TEXT NOT NULL,
  port            INTEGER NOT NULL DEFAULT 993,
  use_ssl         INTEGER NOT NULL DEFAULT 1,
  tls_verify      INTEGER NOT NULL DEFAULT 1,
  username        TEXT NOT NULL,
  auth_type       TEXT NOT NULL DEFAULT 'password',
  secret_enc      TEXT,
  oauth_enc       TEXT,
  folders_exclude TEXT NOT NULL DEFAULT '',
  enabled         INTEGER NOT NULL DEFAULT 1,
  last_sync_at    INTEGER,
  last_error      TEXT,
  created_at      INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS account_folders (
  account_id  INTEGER NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
  name        TEXT NOT NULL,
  uidvalidity INTEGER,
  last_uid    INTEGER NOT NULL DEFAULT 0,
  PRIMARY KEY (account_id, name)
);

CREATE TABLE IF NOT EXISTS email_locations (
  id                INTEGER PRIMARY KEY,
  email_id          INTEGER NOT NULL REFERENCES emails(id) ON DELETE CASCADE,
  vfolder           TEXT NOT NULL,
  source_type       TEXT NOT NULL,
  source_path       TEXT,
  account_id        INTEGER REFERENCES accounts(id) ON DELETE SET NULL,
  folder            TEXT,
  uidvalidity       INTEGER,
  uid               INTEGER,
  internal_date     INTEGER,
  remote_deleted_at INTEGER,
  hidden            INTEGER NOT NULL DEFAULT 0,
  created_at        INTEGER NOT NULL
);
CREATE UNIQUE INDEX IF NOT EXISTS locations_uniq ON email_locations
  (email_id, vfolder, coalesce(account_id, 0), coalesce(folder, ''), coalesce(uid, 0));
CREATE INDEX IF NOT EXISTS locations_vfolder_idx ON email_locations (vfolder, email_id) WHERE hidden = 0;
CREATE INDEX IF NOT EXISTS locations_email_idx ON email_locations (email_id);
CREATE INDEX IF NOT EXISTS locations_remote_idx ON email_locations (account_id, folder, uid);

CREATE TABLE IF NOT EXISTS folders (path TEXT PRIMARY KEY, created_at INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS imap_folders (name TEXT PRIMARY KEY);
CREATE TABLE IF NOT EXISTS folder_moves (src TEXT PRIMARY KEY, dst TEXT NOT NULL, created_at INTEGER NOT NULL);

CREATE TABLE IF NOT EXISTS jobs (
  id               INTEGER PRIMARY KEY,
  type             TEXT NOT NULL,
  params           TEXT NOT NULL DEFAULT '{}',
  status           TEXT NOT NULL DEFAULT 'queued',
  progress         INTEGER NOT NULL DEFAULT 0,
  total            INTEGER,
  message          TEXT,
  result           TEXT,
  log              TEXT NOT NULL DEFAULT '',
  cancel_requested INTEGER NOT NULL DEFAULT 0,
  created_at       INTEGER NOT NULL,
  started_at       INTEGER,
  finished_at      INTEGER
);
CREATE INDEX IF NOT EXISTS jobs_status_idx ON jobs (status, id);

CREATE TABLE IF NOT EXISTS stripped_messages (
 email_id bigint REFERENCES emails(id) ON DELETE CASCADE, original_sha text PRIMARY KEY);

CREATE INDEX IF NOT EXISTS stripped_email ON stripped_messages(email_id);
CREATE TABLE IF NOT EXISTS restore_plan(
 job_id bigint REFERENCES jobs(id) ON DELETE CASCADE,
 mid bigint NOT NULL, sha text NOT NULL, destination text NOT NULL, identity_key text NOT NULL,
 done integer NOT NULL DEFAULT 0, PRIMARY KEY(job_id,destination,mid));
CREATE TABLE IF NOT EXISTS sync_members (
  job_id INTEGER NOT NULL REFERENCES jobs(id) ON DELETE CASCADE,
  email_id INTEGER NOT NULL REFERENCES emails(id) ON DELETE CASCADE,
  matched INTEGER NOT NULL DEFAULT 0,
  PRIMARY KEY(job_id,email_id)
) WITHOUT ROWID;
CREATE INDEX IF NOT EXISTS sync_members_email ON sync_members(email_id);

CREATE TABLE IF NOT EXISTS filters (
  id              INTEGER PRIMARY KEY,
  name            TEXT NOT NULL,
  position        INTEGER NOT NULL DEFAULT 0,
  enabled         INTEGER NOT NULL DEFAULT 1,
  criteria        TEXT NOT NULL DEFAULT '{}',
  actions         TEXT NOT NULL DEFAULT '[]',
  matched_total   INTEGER NOT NULL DEFAULT 0,
  last_matched_at INTEGER,
  created_at      INTEGER NOT NULL
);
)SQL";

void init_schema() {
    exec(SCHEMA);
    for (const char* column: {"starttls INTEGER NOT NULL DEFAULT 0","cert_path TEXT NOT NULL DEFAULT ''",
                              "sync_minutes INTEGER NOT NULL DEFAULT 0","sync_range TEXT NOT NULL DEFAULT 'last'",
                              "retention_mode TEXT NOT NULL DEFAULT 'trash'",
                              "retention_days INTEGER NOT NULL DEFAULT 0","retention_scope TEXT NOT NULL DEFAULT 'automatic'",
                              "takeout_at INTEGER","sync_cursor INTEGER","auto_filters INTEGER NOT NULL DEFAULT 0","next_check INTEGER NOT NULL DEFAULT 0"}) {
        std::string definition(column);
        if (!scalar("SELECT count(*) FROM pragma_table_info('accounts') WHERE name=?",definition.substr(0,definition.find(' '))))
            exec("ALTER TABLE accounts ADD COLUMN "+definition);
    }
    if (meta_get("boolean_filters").empty()) {
        exec("UPDATE filters SET criteria=json_set(criteria,'$.legacy_search',1) WHERE json_valid(criteria)");
        meta_set("boolean_filters","1");
    }
    if (meta_get("schema_version").empty()) meta_set("schema_version", "1");
}

}  // namespace db

// conversione minuscole Unicode (Windows)
#ifdef _WIN32
#include <windows.h>
#endif
#include "util.h"
std::string lower_unicode(const char* p, int n) {
    std::wstring w = util::widen(std::string_view(p, size_t(n)));
#ifdef _WIN32
    if (!w.empty()) CharLowerBuffW(w.data(), (DWORD)w.size());
#else
    for(auto& c:w) c=towlower(c);
#endif
    return util::narrow(w);
}
