// Ricerca: libera + avanzata (AND/OR per campo), date, allegati, cartella, cestino.
#pragma once
#include <vector>

#include "db.h"

namespace search {

void register_functions(sqlite3*);
struct Where {
    std::string sql;
    std::vector<json> args;  // valori da legare in ordine
};

Where build_where(const json& params);
int64_t count(const json& params);
json search(const json& params, bool with_count = true);
std::vector<int64_t> resolve_ids(const json& params, int64_t limit = 2000000);
// Destinazione comune di email_ids o search (come nelle API del progetto originale)
std::vector<int64_t> resolve_target_ids(const json& params);

}  // namespace search
