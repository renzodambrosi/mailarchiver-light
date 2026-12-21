// Operazioni sull'archivio: cartelle, eliminazione locale, esportazioni, compattazione.
#pragma once
#include <vector>

#include "jobs.h"

namespace archive {

void stage_restore(const std::string&);
void apply_restore();
void init_empty_index();
int64_t backup_request(bool,const std::string&,const std::string&,bool,bool);
void unlock(const std::string&);
std::pair<json,std::string> integrity_job(jobs::Ctx&);
int64_t empty_count();
int64_t office_count();
json ocr_parts(int page,const std::string& type,bool office);
json empty_parts(int page, const std::string& type);

bool normalize_format(std::string& fmt);

std::pair<int64_t, int64_t> purge_emails(const std::vector<int64_t>& ids);   // (email, byte liberati) - dentro Tx
std::pair<int64_t, int64_t> delete_emails(const std::vector<int64_t>& ids);  // idem

std::pair<json, std::string> archive_delete_job(jobs::Ctx& ctx);
std::pair<json, std::string> assign_folder_job(jobs::Ctx& ctx);
std::pair<json, std::string> move_folder_job(jobs::Ctx& ctx);
std::pair<json, std::string> export_selection_job(jobs::Ctx& ctx);
std::pair<json, std::string> backup_job(jobs::Ctx& ctx);
std::pair<json, std::string> vacuum_job(jobs::Ctx& ctx);
std::pair<json, std::string> reindex_job(jobs::Ctx& ctx);

std::string safe_name(const std::string& s, size_t maxlen = 90);

}  // namespace archive
