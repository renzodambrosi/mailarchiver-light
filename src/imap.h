// Client IMAP (TLS di Windows tramite libcurl/Schannel) e sincronizzazione degli account.
#pragma once
#include <string>
#include <vector>

#include "jobs.h"

namespace imap {

struct Account {
    int64_t id = 0;
    std::string name, provider, host, username, auth_type, password, folders_exclude;
    int port = 993;
    bool use_ssl = true, tls_verify = true;
    json oauth;  // token OAuth2 (Microsoft)
};

Account load_account(int64_t id);
std::vector<std::string> test_account(const Account& a);   // elenco cartelle o eccezione
std::pair<json, std::string> sync_job(jobs::Ctx& ctx);
std::pair<json, std::string> delete_job(jobs::Ctx& ctx);   // cancellazione dal server delle email archiviate

// OAuth2 Microsoft (device code): avvio e controllo
json ms_device_start(int64_t account_id);
json ms_device_poll(int64_t account_id, const std::string& device_code);

void global_init();
std::string utf7_decode(const std::string& s);

}  // namespace imap
