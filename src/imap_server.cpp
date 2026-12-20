#ifndef _WIN32
#include <unistd.h>
#include <sys/socket.h>
#include <netdb.h>
using SOCKET=int;
constexpr int INVALID_SOCKET=-1;
static void closesocket(int fd){shutdown(fd,SHUT_RDWR);close(fd);}
#endif
#include "platform.h"
#include "imap_server.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#endif

#include <atomic>
#include <memory>
#include <openssl/ssl.h>
#include "jobs.h"
#include <chrono>
#include <mutex>
#include <optional>
#include <set>
#include <thread>
#include <vector>

#include "config.h"
#include "db.h"
#include "imap.h"
#include "log.h"
#include "store.h"
#include "util.h"

namespace imap_server {

namespace {

const size_t MAX_LINE = 65536;
const int UIDVALIDITY = 1;

std::atomic<bool> g_running{false};
SOCKET g_listen = INVALID_SOCKET, g_secure=INVALID_SOCKET;
std::mutex g_mu;

struct ProtocolError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// ---------------------------------------------------------------- socket
using TLSContext=std::unique_ptr<SSL_CTX,decltype(&SSL_CTX_free)>;
TLSContext make_context() {
    TLSContext ctx(SSL_CTX_new(TLS_server_method()),SSL_CTX_free);
    if(ctx) SSL_CTX_set_default_passwd_cb(ctx.get(),[](char*,int,int,void*)->int{return 0;});
    if(!ctx || !SSL_CTX_set_min_proto_version(ctx.get(),TLS1_2_VERSION) ||
       SSL_CTX_use_certificate_chain_file(ctx.get(),util::path_u8(settings.tls_cert).c_str())!=1 ||
       SSL_CTX_use_PrivateKey_file(ctx.get(),util::path_u8(settings.tls_key).c_str(),SSL_FILETYPE_PEM)!=1 ||
       SSL_CTX_check_private_key(ctx.get())!=1)
        throw std::runtime_error("IMAP STARTTLS: invalid PEM certificate or private key");
    return ctx;
}
bool requires_tls(){return !settings.tls_cert.empty() || !settings.tls_key.empty();}

class Sock {
    std::unique_ptr<SSL,decltype(&SSL_free)> tls_{nullptr,SSL_free};
public:
    explicit Sock(SOCKET s) : s_(s) {
#ifdef _WIN32
        DWORD tmo = 1800 * 1000;  // 30 minuti di inattività
#else
        timeval tmo{1800,0};
#endif
        setsockopt(s_, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tmo), sizeof tmo);
    }
    ~Sock() { tls_.reset(); closesocket(s_); }
    bool encrypted() const { return bool(tls_); }
    void upgrade(const std::string& tag) {
        if(pos_!=buf_.size()) throw std::runtime_error("IMAP: unexpected data before TLS");
        auto ctx=make_context();
        std::unique_ptr<SSL,decltype(&SSL_free)> session(SSL_new(ctx.get()),SSL_free);
        if(!session || SSL_set_fd(session.get(),int(s_))!=1) throw std::runtime_error("TLS setup failed");
        if(!tag.empty())send(tag+" OK Begin TLS negotiation");
        if(SSL_accept(session.get())!=1) throw std::runtime_error("TLS handshake failed");
        tls_=std::move(session);
    }
    void send(const std::string& line) {
        std::string d = line + "\r\n";
        size_t off = 0;
        while (off < d.size()) {
            int n = tls_ ? SSL_write(tls_.get(),d.data()+off,int(std::min<size_t>(d.size()-off,1<<20))) : ::send(s_, d.data() + off, int(std::min<size_t>(d.size() - off, 1 << 20)), 0);
            if (n <= 0) throw std::runtime_error("connessione chiusa");
            off += size_t(n);
        }
    }
    // ritorna false a connessione chiusa
    bool readline(std::string& out) {
        while (true) {
            size_t p = buf_.find('\n', pos_);
            if (p != std::string::npos) {
                out = buf_.substr(pos_, p - pos_);
                if (!out.empty() && out.back() == '\r') out.pop_back();
                pos_ = p + 1;
                compact();
                return true;
            }
            if (buf_.size() - pos_ > MAX_LINE) throw ProtocolError("riga troppo lunga");
            if (!fill()) return false;
        }
    }
    bool readn(size_t n, std::string& out) {
        while (buf_.size() - pos_ < n)
            if (!fill()) return false;
        out = buf_.substr(pos_, n);
        pos_ += n;
        compact();
        return true;
    }

private:
    SOCKET s_;
    std::string buf_;
    size_t pos_ = 0;
    void compact() {
        if (pos_ > (1 << 20)) { buf_.erase(0, pos_); pos_ = 0; }
    }
    bool fill() {
        char tmp[65536];
        int n = tls_ ? SSL_read(tls_.get(),tmp,sizeof tmp) : recv(s_, tmp, sizeof tmp, 0);
        if (n <= 0) return false;
        buf_.append(tmp, size_t(n));
        return true;
    }
};

// ---------------------------------------------------------------- token
struct Tok {
    enum T { Atom, Str, Lit, List } t = Atom;
    std::string s;
    std::vector<Tok> list;
    std::string upper() const { std::string u = s; for (auto& c : u) c = char(toupper((unsigned char)c)); return u; }
};

// pezzi: testo della riga e letterali alternati (is_lit indica quali sono letterali)
std::vector<Tok> tokenize(const std::vector<std::pair<bool, std::string>>& pieces) {
    std::vector<std::vector<Tok>> stack(1);
    for (auto& [lit, text] : pieces) {
        if (lit) {
            Tok t;
            t.t = Tok::Lit;
            t.s = text;
            stack.back().push_back(std::move(t));
            continue;
        }
        size_t i = 0;
        while (i < text.size()) {
            char c = text[i];
            if (c == ' ' || c == '\t') { i++; continue; }
            if (c == '(') { stack.emplace_back(); i++; continue; }
            if (c == ')') {
                if (stack.size() == 1) throw ProtocolError("parentesi non bilanciate");
                Tok t;
                t.t = Tok::List;
                t.list = std::move(stack.back());
                stack.pop_back();
                stack.back().push_back(std::move(t));
                i++;
                continue;
            }
            Tok t;
            if (c == '"') {
                t.t = Tok::Str;
                i++;
                while (i < text.size() && text[i] != '"') {
                    if (text[i] == '\\' && i + 1 < text.size()) i++;
                    t.s += text[i++];
                }
                i++;
            } else {
                size_t st = i;
                int br = 0;
                while (i < text.size()) {
                    char d = text[i];
                    if (d == '[') br++;
                    else if (d == ']') br--;
                    else if (!br && (d == ' ' || d == '(' || d == ')' || d == '"')) break;
                    i++;
                }
                t.s = text.substr(st, i - st);
            }
            stack.back().push_back(std::move(t));
        }
    }
    if (stack.size() != 1) throw ProtocolError("parentesi non bilanciate");
    return stack[0];
}

std::string astr(const Tok& t) {
    if (t.t == Tok::List) throw ProtocolError("attesa una stringa");
    return t.s;
}

std::string quote(const std::string& s) {
    std::string r = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') r += '\\';
        r += c;
    }
    return r + "\"";
}

