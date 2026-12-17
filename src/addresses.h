#pragma once
#include "db.h"

namespace addresses {
// Persistent roles: sender/recipient mailboxes 0/1, exact domains 2/3.
constexpr int role_id(bool recipients,bool domains) {
    return int(recipients)+(domains ? 2 : 0);
}
// Combined mailbox and domain roles deduplicate across all four headers.
constexpr int combined_role(bool domains) { return domains ? 5 : 4; }
void start();
void add(int64_t id,const std::string& from,const std::string& to,
         const std::string& cc,const std::string& bcc);
struct Directory {
    int role;
    std::string query;
    bool alphabetical, descending, domains;
    std::string domain;
    json list(int page) const;
    db::Stmt rows(int limit,int64_t offset) const;
};
}
