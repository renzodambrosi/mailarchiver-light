#pragma once
#include "jobs.h"

namespace importer {
std::pair<json, std::string> existing_takeout(jobs::Ctx& ctx);
// lavoro "import_path": params {path, vfolder, explicit_vfolder}
std::pair<json, std::string> run_import_job(jobs::Ctx& ctx);
}
