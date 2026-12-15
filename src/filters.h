// Filtri: regole create da una ricerca, applicate in ordine alle email nuove; ognuno ha una coda di azioni.
#pragma once
#include "jobs.h"

namespace filters {

json validate_actions(const json& actions);   // lancia std::runtime_error con un messaggio comprensibile
bool is_terminal(const json& action);
json clean_criteria(const json& c);
json list(bool en = false);                                   // {filters:[...], pending}
std::pair<json, std::string> filter_run_job(jobs::Ctx& ctx);
json preview_batch(int64_t job,bool en);
void queue_automatic(int64_t job,json params,const json& result,const std::string& message);
bool confirm_batch(int64_t job, bool apply, const std::string& token);
std::pair<json,std::string> run_batch_filters(jobs::Ctx& ctx);
void start_loop();                             // thread che valuta le email nuove

}  // namespace filters