std::string norm_mailbox(const std::string& raw) {
    std::string n = imap::utf7_decode(raw);
    while (!n.empty() && n.front() == '/') n.erase(0, 1);
    while (!n.empty() && n.back() == '/') n.pop_back();
    return util::iequals(n, "INBOX") ? "INBOX" : n;
}

// * = qualsiasi cosa, % = qualsiasi cosa tranne "/"
bool wildmatch(const char* p, const char* s, bool icase) {
    for (; *p; p++) {
        if (*p == '*' || *p == '%') {
            bool any = *p == '*';
            for (const char* q = s;; q++) {
                if (wildmatch(p + 1, q, icase)) return true;
                if (!*q || (!any && *q == '/')) return false;
            }
        }
        if (!*s) return false;
        char a = *p, b = *s;
        if (icase) { a = char(tolower((unsigned char)a)); b = char(tolower((unsigned char)b)); }
        if (a != b) return false;
        s++;
    }
    return !*s;
}

std::vector<std::string> db_folders() {
    std::vector<std::string> out;
    auto s = db::q("SELECT name FROM imap_folders ORDER BY name");
    while (s.step()) out.push_back(s.str(0));
    return out;
}

bool exists(const std::string& name) {
    return name == "INBOX" || db::scalar("SELECT count(*) FROM imap_folders WHERE name=?", name) > 0;
}

