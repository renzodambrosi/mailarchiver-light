// SQLite: una connessione per thread (WAL), istruzioni preparate, transazioni.
#pragma once
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "nlohmann/json.hpp"
#include "sqlite3.h"

using json = nlohmann::json;

// Nei campi degli oggetti null vale "non indicato": si tolgono, così j.value("campo", predefinito) usa il
// predefinito invece di fallire con "type must be boolean, but is null" (l'interfaccia manda null per i campi vuoti).
inline void json_strip_nulls(json& j) {
    if (j.is_object()) {
        for (auto it = j.begin(); it != j.end();) {
            if (it->is_null()) it = j.erase(it);
            else { json_strip_nulls(*it); ++it; }
        }
    } else if (j.is_array()) {
        for (auto& x : j) json_strip_nulls(x);
    }
}

namespace db {

struct Error : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct Null {};

class Stmt {
public:
    Stmt(sqlite3* c, std::string_view sql);
    ~Stmt();
    Stmt(const Stmt&) = delete;
    Stmt& operator=(const Stmt&) = delete;
    Stmt(Stmt&& o) noexcept : c_(o.c_), s_(o.s_), idx_(o.idx_) { o.s_ = nullptr; }

    Stmt& bind(int64_t v);
    Stmt& bind(int v) { return bind(int64_t(v)); }
    Stmt& bind(bool v) { return bind(int64_t(v ? 1 : 0)); }
    Stmt& bind(double v);
    Stmt& bind(const std::string& v);
    Stmt& bind(std::string_view v);
    Stmt& bind(const char* v) { return bind(std::string_view(v)); }
    Stmt& bind(Null);
    Stmt& bind_blob(std::string_view v);
    template <class T>
    Stmt& bind(const std::optional<T>& v) { return v ? bind(*v) : bind(Null{}); }
    Stmt& bind_json(const json& j);  // valore JSON -> tipo SQLite corrispondente

    template <class... A>
    Stmt& args(A&&... a) { (bind(std::forward<A>(a)), ...); return *this; }

    bool step();          // true se c'è una riga
    void exec();          // esegue fino alla fine
    void reset();

    int64_t i64(int col) const;
    double dbl(int col) const;
    std::string str(int col) const;
    std::string blob(int col) const;
    bool null(int col) const;
    int cols() const;
    std::string colname(int col) const;
    json row_json() const;  // riga come oggetto JSON (nomi colonna)

private:
    sqlite3* c_;
    sqlite3_stmt* s_ = nullptr;
    int idx_ = 0;
};

sqlite3* conn();                 // connessione del thread corrente
void open(const std::string& path_u8);
void init_schema();
int64_t last_id();
int changes();
void exec(std::string_view sql);

// Comodità
template <class... A>
Stmt q(std::string_view sql, A&&... a) {
    Stmt s(conn(), sql);
    s.args(std::forward<A>(a)...);
    return s;
}
template <class... A>
void run(std::string_view sql, A&&... a) { q(sql, std::forward<A>(a)...).exec(); }
template <class... A>
int64_t scalar(std::string_view sql, A&&... a) {
    auto s = q(sql, std::forward<A>(a)...);
    return s.step() && !s.null(0) ? s.i64(0) : 0;
}
template <class... A>
json rows(std::string_view sql, A&&... a) {
    auto s = q(sql, std::forward<A>(a)...);
    json out = json::array();
    while (s.step()) out.push_back(s.row_json());
    return out;
}
template <class... A>
json row(std::string_view sql, A&&... a) {
    auto s = q(sql, std::forward<A>(a)...);
    return s.step() ? s.row_json() : json();
}

// Transazione con BEGIN IMMEDIATE (un solo scrittore alla volta): rollback se non si chiama commit()
class Tx {
public:
    Tx();
    ~Tx();
    void commit();
private:
    bool done_ = false;
};

std::string meta_get(const std::string& key, const std::string& def = "");
void meta_set(const std::string& key, const std::string& value);

}  // namespace db
