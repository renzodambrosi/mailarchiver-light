#pragma once
#include "db.h"

namespace addresses {
void start();
void add(int64_t id,const std::string& from,const std::string& to,
         const std::string& cc,const std::string& bcc);
json list(bool recipients,const std::string& query,int page);
}