int64_t uidnext() { return db::scalar("SELECT coalesce(max(id),0)+1 FROM email_locations"); }

bool parse_internal_date(const std::string& s, int64_t& out) {
    // "17-Jul-1996 02:44:25 -0700"
    std::string t = util::trim(s);
    size_t sp = t.find(' ');
    if (sp == std::string::npos) return false;
    return util::parse_rfc2822_date(util::replace_all(t.substr(0, sp), "-", " ") + t.substr(sp), out);
}

// ---------------------------------------------------------------- sessione
class Session {
public:
    explicit Session(SOCKET s, std::string peer) : sock_(s), peer_(std::move(peer)) {}

    void run(bool implicit) {
        if(implicit)sock_.upgrade("");
        sock_.send("* OK [CAPABILITY " + caps() + "] Mail Archiver IMAP (deposito) pronto");
        while (true) {
            std::vector<std::pair<bool, std::string>> pieces;
            try {
                if (!read_command(pieces)) return;
            } catch (const ProtocolError& e) {
                sock_.send(std::string("* BAD ") + e.what());
                return;
            }
            std::vector<Tok> toks;
            try {
                toks = tokenize(pieces);
            } catch (const ProtocolError& e) {
                sock_.send(std::string("* BAD ") + e.what());
                continue;
            }
            if (toks.size() < 2 || toks[0].t == Tok::List || toks[1].t == Tok::List) {
                sock_.send("* BAD comando non valido");
                continue;
            }
            std::string tag = toks[0].s, cmd = toks[1].upper();
            std::vector<Tok> args(toks.begin() + 2, toks.end());
            try {
                if (!dispatch(tag, cmd, args)) return;
            } catch (const ProtocolError& e) {
                sock_.send(tag + " BAD " + e.what());
            } catch (const std::exception& e) {
                if(cmd=="STARTTLS") return; // A failed TLS handshake must close the connection.
                LOG("IMAP deposito: errore nel comando " << cmd << ": " << e.what());
                sock_.send(tag + " NO errore interno: " + util::truncate_utf8(e.what(), 200));
            }
        }
    }

private:
    Sock sock_;
    std::string peer_;
    std::string state_ = "nonauth", selected_;

    std::string caps() const {
        std::string c = "IMAP4rev1 LITERAL+ IDLE NAMESPACE ID UIDPLUS UNSELECT ENABLE SPECIAL-USE CHILDREN";
        if (state_ == "nonauth") c += (requires_tls() && !sock_.encrypted()) ? " STARTTLS LOGINDISABLED" : " AUTH=PLAIN";
        return c;
    }

    bool read_command(std::vector<std::pair<bool, std::string>>& pieces) {
        size_t total = 0;
        const size_t max_append = 500u * 1024 * 1024;
        while (true) {
            std::string line;
            if (!sock_.readline(line)) return false;
            // letterale {n} o {n+} alla fine della riga
            if (!line.empty() && line.back() == '}') {
                size_t b = line.rfind('{');
                if (b != std::string::npos) {
                    std::string num = line.substr(b + 1, line.size() - b - 2);
                    bool plus = !num.empty() && num.back() == '+';
                    if (plus) num.pop_back();
                    if (!num.empty() && num.find_first_not_of("0123456789") == std::string::npos) {
                        size_t n = size_t(std::stoull(num));
                        total += n;
                        if (total > max_append) throw ProtocolError("messaggio troppo grande");
                        pieces.push_back({false, line.substr(0, b)});
                        if (!plus) sock_.send("+ pronto");
                        std::string data;
                        if (!sock_.readn(n, data)) return false;
                        pieces.push_back({true, std::move(data)});
                        continue;
                    }
                }
            }
            pieces.push_back({false, line});
            return true;
        }
    }

    bool ok(const std::string& tag, const std::string& text) {
        sock_.send(tag + " OK " + text);
        return true;
    }

