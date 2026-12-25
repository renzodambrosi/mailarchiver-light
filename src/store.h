// Archiviazione dei messaggi e ricostruzione dell'originale.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "db.h"

namespace store {

struct Location {
    std::string vfolder;
    std::string source_type = "file";  // file | imap | export
    std::string source_path;
    std::optional<int64_t> account_id;
    std::string folder;
    std::optional<int64_t> uidvalidity, uid, internal_date;
    bool hidden = false;
};

struct Result {
    int64_t id = 0;
    bool is_new = false;
};

// Va chiamata dentro una transazione (db::Tx)
Result store_message(const std::string& raw, const std::vector<Location>& locs,
                     std::optional<int64_t> internal_date = {}, bool seen = false, bool flagged = false, int64_t replacing = 0);
void add_locations(int64_t email_id, const std::vector<Location>& locs);
std::string moved_folder(const std::string& vfolder);
std::string norm_folder(const std::string& path);   // lancia std::invalid_argument se non valido

// Byte originali del messaggio (lancia se l'email non esiste o è nel cestino locale)
std::string load_raw(int64_t email_id, bool body_only = false);
// true se l'originale si ricostruisce esattamente (hash identico)
bool verify_email(int64_t email_id);
// Sostituisce una copia Takeout con i byte esatti del server, solo se non c'è altra differenza.
// Con save=false controlla soltanto, senza modificare l'archivio
bool adopt_original(int64_t email_id, const std::string& raw, bool save = true);

// Testo per la ricerca libera dell'email (oggetto, indirizzi, nomi allegati) -> colonna hdr di body_fts
std::string fts_query(const std::string& user_query);   // sintassi "parole", "frase", -escludi, or -> FTS5

}  // namespace store
