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
    bool use_ssl = true, tls_verify = true, starttls = false;
    std::string cert_path;
    json oauth;  // token OAuth2 (Microsoft)
};

json discover_domain(const std::string& domain);
json discover(const std::string& host);
Account load_account(int64_t id);
std::vector<std::string> test_account(const Account& a);   // elenco cartelle o eccezione
std::pair<json, std::string> restore_job(jobs::Ctx& ctx);
std::pair<json, std::string> sync_job(jobs::Ctx& ctx);
std::pair<json, std::string> delete_job(jobs::Ctx& ctx);   // cancellazione dal server delle email archiviate

// OAuth2 Microsoft (device code): avvio e controllo
json ms_device_start(int64_t account_id);
json ms_device_poll(int64_t account_id, const std::string& device_code);

// OAuth2 Microsoft con il browser (authorization code + PKCE, come Thunderbird)
json ms_browser_start(int64_t account_id, const std::string& login_hint);  // {auth_url, state, redirect_uri}
json ms_browser_status(const std::string& state);                           // {status, error}
int64_t ms_browser_finish(const std::string& state, const std::string& code, const std::string& error);  // salva i token
// Da un indirizzo di ritorno incollato: (state, code, errore)
void parse_redirect_url(const std::string& url, std::string& state, std::string& code, std::string& error);

void global_init();
std::string utf7_decode(const std::string& s);

}  // namespace imap