    bool dispatch(const std::string& tag, const std::string& cmd, const std::vector<Tok>& args) {
        if (cmd == "CAPABILITY") { sock_.send("* CAPABILITY " + caps()); return ok(tag, "CAPABILITY completato"); }
        if (cmd == "NOOP" || cmd == "CHECK") return ok(tag, cmd + " completato");
        if (cmd == "LOGOUT") {
            sock_.send("* BYE arrivederci");
            ok(tag, "LOGOUT completato");
            return false;
        }
        if (cmd == "ID") { sock_.send("* ID (\"name\" \"mailarchiver\")"); return ok(tag, "ID completato"); }
        if (cmd == "STARTTLS") {
            if(state_!="nonauth" || !requires_tls() || sock_.encrypted() || !args.empty())
                sock_.send(tag+" BAD STARTTLS unavailable");
            else sock_.upgrade(tag);
            return true;
        }
        if(requires_tls() && !sock_.encrypted() && (cmd=="LOGIN" || cmd=="AUTHENTICATE")) {
            sock_.send(tag+" NO [PRIVACYREQUIRED] STARTTLS required");
            return true;
        }
        if (state_ == "nonauth") {
            if (cmd == "LOGIN") {
                if (args.size() < 2) throw ProtocolError("LOGIN richiede utente e password");
                return login(tag, astr(args[0]), astr(args[1]));
            }
            if (cmd == "AUTHENTICATE") {
                if (args.empty() || args[0].upper() != "PLAIN") { sock_.send(tag + " NO meccanismo non supportato"); return true; }
                std::string resp;
                if (args.size() > 1) resp = astr(args[1]);
                else {
                    sock_.send("+ ");
                    if (!sock_.readline(resp)) return false;
                }
                std::string d = util::b64_decode(util::trim(resp));
                size_t a = d.find('\0'), b = a == std::string::npos ? a : d.find('\0', a + 1);
                if (b == std::string::npos) { sock_.send(tag + " BAD credenziali non decodificabili"); return true; }
                return login(tag, d.substr(a + 1, b - a - 1), d.substr(b + 1));
            }
            sock_.send(tag + " NO autenticazione richiesta");
            return true;
        }
        if (cmd == "ENABLE") { sock_.send("* ENABLED"); return ok(tag, "ENABLE completato"); }
        if (cmd == "NAMESPACE") { sock_.send("* NAMESPACE ((\"\" \"/\")) NIL NIL"); return ok(tag, "NAMESPACE completato"); }
        if (cmd == "LIST" || cmd == "LSUB" || cmd == "XLIST") {
            if (args.size() < 2) throw ProtocolError("argomenti mancanti");
            std::string ref = args[0].t == Tok::List ? "" : astr(args[0]);
            std::string pattern = imap::utf7_decode(ref + astr(args.back()));
            if (pattern.empty()) {
                sock_.send("* " + cmd + " (\\Noselect) \"/\" \"\"");
                return ok(tag, cmd + " completato");
            }
            std::vector<std::string> names{"INBOX"};
            for (auto& n : db_folders()) names.push_back(n);
            std::set<std::string> parents;
            for (auto& n : names) if (n.find('/') != std::string::npos) parents.insert(n.substr(0, n.rfind('/')));
            for (auto& n : names) {
                if (!wildmatch(pattern.c_str(), n.c_str(), util::istarts(n, "INBOX"))) continue;
                sock_.send("* " + cmd + " (" + (parents.count(n) ? "\\HasChildren" : "\\HasNoChildren") + ") \"/\" " + quote(utf7_encode(n)));
            }
            return ok(tag, cmd + " completato");
        }
        if (cmd == "SUBSCRIBE" || cmd == "UNSUBSCRIBE") return ok(tag, cmd + " completato");
        if (cmd == "CREATE") {
            if (args.empty()) throw ProtocolError("nome mancante");
            std::string name = norm_mailbox(astr(args[0]));
            if (name == "INBOX" || name.empty()) { sock_.send(tag + " NO INBOX esiste già"); return true; }
            auto segs = util::split(name, '/');
            std::string acc;
            for (auto& sgm : segs) {
                acc += (acc.empty() ? "" : "/") + sgm;
                db::run("INSERT OR IGNORE INTO imap_folders(name) VALUES (?)", acc);
            }
            return ok(tag, "CREATE completato");
        }
        if (cmd == "DELETE") {
            if (args.empty()) throw ProtocolError("nome mancante");
            std::string name = norm_mailbox(astr(args[0]));
            if (name == "INBOX") { sock_.send(tag + " NO impossibile eliminare INBOX"); return true; }
            db::run("DELETE FROM imap_folders WHERE name=?1 OR substr(name,1,?2)=?3", name, int64_t(name.size() + 1), name + "/");
            return ok(tag, "DELETE completato (le email archiviate restano)");
        }
        if (cmd == "RENAME") {
            if (args.size() < 2) throw ProtocolError("argomenti mancanti");
            std::string o = norm_mailbox(astr(args[0])), n = norm_mailbox(astr(args[1]));
            if (o == "INBOX" || n == "INBOX") { sock_.send(tag + " NO operazione non consentita su INBOX"); return true; }
            db::run("UPDATE imap_folders SET name = ?4 || substr(name, ?5 + 1) WHERE name=?1 OR substr(name,1,?2)=?3", o,
                    int64_t(o.size() + 1), o + "/", n, int64_t(o.size()));
            return ok(tag, "RENAME completato");
        }
        if (cmd == "STATUS") {
            if (args.empty()) throw ProtocolError("nome mancante");
            std::string name = norm_mailbox(astr(args[0]));
            if (!exists(name)) { sock_.send(tag + " NO cartella inesistente"); return true; }
            std::string out;
            if (args.size() > 1 && args[1].t == Tok::List) {
                for (auto& it : args[1].list) {
                    std::string k = it.upper();
                    std::string v = k == "UIDNEXT" ? std::to_string(uidnext()) : k == "UIDVALIDITY" ? std::to_string(UIDVALIDITY)
                                  : (k == "MESSAGES" || k == "RECENT" || k == "UNSEEN") ? "0" : "";
                    if (!v.empty()) out += (out.empty() ? "" : " ") + k + " " + v;
                }
            }
            sock_.send("* STATUS " + quote(utf7_encode(name)) + " (" + out + ")");
            return ok(tag, "STATUS completato");
        }
        if (cmd == "SELECT" || cmd == "EXAMINE") {
            if (args.empty()) throw ProtocolError("nome mancante");
            std::string name = norm_mailbox(astr(args[0]));
            if (!exists(name)) {
                selected_.clear();
                state_ = "auth";
                sock_.send(tag + " NO cartella inesistente");
                return true;
            }
            selected_ = name;
            state_ = "selected";
            sock_.send("* FLAGS (\\Answered \\Flagged \\Deleted \\Seen \\Draft)");
            sock_.send("* OK [PERMANENTFLAGS (\\Seen \\Flagged)] flag");
            sock_.send("* 0 EXISTS");
            sock_.send("* 0 RECENT");
            sock_.send("* OK [UIDVALIDITY " + std::to_string(UIDVALIDITY) + "] UID validi");
            sock_.send("* OK [UIDNEXT " + std::to_string(uidnext()) + "] prossimo UID");
            return ok(tag, std::string("[") + (cmd == "EXAMINE" ? "READ-ONLY" : "READ-WRITE") + "] " + cmd + " completato");
        }
        if (cmd == "APPEND") return append(tag, args);
        if (cmd == "IDLE") {
            sock_.send("+ in attesa");
            std::string line;
            while (sock_.readline(line))
                if (util::iequals(util::trim(line), "DONE")) break;
            return ok(tag, "IDLE terminato");
        }
        if (state_ != "selected") { sock_.send(tag + " BAD nessuna cartella selezionata"); return true; }
        if (cmd == "CLOSE" || cmd == "UNSELECT") {
            selected_.clear();
            state_ = "auth";
            return ok(tag, cmd + " completato");
        }
        if (cmd == "EXPUNGE") return ok(tag, "EXPUNGE completato");
        if (cmd == "SEARCH" || (cmd == "UID" && !args.empty() && args[0].upper() == "SEARCH")) {
            sock_.send("* SEARCH");
            return ok(tag, "SEARCH completato");
        }
        if (cmd == "FETCH" || cmd == "STORE" || cmd == "UID") return ok(tag, cmd + " completato");  // cartella sempre vuota
        if (cmd == "COPY" || cmd == "MOVE") { sock_.send(tag + " NO nessun messaggio da copiare"); return true; }
        sock_.send(tag + " BAD comando sconosciuto");
        return true;
    }

