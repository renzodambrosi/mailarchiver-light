#pragma once
#include "db.h"

namespace addresses {
void start();
void add(int64_t id,const std::string& from,const std::string& to,
         const std::string& cc,const std::string& bcc);
struct Directory {
    bool recipients;
    std::string query;
    bool alphabetical, descending;
    json list(int page) const;
    db::Stmt rows(int limit,int64_t offset) const;
};
}