    bool login(const std::string& tag, const std::string& u, const std::string& p) {
        std::string pw = password();
        if (pw.empty() || u != user() || p != pw) {
            std::this_thread::sleep_for(std::chrono::seconds(2));
            LOG("IMAP deposito: accesso rifiutato da " << peer_);
            sock_.send(tag + " NO [AUTHENTICATIONFAILED] credenziali non valide");
            return true;
        }
        state_ = "auth";
        return ok(tag, "[CAPABILITY " + caps() + "] accesso eseguito");
    }

    bool append(const std::string& tag, const std::vector<Tok>& args) {
        if (args.size() < 2) throw ProtocolError("APPEND richiede cartella e messaggio");
        std::string name = norm_mailbox(astr(args[0]));
        if (!exists(name)) { sock_.send(tag + " NO [TRYCREATE] cartella inesistente"); return true; }
        const Tok& data = args.back();
        if (data.t != Tok::Lit) throw ProtocolError("messaggio atteso come literal");
        bool seen = false, flagged = false;
        std::optional<int64_t> idate;
        for (size_t i = 1; i + 1 < args.size(); i++) {
            if (args[i].t == Tok::List) {
                for (auto& f : args[i].list) {
                    if (util::iequals(f.s, "\\Seen")) seen = true;
                    if (util::iequals(f.s, "\\Flagged")) flagged = true;
                }
            } else {
                int64_t t;
                if (parse_internal_date(args[i].s, t)) idate = t;
            }
        }
        store::Location loc;
        loc.vfolder = "IMAP/" + name;
        loc.source_type = "imap-in";
        loc.source_path = "client IMAP";
        loc.internal_date = idate;
        int64_t uid = 1;
        {
            db::Tx tx;
            auto r = store::store_message(data.s, {loc}, idate, seen, flagged);
            if(r.is_new) {
                db::run("UPDATE emails SET filters_applied=1 WHERE id=?",r.id);
                if(db::scalar("SELECT EXISTS(SELECT 1 FROM filters WHERE enabled=1 AND json_array_length(actions)>0)")) {
                    bool automatic=db::meta_get("deposit_auto","0")=="1";
                    auto job=db::scalar("SELECT coalesce(max(id),0) FROM jobs WHERE type='deposit' AND status=?",
                                        automatic?"collecting":"waiting");
                    if(!job) job=jobs::enqueue("deposit",json::object());
                    db::run("INSERT INTO sync_members(job_id,email_id) VALUES(?,?)",job,r.id);
                    db::run("UPDATE jobs SET status=?,result=json_object('new',(SELECT count(*) FROM sync_members WHERE job_id=?)),"
                            "message='IMAP APPEND',params=json_object('last_append',?) WHERE id=?",
                            automatic?"collecting":"waiting",job,util::now(),job);
                }
            }
            uid = db::scalar("SELECT max(id) FROM email_locations WHERE email_id=? AND source_type='imap-in'", r.id);
            tx.commit();
        }
        LOG("IMAP deposito: APPEND " << name << ": " << data.s.size() << " byte archiviati");
        return ok(tag, "[APPENDUID " + std::to_string(UIDVALIDITY) + " " + std::to_string(uid ? uid : 1) + "] APPEND completato: archiviato");
    }
};

// ---------------------------------------------------------------- avvio/arresto
bool bind_listener(int number, bool implicit) {
    if(requires_tls()) {
        try { make_context(); }
        catch(const std::exception& e){ LOG(e.what()); return false; }
    }
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE | AI_NUMERICHOST;
    std::string port = std::to_string(number);
    if (getaddrinfo(settings.imap_server_bind.c_str(), port.c_str(), &hints, &res) != 0 || !res) {
        LOG("IMAP deposito: indirizzo non valido " << settings.imap_server_bind);
        return false;
    }
    SOCKET s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
#ifdef _WIN32
    BOOL excl = TRUE;
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&excl), sizeof excl);
#else
    int reuse=1; setsockopt(s,SOL_SOCKET,SO_REUSEADDR,&reuse,sizeof reuse);
#endif
    bool okb = s != INVALID_SOCKET && bind(s, res->ai_addr, int(res->ai_addrlen)) == 0 && listen(s, 16) == 0;
    freeaddrinfo(res);
    if (!okb) {
        LOG("IMAP deposito: impossibile usare la porta " << port << " (già in uso?)");
        if (s != INVALID_SOCKET) closesocket(s);
        return false;
    }
    (implicit?g_secure:g_listen)=s;
    LOG("IMAP deposito in ascolto su " << settings.imap_server_bind << ":" << port);
    std::thread([s,implicit] {
        while (true) {
            sockaddr_storage addr{};
#ifdef _WIN32
            int alen = sizeof addr;
#else
            socklen_t alen=sizeof addr;
#endif
            SOCKET c = accept(s, reinterpret_cast<sockaddr*>(&addr), &alen);
            if (c == INVALID_SOCKET) break;  // socket chiuso: server spento
            char host[NI_MAXHOST] = "?";
            getnameinfo(reinterpret_cast<sockaddr*>(&addr), alen, host, sizeof host, nullptr, 0, NI_NUMERICHOST);
            std::string peer = host;
            std::thread([c, peer, implicit] {
                try {
                    Session(c, peer).run(implicit);
                } catch (const std::exception& e) {
                    LOG("IMAP deposito: sessione " << peer << ": " << e.what());
                }
            }).detach();
        }
    }).detach();
    return true;
}

void stop_listener();
bool start_listener(){
    if(settings.imaps_port && !requires_tls()){
        LOG("IMAPS requires certificate and key");
        return false;
    }
    if(!bind_listener(settings.imap_server_port,false))return false;
    if(settings.imaps_port && !bind_listener(settings.imaps_port,true)){
        stop_listener();
        return false;
    }
    g_running=true;
    return true;
}
void stop_listener() {
    if(g_secure!=INVALID_SOCKET){
        shutdown(g_secure,2);
        closesocket(g_secure);
        g_secure=INVALID_SOCKET;
    }
    if (g_listen != INVALID_SOCKET) {
        shutdown(g_listen,2);
        closesocket(g_listen);
        g_listen = INVALID_SOCKET;
    }
    if (g_running) LOG("IMAP deposito spento");
    g_running = false;
}

}  // namespace

std::string utf7_encode(const std::string& utf8) {
    std::wstring w = util::widen(utf8);
    std::string out, pending;
    auto flush = [&] {
        if (pending.empty()) return;
        std::string b = util::b64_encode(pending), o;
        for (char c : b) {
            if (c == '=' || c == '\r' || c == '\n') continue;
            o += c == '/' ? ',' : c;
        }
        out += "&" + o + "-";
        pending.clear();
    };
    for (wchar_t c : w) {
        if (c >= 0x20 && c <= 0x7e) {
            flush();
            out += c == L'&' ? std::string("&-") : std::string(1, char(c));
        } else {
            pending += char((c >> 8) & 0xff);
            pending += char(c & 0xff);
        }
    }
    flush();
    return out;
}

bool is_enabled() { return db::meta_get("imap_enabled", "false") == "true"; }

void set_enabled(bool on) { db::meta_set("imap_enabled", on ? "true" : "false"); }

bool is_running() { return g_running; }

std::string user() { return settings.imap_server_user; }

std::string password() {
    if (!settings.imap_server_password.empty()) return settings.imap_server_password;
    std::string p = db::meta_get("imap_password");
    if (p.empty()) {
        unsigned char b[12];
#ifdef _WIN32
        BCryptGenRandom(nullptr, b, sizeof b, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
#else
        randombytes_buf(b,sizeof b);
#endif
        static const char* A = "abcdefghjkmnpqrstuvwxyz23456789";
        for (unsigned char x : b) p += A[x % 31];
        db::meta_set("imap_password", p);
    }
    return p;
}

void start_supervisor() {
    std::thread([] {
        while (true) {
            try {
                bool want = is_enabled();
                std::lock_guard<std::mutex> g(g_mu);
                if (want && !g_running) {
                    password();  // la genera se manca
                    if (!start_listener()) std::this_thread::sleep_for(std::chrono::seconds(30));
                } else if (!want && g_running) {
                    stop_listener();
                }
            } catch (const std::exception& e) {
                LOG("IMAP deposito: " << e.what());
            }
            std::this_thread::sleep_for(std::chrono::seconds(2));
        }
    }).detach();
}

}  // namespace imap_server
