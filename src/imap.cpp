#include "platform.h"
#include "imap.h"

#ifdef _WIN32
#include <winsock2.h>
#include <windows.h>
#include <bcrypt.h>
#endif

#include <algorithm>
#include <chrono>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#include <curl/curl.h>

#include "config.h"
#include "db.h"
#include "log.h"
#include "store.h"
#include "util.h"
#include "archive.h"
#include "mime.h"
#include "search.h"

std::string lower_unicode(const char*, int);

#include "imap_server.h"
#include <mutex>
namespace imap {

void global_init() { curl_global_init(CURL_GLOBAL_ALL); }

// ---------------------------------------------------------------- UTF-7 modificato (RFC 3501)
std::string utf7_decode(const std::string& s) {
    std::wstring out;
    size_t i = 0;
    while (i < s.size()) {
        if (s[i] != '&') { out += wchar_t((unsigned char)s[i]); i++; continue; }
        size_t e = s.find('-', i + 1);
        if (e == std::string::npos) { out += util::widen(s.substr(i)); break; }
        if (e == i + 1) { out += L'&'; i = e + 1; continue; }
        std::string b = util::replace_all(s.substr(i + 1, e - i - 1), ",", "/");
        std::string bytes = util::b64_decode(b);
        for (size_t k = 0; k + 1 < bytes.size(); k += 2) out += wchar_t((unsigned char)bytes[k] << 8 | (unsigned char)bytes[k + 1]);
        i = e + 1;
    }
    return util::narrow(out);
}

namespace {

std::string quote(const std::string& s) {
    std::string r = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') r += '\\';
        r += c;
    }
    return r + "\"";
}

// ---------------------------------------------------------------- connessione
class Conn {
public:
    ~Conn() { close(); }

    void connect(const Account& a, bool probe=false, bool upgrade=false) {
        timeout_=probe?5:300;
        if (upgrade) {
            if (pos_!=buf_.size()) throw std::runtime_error("risposta STARTTLS non valida");
            plain_=c_;
            borrowed_=sock_;
        }
        c_ = curl_easy_init();
        if (!c_) throw std::runtime_error("curl non disponibile");
        bool tls=a.use_ssl || upgrade;
        std::string url=std::string(tls?"https://":"http://")+a.host+":"+std::to_string(a.port)+"/";
        if (upgrade) {
            // The plain easy handle owns this already connected socket. The
            // second handle negotiates TLS on it and must never reconnect.
            curl_easy_setopt(c_,CURLOPT_OPENSOCKETFUNCTION,+[](void* data,curlsocktype,struct curl_sockaddr*) -> curl_socket_t {
                auto conn=static_cast<Conn*>(data);
                auto fd=conn->borrowed_;
                conn->borrowed_=CURL_SOCKET_BAD;
                return fd;
            });
            curl_easy_setopt(c_,CURLOPT_OPENSOCKETDATA,this);
            curl_easy_setopt(c_,CURLOPT_SOCKOPTFUNCTION,+[](void*,curl_socket_t,curlsocktype){ return CURL_SOCKOPT_ALREADY_CONNECTED; });
            curl_easy_setopt(c_,CURLOPT_CLOSESOCKETFUNCTION,+[](void*,curl_socket_t){ return 0; });
        }
        if (tls && a.auth_type=="external" && !probe) {
            curl_easy_setopt(c_,CURLOPT_SSLCERTTYPE,"P12");
            curl_easy_setopt(c_,CURLOPT_SSLCERT,a.cert_path.c_str());
            curl_easy_setopt(c_,CURLOPT_KEYPASSWD,a.password.c_str());
        }
        curl_easy_setopt(c_, CURLOPT_URL, url.c_str());
        curl_easy_setopt(c_, CURLOPT_CONNECT_ONLY, 1L);
        curl_easy_setopt(c_, CURLOPT_SSL_ENABLE_ALPN, 0L);
        curl_easy_setopt(c_, CURLOPT_PROXY, "");
        curl_easy_setopt(c_, CURLOPT_NOSIGNAL,1L);
        curl_easy_setopt(c_, CURLOPT_CONNECTTIMEOUT, probe?5L:30L);
        curl_easy_setopt(c_, CURLOPT_SSL_OPTIONS, (long)CURLSSLOPT_REVOKE_BEST_EFFORT);
        if (!a.tls_verify) {
            curl_easy_setopt(c_, CURLOPT_SSL_VERIFYPEER, 0L);
            curl_easy_setopt(c_, CURLOPT_SSL_VERIFYHOST, 0L);
        }
        char err[CURL_ERROR_SIZE] = {0};
        curl_easy_setopt(c_, CURLOPT_ERRORBUFFER, err);
        CURLcode r = curl_easy_perform(c_);
        curl_easy_setopt(c_, CURLOPT_ERRORBUFFER, nullptr);
        if (r != CURLE_OK) throw std::runtime_error(std::string("connessione a ") + a.host + ": " + (err[0] ? err : curl_easy_strerror(r)));
        curl_easy_getinfo(c_, CURLINFO_ACTIVESOCKET, &sock_);
        if (sock_==CURL_SOCKET_BAD) throw std::runtime_error("errore di rete");
    }

    void close() {
        if (c_) { curl_easy_cleanup(c_); c_ = nullptr; }
        if (plain_) { curl_easy_cleanup(plain_); plain_=nullptr; }
    }

    void send(const std::string& data) {
        size_t off = 0;
        while (off < data.size()) {
            size_t n = 0;
            CURLcode r = curl_easy_send(c_, data.data() + off, data.size() - off, &n);
            if (r == CURLE_AGAIN) { wait(false); continue; }
            if (r != CURLE_OK) throw std::runtime_error(std::string("invio IMAP: ") + curl_easy_strerror(r));
            off += n;
        }
    }

    std::string readline() {
        while (true) {
            size_t p = buf_.find("\r\n", pos_);
            if (p != std::string::npos) {
                std::string line = buf_.substr(pos_, p - pos_);
                pos_ = p + 2;
                compact();
                return line;
            }
            fill();
        }
    }

    std::string readn(size_t n) {
        while (buf_.size() - pos_ < n) fill();
        std::string s = buf_.substr(pos_, n);
        pos_ += n;
        compact();
        return s;
    }

private:
    CURL* c_ = nullptr;
    CURL* plain_=nullptr;
    curl_socket_t borrowed_=CURL_SOCKET_BAD;
    long timeout_=300;
    curl_socket_t sock_ = CURL_SOCKET_BAD;
    std::string buf_;
    size_t pos_ = 0;

    void compact() {
        if (pos_ > (1 << 20)) { buf_.erase(0, pos_); pos_ = 0; }
    }
    void wait(bool for_read) {
        fd_set fs;
        FD_ZERO(&fs);
#ifndef _WIN32
        if (sock_>=FD_SETSIZE) throw std::runtime_error("errore di rete");
#endif
        FD_SET(sock_, &fs);
        timeval tv{timeout_, 0};
        int r = select(int(sock_)+1, for_read ? &fs : nullptr, for_read ? nullptr : &fs, nullptr, &tv);
        if (r == 0) throw std::runtime_error("tempo scaduto in attesa del server IMAP");
        if (r < 0) throw std::runtime_error("errore di rete");
    }
    void fill() {
        char tmp[65536];
        while (true) {
            size_t n = 0;
            CURLcode r = curl_easy_recv(c_, tmp, sizeof tmp, &n);
            if (r == CURLE_AGAIN) { wait(true); continue; }
            if (r != CURLE_OK) throw std::runtime_error(std::string("ricezione IMAP: ") + curl_easy_strerror(r));
            if (n == 0) throw std::runtime_error("connessione chiusa dal server");
            buf_.append(tmp, n);
            if (timeout_==5 && buf_.size()>262144) throw std::runtime_error("CAPABILITY IMAP");
            return;
        }
    }
};

// Risposta: testo con i letterali sostituiti da \x01N\x01 e letterali a parte
struct Resp {
    std::string text;
    std::vector<std::string> lits;
};

// ---------------------------------------------------------------- analisi delle liste IMAP
struct Tok {
    enum T { Atom, Str, List, Nil } t = Atom;
    std::string s;
    std::vector<Tok> list;
};

class Parser {
public:
    Parser(const Resp& r, size_t start = 0) : r_(r), i_(start) {}
    bool eof() { skip(); return i_ >= r_.text.size(); }
    Tok next() {
        skip();
        Tok t;
        const std::string& s = r_.text;
        if (i_ >= s.size()) return t;
        char c = s[i_];
        if (c == '(') {
            i_++;
            t.t = Tok::List;
            while (true) {
                skip();
                if (i_ >= s.size()) break;
                if (s[i_] == ')') { i_++; break; }
                t.list.push_back(next());
            }
            return t;
        }
        if (c == '"') {
            i_++;
            t.t = Tok::Str;
            while (i_ < s.size() && s[i_] != '"') {
                if (s[i_] == '\\' && i_ + 1 < s.size()) i_++;
                t.s += s[i_++];
            }
            i_++;
            return t;
        }
        if (c == '\x01') {
            size_t e = s.find('\x01', i_ + 1);
            size_t idx = (size_t)atoi(s.substr(i_ + 1, e - i_ - 1).c_str());
            i_ = e + 1;
            t.t = Tok::Str;
            if (idx < r_.lits.size()) t.s = r_.lits[idx];
            return t;
        }
        // atomo, eventualmente con [sezione] (BODY[] / BODY[HEADER])
        size_t st = i_;
        int br = 0;
        while (i_ < s.size()) {
            char d = s[i_];
            if (d == '[') br++;
            else if (d == ']') br--;
            else if (!br && (d == ' ' || d == '(' || d == ')')) break;
            i_++;
        }
        t.s = s.substr(st, i_ - st);
        if (util::iequals(t.s, "NIL")) t.t = Tok::Nil;
        return t;
    }

private:
    const Resp& r_;
    size_t i_;
    void skip() { while (i_ < r_.text.size() && r_.text[i_] == ' ') i_++; }
};

struct Folder {
    std::string raw, name, delim;
    std::set<std::string> flags;
};

struct FetchItem {
    int64_t uid = 0;
    std::vector<std::string> flags, labels;
    std::optional<int64_t> internal_date;
    std::string body;
    bool has_body = false;
    int64_t gm_msgid = 0;
};

bool parse_internaldate(const std::string& s, int64_t& out) {
    // "17-Jul-1996 02:44:25 -0700"
    std::string t = util::replace_all(s, "-", " ");
    // il segno del fuso è stato perso: lo si ricava dall'originale
    size_t sp = s.rfind(' ');
    if (sp == std::string::npos) return false;
    std::string tz = s.substr(sp + 1);
    std::string base = s.substr(0, sp);
    base = util::replace_all(base, "-", " ");
    return util::parse_rfc2822_date(base + " " + tz, out);
}

std::string imap_date(int64_t t) {
    static const char* M[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    time_t tt = (time_t)t;
    struct tm g;
    gmtime_s(&g, &tt);
    char b[32];
    snprintf(b, sizeof b, "%d-%s-%04d", g.tm_mday, M[g.tm_mon], g.tm_year + 1900);
    return b;
}

std::string random_token(size_t);
std::string sha256_raw(const std::string&);

std::string hmac256(const std::string& key,const std::string& text) {
    std::string out(32,0);
#ifdef _WIN32
    BCRYPT_ALG_HANDLE alg=nullptr;
    if (BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,BCRYPT_ALG_HANDLE_HMAC_FLAG)!=0)
        throw std::runtime_error("HMAC SHA-256");
    auto rc=BCryptHash(alg,(PUCHAR)key.data(),ULONG(key.size()),(PUCHAR)text.data(),ULONG(text.size()),(PUCHAR)out.data(),32);
    BCryptCloseAlgorithmProvider(alg,0);
    if (rc!=0) throw std::runtime_error("HMAC SHA-256");
#else
    crypto_auth_hmacsha256_state state;
    crypto_auth_hmacsha256_init(&state,(const unsigned char*)key.data(),key.size());
    crypto_auth_hmacsha256_update(&state,(const unsigned char*)text.data(),text.size());
    crypto_auth_hmacsha256_final(&state,(unsigned char*)out.data());
#endif
    return out;
}

std::string salted_password(const std::string& password,const std::string& salt,int iterations) {
#ifdef _WIN32
    std::string out(32,0);
    BCRYPT_ALG_HANDLE alg=nullptr;
    if (BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,BCRYPT_ALG_HANDLE_HMAC_FLAG)!=0)
        throw std::runtime_error("PBKDF2");
    auto rc=BCryptDeriveKeyPBKDF2(alg,(PUCHAR)password.data(),ULONG(password.size()),(PUCHAR)salt.data(),ULONG(salt.size()),
                                 iterations,(PUCHAR)out.data(),32,0);
    BCryptCloseAlgorithmProvider(alg,0);
    if (rc!=0) throw std::runtime_error("PBKDF2");
#else
    auto u=hmac256(password,salt+std::string("\0\0\0\1",4)),out=u;
    for (int i=1;i<iterations;i++) {
        u=hmac256(password,u);
        for (size_t j=0;j<out.size();j++) out[j]^=u[j];
    }
#endif
    return out;
}

// The server answered NO or BAD: often temporary, as with Gmail during long jobs.
struct Refused : std::runtime_error { using std::runtime_error::runtime_error; };

class Client {
public:
    explicit Client(Account a) : acc_(std::move(a)) {
        is_gmail_ = acc_.provider == "gmail" || util::iends(acc_.host, "gmail.com") || util::iends(acc_.host, "googlemail.com");
    }

    std::string hello(bool probe=false) {
        conn_.connect(acc_,probe);
        auto greeting=conn_.readline();
        if (!util::istarts(greeting,"* OK") && !util::istarts(greeting,"* PREAUTH"))
            throw std::runtime_error("risposta inattesa dal server");
        if (acc_.starttls) {
            if (!command("STARTTLS").ok) throw std::runtime_error("STARTTLS non disponibile");
            conn_.connect(acc_,probe,true);
        }
        return greeting;
    }

    void capabilities() {
        auto c=command("CAPABILITY");
        if (!c.ok) throw std::runtime_error("CAPABILITY IMAP");
        caps_.clear();
        for (auto& u:c.untagged)
            if (util::istarts(u.text,"* CAPABILITY "))
                for (auto& x:util::split(u.text.substr(12),' ')) if (!x.empty()) caps_.insert(util::lower(x));
    }

    json probe() {
        hello(true);
        capabilities();
        if (!has_cap("imap4rev1") && !has_cap("imap4rev2")) throw std::runtime_error("IMAP");
        if (!acc_.use_ssl && has_cap("starttls")) {
            if (!command("STARTTLS").ok) throw std::runtime_error("STARTTLS");
            conn_.connect(acc_,true,true);
            acc_.starttls=true;
            capabilities();
        }
        json auth=json::array();
        if (has_cap("auth=scram-sha-256")) auth.push_back("scram");
        if (has_cap("auth=external") && (acc_.use_ssl || acc_.starttls)) auth.push_back("external");
        if (!has_cap("logindisabled")) auth.push_back("password");
        if (has_cap("auth=xoauth2")) auth.push_back("oauth2_ms");
        return {{"host",acc_.host},{"port",acc_.port},{"security",acc_.use_ssl?"tls":acc_.starttls?"starttls":"none"},{"auth",auth}};
    }

    void scram() {
        auto fail=[](){throw std::runtime_error("SCRAM-SHA-256 non riuscito");};
        for (auto& s:{acc_.username,acc_.password})
            for (unsigned char ch:s) if (ch<32 || ch>126) throw std::runtime_error("SCRAM-SHA-256 richiede credenziali ASCII");
        auto tag="A"+std::to_string(++tag_);
        auto continuation=[&]() {
            auto line=conn_.readline();
            if (line.empty() || line[0]!='+' || line.size()>16384) fail();
            return util::b64_decode(util::trim(line.substr(1)));
        };
        auto nonce=random_token(24);
        auto user=util::replace_all(util::replace_all(acc_.username,"=","=3D"),",","=2C");
        auto first="n="+user+",r="+nonce;
        conn_.send(tag+" AUTHENTICATE SCRAM-SHA-256\r\n");
        continuation();
        conn_.send(util::b64_encode("n,,"+first)+"\r\n");
        auto server=continuation();
        auto fields=util::split(server,',');
        if (fields.size()<3 || fields[0].rfind("r="+nonce,0)!=0 || fields[0].size()<=2+nonce.size() ||
            fields[1].rfind("s=",0)!=0 || fields[2].rfind("i=",0)!=0) fail();
        auto salt=util::b64_decode(fields[1].substr(2));
        auto rounds=fields[2].substr(2);
        if (salt.empty() || rounds.empty() || rounds.size()>7 || rounds.find_first_not_of("0123456789")!=std::string::npos) fail();
        int n=std::stoi(rounds);
        if (n<4096 || n>1000000) fail();
        auto key=salted_password(acc_.password,salt,n);
        auto final="c=biws,"+fields[0];
        auto text=first+","+server+","+final;
        auto proof=hmac256(key,"Client Key");
        auto signature=hmac256(sha256_raw(proof),text);
        for (size_t j=0;j<proof.size();j++) proof[j]^=signature[j];
        conn_.send(util::b64_encode(final+",p="+util::b64_encode(proof))+"\r\n");
        auto verify=continuation();
        auto expected="v="+util::b64_encode(hmac256(hmac256(key,"Server Key"),text));
        if (verify.size()!=expected.size()) fail();
        volatile unsigned diff=0;
        for (size_t j=0;j<expected.size();j++) diff|=verify[j]^expected[j];
        if (diff) fail();
        conn_.send("\r\n");
        if (!util::istarts(conn_.readline(),tag+" OK")) fail();
    }

    void connect() {
        auto greeting=hello();
        if (acc_.auth_type=="external") {
            if (!util::istarts(greeting,"* PREAUTH")) {
                auto identity=util::b64_encode(acc_.username);
                if (!command("AUTHENTICATE EXTERNAL",{},&identity).ok) throw std::runtime_error("SASL EXTERNAL");
            }
        } else if (acc_.auth_type=="scram") {
            scram();
        } else if (acc_.auth_type == "oauth2_ms") {
            if (!acc_.use_ssl && !acc_.starttls) throw std::runtime_error("TLS obbligatorio");
            std::string token = access_token();
            std::string sasl = util::b64_encode("user=" + acc_.username + "\x01" + "auth=Bearer " + token + "\x01\x01");
            auto r = command("AUTHENTICATE XOAUTH2", {}, &sasl);
            if (!r.ok) throw std::runtime_error("accesso OAuth2 rifiutato: " + r.status);
        } else {
            auto r = command("LOGIN " + astring(acc_.username) + " " + astring(acc_.password));
            if (!r.ok) throw std::runtime_error("accesso rifiutato: " + r.status);
        }
        capabilities();
        authenticated_=true;
        since_=std::chrono::steady_clock::now();
    }

    std::chrono::steady_clock::duration age() const { return std::chrono::steady_clock::now()-since_; }

    bool has_cap(const std::string& c) const { return caps_.count(util::lower(c)) > 0; }

    // SELECT in lettura/scrittura
    int64_t select_rw(const std::string& raw) {
        auto r = command("SELECT " + quote(raw));
        if (!r.ok) throw Refused("selezione di " + raw + " fallita: " + r.status);
        selected_ = true;
        int64_t uv = 0;
        for (auto& u : r.untagged) {
            size_t p = u.text.find("[UIDVALIDITY ");
            if (p != std::string::npos) uv = atoll(u.text.c_str() + p + 13);
        }
        return uv;
    }

    // comando che deve riuscire
    void must(const std::string& cmd) {
        auto r = command(cmd);
        if (!r.ok) throw Refused(cmd.substr(0, cmd.find(' ', 4)) + " fallita: " + r.status);
    }

    void expunge_uids(const std::string& uidset) {
        must("UID STORE " + uidset + " +FLAGS.SILENT (\\Deleted)");
        if (has_cap("UIDPLUS")) must("UID EXPUNGE " + uidset);
        else must("EXPUNGE");
    }

    bool authenticated_=false;
    std::chrono::steady_clock::time_point since_{};
    ~Client() {
        if (!authenticated_) return;
        try { command("LOGOUT"); } catch (...) {}
    }

    std::vector<Folder> folders() {
        auto r = command("LIST \"\" \"*\"");
        if (!r.ok) throw std::runtime_error("LIST fallita: " + r.status);
        std::vector<Folder> out;
        for (auto& u : r.untagged) {
            if (u.text.rfind("* LIST ", 0) != 0) continue;
            Parser p(u, 7);
            Tok flags = p.next(), delim = p.next(), name = p.next();
            Folder f;
            for (auto& x : flags.list) f.flags.insert(util::lower(x.s));
            f.delim = delim.t == Tok::Nil ? "/" : delim.s;
            if (f.delim.empty()) f.delim = "/";
            f.raw = name.s;
            f.name = util::valid_utf8(f.raw) && f.raw.find('&') == std::string::npos ? f.raw : utf7_decode(f.raw);
            out.push_back(f);
        }
        return out;
    }

    int64_t select(const std::string& raw) {
        auto r = command("EXAMINE " + quote(raw));
        if (!r.ok) throw Refused("selezione di " + raw + " fallita: " + r.status);
        selected_ = true;
        int64_t uv = 0;
        for (auto& u : r.untagged) {
            size_t p = u.text.find("[UIDVALIDITY ");
            if (p != std::string::npos) uv = atoll(u.text.c_str() + p + 13);
        }
        return uv;
    }

    std::vector<int64_t> uid_search(const std::string& criteria) {
        auto r = command("UID SEARCH " + criteria);
        if (!r.ok) throw Refused("SEARCH fallita: " + r.status);
        std::vector<int64_t> out;
        for (auto& u : r.untagged) {
            if (u.text.rfind("* SEARCH", 0) != 0) continue;
            for (auto& x : util::split(u.text.substr(8), ' ')) if (!x.empty()) out.push_back(atoll(x.c_str()));
        }
        return out;
    }

    std::vector<FetchItem> fetch(const std::vector<int64_t>& uids, const std::string& items) {
        std::vector<FetchItem> out;
        if (uids.empty()) return out;
        std::string set;
        for (size_t i = 0; i < uids.size(); i++) { if (i) set += ','; set += std::to_string(uids[i]); }
        auto r = command("UID FETCH " + set + " " + items);
        if (!r.ok) throw Refused("FETCH fallita: " + r.status);
        for (auto& u : r.untagged) {
            size_t p = u.text.find(" FETCH (");
            if (u.text.rfind("* ", 0) != 0 || p == std::string::npos) continue;
            Parser ps(u, p + 7);
            Tok lst = ps.next();
            FetchItem it;
            for (size_t k = 0; k + 1 < lst.list.size(); k += 2) {
                std::string key = util::lower(lst.list[k].s);
                const Tok& v = lst.list[k + 1];
                if (key == "uid") it.uid = atoll(v.s.c_str());
                else if (key == "flags") for (auto& x : v.list) it.flags.push_back(x.s);
                else if (key == "x-gm-labels") for (auto& x : v.list) it.labels.push_back(utf7_decode(x.s));
                else if (key == "x-gm-msgid") it.gm_msgid = atoll(v.s.c_str());
                else if (key == "internaldate") { int64_t d; if (parse_internaldate(v.s, d)) it.internal_date = d; }
                else if (key.rfind("body[", 0) == 0 || key == "rfc822") { it.body = v.s; it.has_body = v.t != Tok::Nil; }
            }
            if (it.uid) out.push_back(std::move(it));
        }
        return out;
    }

    void append(const std::string& folder,const std::string& raw,bool seen,bool flagged,int64_t stamp) {
        for(unsigned char c:folder) if(c<32 || c==127)throw std::runtime_error("Invalid mailbox");
        std::string flags=seen?"\\Seen":"";
        if(flagged)flags+=seen?" \\Flagged":"\\Flagged";
        std::string date;
        if(stamp){
            time_t t=stamp;
            std::tm utc{};
#ifdef _WIN32
            if(gmtime_s(&utc,&t))throw std::runtime_error("Invalid message date");
#else
            if(!gmtime_r(&t,&utc))throw std::runtime_error("Invalid message date");
#endif
            const char* months[]={"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
            char buf[64];
            snprintf(buf,sizeof(buf),"%02d-%s-%04d %02d:%02d:%02d +0000",utc.tm_mday,months[utc.tm_mon],utc.tm_year+1900,utc.tm_hour,utc.tm_min,utc.tm_sec);
            date=quote(buf)+" ";
        }
        auto r=command("APPEND "+quote(folder)+" ("+flags+") "+date,{},nullptr,&raw);
        if(!r.ok)throw std::runtime_error("APPEND: "+r.status);
    }
    bool is_gmail() const { return is_gmail_; }

private:
    Account acc_;
    Conn conn_;
    int tag_ = 0;
    bool is_gmail_ = false, selected_ = false;
    std::set<std::string> caps_;

    struct Result {
        bool ok = false;
        std::string status;
        std::vector<Resp> untagged;
    };

    std::string astring(const std::string& s) {
        for (unsigned char c : s) if (c >= 0x80 || c < 0x20) return "\x02" + s + "\x03";  // letterale (gestito in command)
        return quote(s);
    }

    Resp read_resp() {
        Resp r;
        while (true) {
            std::string line = conn_.readline();
            // letterale {n} alla fine della riga
            if (!line.empty() && line.back() == '}') {
                size_t b = line.rfind('{');
                if (b != std::string::npos) {
                    size_t n = (size_t)atoll(line.c_str() + b + 1);
                    r.text += line.substr(0, b) + "\x01" + std::to_string(r.lits.size()) + "\x01";
                    r.lits.push_back(conn_.readn(n));
                    continue;
                }
            }
            r.text += line;
            return r;
        }
    }

    // Esegue un comando. Gli argomenti marcati \x02 sono inviati come letterali; sasl: risposta a "+ "
    Result command(const std::string& cmd, const std::vector<std::string>& = {}, const std::string* sasl = nullptr, const std::string* payload = nullptr) {
        std::string tag = "A" + std::to_string(++tag_);
        // spezza sui letterali
        std::vector<std::string> pieces;
        std::string cur = tag + " ";
        size_t i = 0;
        while (i < cmd.size()) {
            if (cmd[i] == '\x02') {
                size_t e = cmd.find('\x03', i);
                std::string lit = cmd.substr(i + 1, e == std::string::npos ? std::string::npos : e - i - 1);
                cur += "{" + std::to_string(lit.size()) + "}\r\n";
                pieces.push_back(cur);
                cur = lit;
                i = e == std::string::npos ? cmd.size() : e + 1;
                continue;
            }
            cur += cmd[i++];
        }
        if (payload) {
            pieces.push_back(cur+"{"+std::to_string(payload->size())+"}\r\n");
            cur=*payload;
        }
        if (sasl) {
            cur += "\r\n";
            conn_.send(cur);
        } else {
            for (auto& p : pieces) {
                conn_.send(p);
                std::string cont = conn_.readline();
                if (cont.rfind("+", 0) != 0) throw std::runtime_error("il server ha rifiutato il comando: " + cont);
            }
            conn_.send(cur + "\r\n");
        }
        Result res;
        while (true) {
            Resp r = read_resp();
            if (r.text.rfind("+", 0) == 0) {
                conn_.send(sasl ? *sasl + "\r\n" : std::string("\r\n"));
                sasl = nullptr;
                continue;
            }
            if (r.text.rfind(tag + " ", 0) == 0) {
                std::string st = r.text.substr(tag.size() + 1);
                res.ok = st.rfind("OK", 0) == 0;
                res.status = st;
                return res;
            }
            res.untagged.push_back(std::move(r));
        }
    }

    std::string access_token();
};

// LIST has no standard Calendar special-use role. Match whole root components only.
bool calendar_folder(const Account& a, const Folder& f) {
    if (a.provider!="office365" && !util::iequals(a.host,"outlook.office365.com")
        && !util::iequals(a.host,"outlook.office.com")) return false;
    bool force_mail=false;
    for (const auto& opt : util::split(a.folders_exclude, ',')) {
        auto key=util::trim(opt);
        if (key=="+Calendar") force_mail=true;
        if (key.size()>2 && util::iends(key,"/*")) {
            auto path=key.substr(0,key.size()-2);
            if (util::iequals(f.name,path) || util::istarts(f.name,path+f.delim)) return true;
        }
    }
    if (force_mail) return false;
    if (f.flags.count("\\calendar")) return true;
    static const std::set<std::string> roots={
        "calendar", "calendario", "calendrier", "kalender", "calendário", "kalendarz",
        "kalendář", "kalendár", "naptár", "takvim", "kalenteri", "ημερολόγιο",
        "календарь", "календар", "календарът", "koledar", "kalendar", "kalendorius",
        "kalendārs", "dagatal", "לוח שנה", "التقويم", "تقویم", "日历",
        "日曆", "カレンダー", "予定表", "일정", "캘린더", "ปฏิทิน",
        "lịch", "lịch biểu"
    };
    auto root=f.name.substr(0,f.name.find(f.delim));
    return roots.count(lower_unicode(root.data(),int(root.size())))!=0;
}

bool excluded(const Account& a, const Folder& f) {
    if (f.flags.count("\\noselect") || f.flags.count("\\nonexistent")) return true;
    std::vector<std::string> ex;
    for (auto& x : util::split(a.folders_exclude, ',')) if (!util::trim(x).empty()) ex.push_back(util::trim(x));
    for (auto& x : settings.imap_exclude_folders) ex.push_back(x);
    for (auto& e : ex) {
        if (e[0] == '\\' && f.flags.count(util::lower(e))) return true;
        if (util::iequals(e, f.name)) return true;
    }
    return false;
}

// Exchange / Microsoft 365: se non riesce a convertire un messaggio non dà errore ma restituisce un messaggio
// sostitutivo con oggetto "Retrieval using the IMAP4 protocol failed for the following message: ...".
// Non va archiviato al posto dell'email vera.
bool exchange_placeholder(const std::string& raw) {
    if (raw.size() > 65536) return false;
    std::string head = util::lower(raw.substr(0, std::min<size_t>(raw.size(), 16384)));
    size_t hend = head.find("\r\n\r\n");
    std::string hdr = head.substr(0, hend == std::string::npos ? head.size() : hend);
    auto header = [&](const std::string& name) {  // primo campo con quel nome (hdr è già in minuscolo)
        size_t p = hdr.rfind(name + ":", 0) == 0 ? 0 : hdr.find("\n" + name + ":");
        if (p == std::string::npos) return std::string();
        if (hdr[p] == '\n') p++;
        size_t e = hdr.find('\n', p);
        return hdr.substr(p, e == std::string::npos ? std::string::npos : e - p);
    };
    std::string subj = header("subject"), from = header("from");
    if (subj.find("retrieval using the imap4 protocol failed") != std::string::npos) return true;
    // varianti tradotte: oggetto con "IMAP4" e mittente Microsoft Exchange
    return subj.find("imap4") != std::string::npos && from.find("exchange") != std::string::npos;
}

// Toglie dall'archivio i messaggi sostitutivi di Exchange scaricati in precedenza per questo account,
// così la sincronizzazione li riscarica. Ritorna quanti ne ha tolti.
int64_t remove_exchange_placeholders(int64_t account_id) {
    std::vector<int64_t> ids;
    auto s = db::q("SELECT DISTINCT e.id FROM emails e JOIN email_locations l ON l.email_id=e.id "
                   "WHERE l.account_id=? AND e.raw_size<=65536 AND ulower(e.subject) LIKE '%imap4%' "
                   "AND NOT EXISTS (SELECT 1 FROM email_locations o WHERE o.email_id=e.id AND (o.account_id IS NOT ? OR o.source_type<>'imap'))",
                   account_id, account_id);
    while (s.step()) ids.push_back(s.i64(0));
    std::vector<int64_t> bad;
    for (auto id : ids) {
        try { if (exchange_placeholder(store::load_raw(id))) bad.push_back(id); } catch (...) {}
    }
    if (bad.empty()) return 0;
    db::Tx tx;
    archive::delete_emails(bad);
    tx.commit();
    return (int64_t)bad.size();
}

const Folder* all_mail(const std::vector<Folder>& fs) {
    for (auto& f : fs) if (f.flags.count("\\all")) return &f;
    for (auto& f : fs) {
        std::string l = util::lower(f.name);
        if (l == "[gmail]/all mail" || l == "[gmail]/tutti i messaggi" || l == "[google mail]/all mail") return &f;
    }
    return nullptr;
}

const std::map<std::string, std::string> GMAIL_LABELS = {{"\\inbox", "INBOX"}, {"\\sent", "Inviata"}, {"\\draft", "Bozze"},
    {"\\important", "Importanti"}, {"\\starred", "Speciali"}, {"\\trash", "Cestino"}, {"\\spam", "Spam"}};

// ---------------------------------------------------------------- HTTP (OAuth)
size_t write_cb(char* p, size_t s, size_t n, void* ud) {
    ((std::string*)ud)->append(p, s * n);
    return s * n;
}

json http_post_form(const std::string& url, const std::string& body) {
    CURL* c = curl_easy_init();
    std::string out;
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &out);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(c, CURLOPT_SSL_OPTIONS, (long)CURLSSLOPT_REVOKE_BEST_EFFORT);
    CURLcode r = curl_easy_perform(c);
    curl_easy_cleanup(c);
    if (r != CURLE_OK) throw std::runtime_error(std::string("richiesta a Microsoft fallita: ") + curl_easy_strerror(r));
    json j = json::parse(out, nullptr, false);
    if (j.is_discarded()) throw std::runtime_error("risposta non valida da Microsoft");
    return j;
}

const char* MS_SCOPE = "https://outlook.office.com/IMAP.AccessAsUser.All offline_access";

std::string Client::access_token() {
    json tok = acc_.oauth;
    if (!tok.is_object() || !tok.contains("access_token"))
        throw std::runtime_error("account non autorizzato: esegui l'accesso Microsoft dalla pagina Account IMAP");
    if (tok.value("expires_at", int64_t(0)) < util::now() + 60) {
        if (settings.ms_client_id.empty()) throw std::runtime_error("client_id Microsoft non configurato nel file .ini");
        json r = http_post_form("https://login.microsoftonline.com/" + settings.ms_tenant + "/oauth2/v2.0/token",
                                "client_id=" + util::url_encode(settings.ms_client_id) + "&grant_type=refresh_token&refresh_token=" +
                                    util::url_encode(tok.value("refresh_token", "")) + "&scope=" + util::url_encode(MS_SCOPE));
        if (!r.contains("access_token")) throw std::runtime_error("rinnovo del token Microsoft fallito: " + r.value("error_description", r.dump()));
        if (!r.contains("refresh_token")) r["refresh_token"] = tok.value("refresh_token", "");
        r["expires_at"] = util::now() + r.value("expires_in", 3600);
        tok = r;
        db::run("UPDATE accounts SET oauth_enc=? WHERE id=?", util::dpapi_protect(tok.dump()), acc_.id);
        acc_.oauth = tok;
    }
    return tok["access_token"].get<std::string>();
}

}  // namespace

json discover(const std::string& host) {
    json results=json::array();
    for (int port:{993,143}) {
        Account a;
        a.host=host;
        a.port=port;
        a.use_ssl=port==993;
        try { results.push_back(Client(a).probe()); }
        catch (const std::exception&) { /* unavailable or unverified */ }
    }
    return results;
}

Account load_account(int64_t id) {
    auto s = db::q("SELECT id, name, provider, host, port, use_ssl, tls_verify, username, auth_type, secret_enc, oauth_enc, "
                   "folders_exclude,starttls,cert_path FROM accounts WHERE id=?", id);
    if (!s.step()) throw std::runtime_error("account " + std::to_string(id) + " inesistente");
    Account a;
    a.id = s.i64(0); a.name = s.str(1); a.provider = s.str(2); a.host = s.str(3); a.port = (int)s.i64(4);
    a.use_ssl = s.i64(5); a.tls_verify = s.i64(6); a.username = s.str(7); a.auth_type = s.str(8);
    if (!s.null(9)) a.password = util::dpapi_unprotect(s.str(9));
    if (!s.null(10)) a.oauth = json::parse(util::dpapi_unprotect(s.str(10)), nullptr, false);
    a.folders_exclude = s.str(11); a.starttls=s.i64(12); a.cert_path=s.str(13);
    return a;
}

std::vector<std::string> test_account(const Account& a) {
    Client c(a);
    c.connect();
    std::vector<std::string> out;
    for (auto& f : c.folders()) out.push_back(f.name);
    return out;
}

namespace { const Folder* trash_folder(const std::vector<Folder>&); }

// Used only for optional restore reconciliation, never for deletion.
static std::string transport_normalized(const std::string& raw){
    auto wire=util::replace_all(raw,"\r\n","\n");
    auto end=wire.find("\n\n");
    if(end==wire.npos)return raw;
    bool skip=false;
    std::string out;
    for(const auto& line:util::split(wire.substr(0,end),'\n')){
        if(line.empty()||(line[0]!=' '&&line[0]!='\t')){
            auto key=util::lower(line.substr(0,line.find(':')));
            skip=key=="received"||key=="return-path"||key=="delivered-to"||key=="x-original-to";
        }
        if(!skip)out+=line+"\n";
    }
    out+=wire.substr(end+1);
    if(out.back()!='\n')out+='\n';
    return out;
}

std::pair<json,std::string> restore_job(jobs::Ctx& ctx) {
    static std::mutex restore_lock;
    std::lock_guard<std::mutex> guard(restore_lock);
    auto acc=load_account(ctx.params.at("account_id").get<int64_t>());
    auto identity=json::array({acc.host,acc.port,acc.username}).dump();
    Client c(acc);
    c.connect();
    auto folders=c.folders();
    auto delim=folders.empty()?"/":folders.front().delim;
    std::set<std::string> existing;
    for(auto& f:folders)existing.insert(f.raw);
    if(!db::scalar("SELECT count(*) FROM restore_plan WHERE job_id=?",ctx.id)){
        auto ids=search::resolve_target_ids(ctx.params);
        db::Tx tx;
        for(auto id:ids){
            if(jobs::stopping(ctx.id))throw jobs::Cancelled();
            bool original=ctx.params.value("original",false);
            auto q=db::q(R"(SELECT e.raw_sha256,l.vfolder,l.folder,l.source_path FROM emails e LEFT JOIN email_locations l
               ON l.email_id=e.id AND CASE WHEN ? AND EXISTS(SELECT 1 FROM email_locations x WHERE x.email_id=e.id
                  AND x.source_type='imap' AND x.folder IS NOT NULL) THEN l.source_type='imap' AND l.folder IS NOT NULL
                  ELSE NOT l.hidden END WHERE e.id=? AND e.purged_at IS NULL)",original,id);
            if(!q.step())throw std::runtime_error("Missing message");
            do{
                auto path=ctx.params.value("folder","");
                if(ctx.params.value("tree",false)){
                    if(!path.empty())path+=delim;
                    auto source=q.str(1);
                    if(original&&!q.str(2).empty())
                        source=q.str(3).rfind("imap-path:",0)==0?q.str(3).substr(10):utf7_decode(q.str(2));
                    path+=util::replace_all(source.empty()?"INBOX":source,"/",delim);
                }
                if(path.empty()||path.find_first_of("\r\n")!=path.npos)throw std::runtime_error("Invalid destination");
                db::run("INSERT OR IGNORE INTO restore_plan(job_id,mid,sha,destination,identity_key) VALUES(?,?,?,?,?)",
                        ctx.id,id,q.str(0),imap_server::utf7_encode(path),identity);
            }while(q.step());
        }
        tx.commit();
    }
    auto plan=db::rows("SELECT * FROM restore_plan WHERE job_id=? ORDER BY destination,mid",ctx.id);
    int64_t count=0,i=0;
    std::string selected;
    for(auto& item:plan){
        ctx.update(i++,plan.size(),"IMAP APPEND");
        if(item["identity_key"]!=identity)throw std::runtime_error("Destination changed");
        if(item["done"]==1)continue;
        auto id=item["mid"].get<int64_t>();
        auto folder=item["destination"].get<std::string>();
        auto raw=store::load_raw(id);
        if(item["sha"]!=util::sha256_hex(raw))throw std::runtime_error("SHA-256 mismatch");
        if(!existing.count(folder)){
            c.must("CREATE "+quote(folder));
            existing.insert(folder);
        }
        if(folder!=selected){c.select(folder);selected=folder;}
        bool found=false;
        std::string criteria="LARGER "+std::to_string(raw.empty()?0:raw.size()-1)+" SMALLER "+std::to_string(raw.size()+1);
        std::string normalized;
        if(ctx.params.value("tolerant",false)){
            auto mid=db::row("SELECT coalesce(msgid_norm,'') AS mid FROM emails WHERE id=?",id)["mid"].get<std::string>();
            if(!mid.empty()&&mid.size()<512&&std::all_of(mid.begin(),mid.end(),[](unsigned char x){return x>32&&x<127;})){
                criteria="OR ("+criteria+") HEADER Message-ID "+quote(mid);
                normalized=transport_normalized(raw);
            }
        }
        for(auto uid:c.uid_search(criteria)){
            ctx.check_cancel();
            auto hit=c.fetch({uid},"(UID BODY.PEEK[])");
            if(hit.size()!=1||!hit[0].has_body)throw std::runtime_error("Cannot verify IMAP copy");
            if(hit[0].body==raw||(!normalized.empty()&&transport_normalized(hit[0].body)==normalized)){found=true;break;}
        }
        if(!found){
            auto info=db::row(R"(SELECT seen,flagged,coalesce((SELECT min(internal_date) FROM email_locations WHERE email_id=e.id),date,0) AS stamp FROM emails e WHERE id=?)",id);
            c.append(folder,raw,info["seen"]==true || info["seen"]==1,info["flagged"]==true || info["flagged"]==1,info.at("stamp").get<int64_t>());
            ++count;
        }
        db::run("UPDATE restore_plan SET done=1 WHERE job_id=? AND mid=? AND destination=?",ctx.id,id,folder);
    }
    ctx.update(i,i,"IMAP APPEND",true);
    db::run("DELETE FROM restore_plan WHERE job_id=?",ctx.id);
    return {json{{"restored",count},{"skipped",i-count}},"IMAP APPEND: "+std::to_string(count)+" / "+std::to_string(i)};
}

std::pair<json, std::string> sync_job(jobs::Ctx& ctx) {
    Account acc = load_account(ctx.params.at("account_id").get<int64_t>());
    std::optional<int64_t> dt_from, dt_to;
    int64_t t;
    if (ctx.params.contains("date_from") && ctx.params["date_from"].is_string() && util::parse_iso(ctx.params["date_from"].get<std::string>(), t)) dt_from = t;
    if (ctx.params.contains("date_to") && ctx.params["date_to"].is_string()) {
        auto end = ctx.params["date_to"].get<std::string>();
        if (end.size()==10) end += "T23:59:59";
        if (!util::parse_iso(end,t)) throw std::runtime_error("Invalid sync end");
        // Preserve the inclusive minute for clients sending HH:MM only.
        dt_to = t + (end.size()>16 && end[16]==':' ? 0 : 59);
    }
    if (dt_from && dt_to && *dt_from > *dt_to) throw std::runtime_error("la data iniziale è successiva a quella finale");
    const auto sync_start=util::now();
    bool ranged = dt_from || dt_to;
    if (ranged)
        ctx.log("intervallo (data di ricezione sul server): " + (dt_from ? util::fmt_local(*dt_from) : std::string("inizio")) + " → " +
                (dt_to ? util::fmt_local(*dt_to) : std::string("oggi")));
    int moved=0, removed=0, skipped=0;
    int64_t n_new = 0, n_dup = 0, n_err = 0, processed = 0, n_exch = 0;
    try {
        auto cl=std::make_unique<Client>(acc);
        cl->connect();
        // Servers such as Gmail refuse commands or drop the connection during long jobs. Wait longer
        // after each consecutive failure, then restore the connection and the folder.
        struct Stop : std::runtime_error { using std::runtime_error::runtime_error; };  // never retried
        static const std::vector<int> waits=[]{ std::vector<int> v{5,60,300,900,1800}; v.insert(v.end(),24,3600); return v; }();
        size_t failures=0;  // consecutive: reset when work really advances
        std::string phase="Sincronizzazione";
        std::function<std::string()> status=[&]{
            return "nuove "+std::to_string(n_new)+", già presenti "+std::to_string(n_dup)+", errori "+std::to_string(n_err); };
        auto reopen=[&](const std::string& folder,int64_t uv,bool writable) {
            auto current=load_account(acc.id);
            if (current.host!=acc.host || current.port!=acc.port || current.username!=acc.username || current.provider!=acc.provider)
                throw Stop("IMAP configuration changed");
            cl.reset();  // log out first: servers limit simultaneous connections
            cl=std::make_unique<Client>(current);
            cl->connect();
            if (!folder.empty() && (!uv || (writable ? cl->select_rw(folder) : cl->select(folder))!=uv))
                throw Stop("UIDVALIDITY changed");
        };
        auto reconnect=[&](std::string why,const std::string& folder,int64_t uv,bool writable) {
            for (;;) {
                if (failures>=waits.size()) throw Stop(why);
                const int delay=waits[failures++];
                const auto when=delay<60 ? std::to_string(delay)+" secondi" : std::to_string(delay/60)+" minuti";
                ctx.log(phase+": "+why+". Nuovo tentativo tra "+when);
                ctx.update({},{},status()+", in attesa del server, nuovo tentativo tra "+when,true);
                for (int s=0;s<delay;++s) { ctx.check_cancel(); std::this_thread::sleep_for(std::chrono::seconds(1)); }
                ctx.check_cancel();
                try {
                    reopen(folder,uv,writable);
                    ctx.log(phase+": collegamento ripristinato");
                    return;
                } catch (const jobs::Cancelled&) { throw; }
                  catch (const Stop&) { throw; }
                  catch (const std::exception& e) { why=e.what(); }
            }
        };
        // Only for operations that talk to the server and can be repeated. With refusals, give up
        // when a working connection keeps refusing the same operation.
        auto retry=[&](const std::string& folder,int64_t uv,bool writable,int refusals,auto op) {
            for (int refused=0;;) {
                std::string why;
                try { return op(); }
                catch (const jobs::Cancelled&) { throw; }
                catch (const Stop&) { throw; }
                catch (const Refused& e) { if (++refused==refusals) throw; why=e.what(); }
                catch (const std::exception& e) { why=e.what(); }
                reconnect(why,folder,uv,writable);
            }
        };
        // Renew a long-lived connection before the server drops it.
        auto refresh=[&](const std::string& folder,int64_t uv,bool writable) {
            if (settings.imap_reconnect_minutes<=0 || cl->age()<std::chrono::minutes(settings.imap_reconnect_minutes)) return;
            ctx.log(phase+": rinnovo periodico della connessione IMAP");
            retry(folder,uv,writable,0,[&]{ reopen(folder,uv,writable); return true; });
        };
        // An idle IMAP session may time out. Reconnect and verify the UID namespace.
        auto checkpoint=[&](const std::string& folder="", int64_t uv=0, bool writable=false) {
            if (!ctx.checkpoint()) return;
            retry(folder,uv,writable,0,[&]{ reopen(folder,uv,writable); return true; });
        };
        if(ctx.params.value("reconcile",false)){
            if(acc.provider!="gmail") throw std::runtime_error("Gmail only");
            auto boxes=cl->folders();
            auto box=all_mail(boxes);
            if(!box) throw std::runtime_error("Gmail All Mail unavailable");
            auto folder=box->raw;
            auto uv=cl->select(folder);
            if(!uv) throw std::runtime_error("UIDVALIDITY");
            auto ids=cl->uid_search("ALL");
            int64_t linked=0,candidates=0,known=0;
            for(size_t i=0;i<ids.size();i+=200){
                checkpoint(folder,uv);
                std::vector<int64_t> batch;
                for(size_t j=i;j<std::min(i+200,ids.size());j++){
                    if(db::scalar("SELECT count(*) FROM email_locations WHERE account_id=? AND folder=? AND uidvalidity=? AND uid=?",acc.id,folder,uv,ids[j]))known++;
                    else batch.push_back(ids[j]);
                }
                std::map<int64_t,int64_t> gm;
                std::vector<int64_t> matches;
                if(!batch.empty()) for(auto& h:cl->fetch(batch,"(UID X-GM-MSGID BODY.PEEK[HEADER.FIELDS (MESSAGE-ID)])")){
                    std::string mid;
                    for(auto& header:mime::parse_headers(h.body))if(util::iequals(header.name,"Message-ID"))mid=mime::normalize_msgid(&header.value);
                    if(!mid.empty() && h.gm_msgid && db::scalar("SELECT EXISTS(SELECT 1 FROM emails WHERE msgid_norm=? AND purged_at IS NULL)",mid)){
                        gm[h.uid]=h.gm_msgid;matches.push_back(h.uid);
                    }
                }
                candidates+=matches.size();
                for(size_t j=0;j<matches.size();j+=8){
                    checkpoint(folder,uv);
                    std::vector<int64_t> chunk(matches.begin()+j,matches.begin()+std::min(j+8,matches.size()));
                    for(auto& m:cl->fetch(chunk,"(UID X-GM-MSGID INTERNALDATE BODY.PEEK[])")){
                        if(!m.has_body || !m.internal_date || !gm.count(m.uid) || gm[m.uid]!=m.gm_msgid)continue;
                        db::Tx tx;
                        auto id=db::scalar("SELECT coalesce(max(id),0) FROM emails WHERE raw_sha256=? AND purged_at IS NULL",util::sha256_hex(m.body));
                        if(id && store::verify_email(id)){
                            store::Location l;l.vfolder=acc.name+"/Gmail";l.hidden=true;l.source_type="imap";
                            l.account_id=acc.id;l.folder=folder;l.uid=m.uid;l.uidvalidity=uv;l.internal_date=m.internal_date;
                            store::add_locations(id,{l});linked++;
                        }
                        tx.commit();
                    }
                }
                ctx.update(std::min(ids.size(),i+200),ids.size(),"Gmail · SHA-256 "+std::to_string(linked),true);
            }
            return {json{{"linked",linked},{"known",known},{"candidates",candidates},{"scanned",ids.size()}},
                "Gmail · UID +"+std::to_string(linked)+" / "+std::to_string(candidates)+" · "+std::to_string(ids.size())};
        }
        if (!cl->is_gmail()) {
            int64_t n = remove_exchange_placeholders(acc.id);
            if (n) ctx.log("tolti dall'archivio " + std::to_string(n) + " messaggi sostitutivi di Exchange (\"Retrieval using the IMAP4 protocol failed\"): verranno riscaricati");
        }
        auto folders = cl->folders();
        std::vector<Folder> targets;
        if (cl->is_gmail()) {
            if (auto am = all_mail(folders)) {
                targets.push_back(*am);
                ctx.log("Gmail: sincronizzo solo '" + am->name + "' (le etichette diventano cartelle)");
            }
        }
        if (targets.empty())
            for (auto& f : folders) if (!calendar_folder(acc, f) && !excluded(acc, f)) targets.push_back(f);

        std::string crit = "ALL";
        if (ranged) {
            crit.clear();
            if (dt_from) crit += "SINCE " + imap_date(*dt_from - 86400);
            if (dt_to) crit += std::string(crit.empty() ? "" : " ") + "BEFORE " + imap_date(*dt_to + 2 * 86400);
        }
        struct Plan { Folder f; int64_t uv; std::vector<int64_t> uids; };
        std::vector<Plan> plan;
        int64_t total = 0;
        for (auto& f : targets) {
            checkpoint();
            int64_t uv = 0;
            auto server = retry("",0,false,3,[&]{ uv = cl->select(f.raw); return cl->uid_search(crit); });
            std::set<int64_t> known;
            {
                auto s = db::q("SELECT uid FROM email_locations WHERE account_id=? AND folder=? AND uidvalidity=? AND uid IS NOT NULL",
                               acc.id, f.raw, uv);
                while (s.step()) known.insert(s.i64(0));
            }
            std::vector<int64_t> uids;
            for (auto u : server) if (!known.count(u)) uids.push_back(u);
            std::sort(uids.begin(), uids.end());
            if (ranged && !uids.empty()) {
                std::vector<int64_t> keep;
                for (size_t i = 0; i < uids.size(); i += 500) {
                    checkpoint(f.raw,uv);
                    refresh(f.raw,uv,false);
                    std::vector<int64_t> chunk(uids.begin() + i, uids.begin() + std::min(uids.size(), i + 500));
                    for (auto& it : retry(f.raw,uv,false,6,[&]{ return cl->fetch(chunk, "(UID INTERNALDATE)"); }))
                        if (it.internal_date && (!dt_from || *it.internal_date >= *dt_from) && (!dt_to || *it.internal_date <= *dt_to))
                            keep.push_back(it.uid);
                }
                std::sort(keep.begin(), keep.end());
                uids = keep;
            }
            total += (int64_t)uids.size();
            plan.push_back({f, uv, uids});
        }
        ctx.update(0, total, std::to_string(total) + " messaggi da scaricare", true);
        std::string items = std::string("(UID FLAGS INTERNALDATE BODY.PEEK[]") + (cl->is_gmail() ? " X-GM-LABELS)" : ")");
        for (auto& p : plan) {
            checkpoint();
            if (retry("",0,false,3,[&]{ return cl->select(p.f.raw); })!=p.uv) throw std::runtime_error("UIDVALIDITY changed");
            ctx.log("cartella " + p.f.name + ": " + std::to_string(p.uids.size()) + " nuovi");
            for (size_t i = 0; i < p.uids.size(); i += 25) {
                checkpoint(p.f.raw,p.uv);
                refresh(p.f.raw,p.uv,false);
                std::vector<int64_t> chunk(p.uids.begin() + i, p.uids.begin() + std::min(p.uids.size(), i + 25));
                auto fetched = retry(p.f.raw,p.uv,false,6,[&]{ return cl->fetch(chunk, items); });
                db::Tx tx;
                for (auto& it : fetched) {
                    if (!it.has_body) { ++n_err; continue; }
                    if (!cl->is_gmail() && exchange_placeholder(it.body)) {
                        // riprova il singolo messaggio in due modi; se Exchange insiste, non archiviare il sostitutivo
                        bool ok = false;
                        for (const char* alt : {"(UID BODY.PEEK[])", "(UID RFC822)"}) {
                            try {
                                for (auto& again : cl->fetch({it.uid}, alt))
                                    if (again.uid == it.uid && again.has_body && !exchange_placeholder(again.body)) { it.body = again.body; ok = true; }
                            } catch (const std::exception&) {}
                            if (ok) break;
                        }
                        if (!ok) {
                            n_err++;
                            if (++n_exch <= 20)
                                ctx.log("ERRORE uid " + std::to_string(it.uid) + " in " + p.f.name +
                                        ": Exchange non riesce a fornire il messaggio via IMAP (\"Retrieval using the IMAP4 protocol failed\"); non archiviato, verrà ritentato alla prossima sincronizzazione");
                            continue;
                        }
                    }
                    std::vector<std::string> vfs;
                    if (cl->is_gmail() && !it.labels.empty()) {
                        for (auto& l : it.labels) {
                            auto m = GMAIL_LABELS.find(util::lower(l));
                            vfs.push_back(acc.name + "/" + (m == GMAIL_LABELS.end() ? l : m->second));
                        }
                    } else if (cl->is_gmail()) {
                        vfs.push_back(acc.name + "/Archivio");
                    } else {
                        vfs.push_back(acc.name + "/" + util::replace_all(p.f.name, p.f.delim, "/"));
                    }
                    std::vector<store::Location> locs;
                    for (auto& v : vfs) {
                        store::Location l;
                        l.vfolder = v;
                        l.source_type = "imap";
                        l.account_id = acc.id;
                        l.folder = p.f.raw;
                        l.source_path = "imap-path:"+v.substr(acc.name.size()+1);
                        l.uidvalidity = p.uv;
                        l.uid = it.uid;
                        l.internal_date = it.internal_date;
                        locs.push_back(l);
                    }
                    bool seen = std::find(it.flags.begin(), it.flags.end(), "\\Seen") != it.flags.end();
                    bool flagged = std::find(it.flags.begin(), it.flags.end(), "\\Flagged") != it.flags.end();
                    try {
                        db::exec("SAVEPOINT msg");
                        auto r = store::store_message(it.body, locs, it.internal_date, seen, flagged);
                        if (r.is_new) ctx.reserve_for_filters(r.id);
                        db::exec("RELEASE msg");
                        (r.is_new ? n_new : n_dup)++;
                    } catch (const std::exception& e) {
                        try { db::exec("ROLLBACK TO msg; RELEASE msg"); } catch (...) {}
                        n_err++;
                        ctx.log("ERRORE uid " + std::to_string(it.uid) + " in " + p.f.name + ": " + e.what());
                    }
                }
                db::run("INSERT INTO account_folders(account_id, name, uidvalidity, last_uid) VALUES (?,?,?,?) "
                        "ON CONFLICT(account_id, name) DO UPDATE SET uidvalidity=excluded.uidvalidity, "
                        "last_uid=max(CASE WHEN account_folders.uidvalidity=excluded.uidvalidity THEN account_folders.last_uid ELSE 0 END, excluded.last_uid)",
                        acc.id, p.f.raw, p.uv, chunk.back());
                tx.commit();
                processed += (int64_t)chunk.size();
                failures=0;
                ctx.update(processed, {}, "nuove " + std::to_string(n_new) + ", già presenti " + std::to_string(n_dup) + ", errori " + std::to_string(n_err));
            }
        }
        const int days=ctx.params.value("retention_days",0);
        if (days>0 && !n_err && !n_exch) try {
            const auto* trash=trash_folder(folders);
            const auto mode=ctx.params.value("retention_mode","trash");
            const bool permanent=mode=="permanent";
            const bool viaTrash=!permanent || cl->is_gmail();
            if (permanent && !cl->has_cap("UIDPLUS"))
                throw std::runtime_error("UIDPLUS unavailable");
            if (viaTrash && (!trash || !cl->has_cap("MOVE")))
                throw std::runtime_error("IMAP MOVE / Trash unavailable");
            const int64_t cutoff=sync_start-int64_t(days)*86400;
            const auto maximum=jobs::protection().at("limit").get<int64_t>();
            const std::string how=" Per procedere alza «Massimo email da cancellare per volta» in Account IMAP";
            // Archived positions can be stale: ask the server which messages it still has.
            std::map<std::string,std::vector<int64_t>> pending;
            int64_t old=0,gone=0,candidates=0;
            phase="Pulizia IMAP";
            status=[&]{ return "Pulizia IMAP: "+std::to_string(std::min(candidates,old))+"/"+std::to_string(old)+" email controllate"; };
            for (const auto& p:plan) {
                const auto& folder=p.f.raw;
                if (p.uv<=0 || (trash && folder==trash->raw) || p.f.flags.count("\\trash") ||
                    p.f.flags.count("\\drafts")) continue;
                checkpoint();
                auto known=db::rows("SELECT DISTINCT l.uid FROM email_locations l JOIN emails e ON e.id=l.email_id WHERE l.account_id=? AND l.folder=? "
                    "AND l.uidvalidity=? AND l.internal_date<? AND l.uid IS NOT NULL AND l.remote_deleted_at IS NULL AND e.purged_at IS NULL "
                    "AND e.skel IS NOT NULL ORDER BY l.uid",acc.id,folder,p.uv,cutoff);
                if (known.empty()) continue;
                if (retry("",0,false,3,[&]{ return cl->select(folder); })!=p.uv) { ++skipped; continue; }
                // Two days of margin: SEARCH compares whole days in the server time zone.
                auto found=retry(folder,p.uv,false,3,[&]{ return cl->uid_search("BEFORE "+imap_date(cutoff+2*86400)); });
                const std::set<int64_t> live(found.begin(),found.end());
                auto& uids=pending[folder];
                for (auto& r:known) {
                    if (live.count(r["uid"].get<int64_t>())) uids.push_back(r["uid"].get<int64_t>());
                    else ++gone;
                }
                old+=int64_t(uids.size());
            }
            if (gone) ctx.log("Pulizia IMAP: "+std::to_string(gone)+" email archiviate non visibili sul server, ignorate");
            if(old>maximum)
                throw std::runtime_error(std::to_string(old)+" email più vecchie di "+std::to_string(days)+" giorni da togliere, soglia "+std::to_string(maximum)+". Nessuna tolta."+how);
            auto report=[&](bool force=false) {
                ctx.update(std::min(candidates,old),old,"Pulizia IMAP: "+std::to_string(candidates)+"/"+std::to_string(old)+
                           " email controllate, "+std::to_string(moved+removed)+" tolte dal server, "+std::to_string(skipped)+" saltate",force);
            };
            if (old) {
                ctx.log("Pulizia IMAP: "+std::to_string(old)+" email più vecchie di "+std::to_string(days)+" giorni da controllare");
                report(true);
            }
            // Say why messages are left on the server: as it happens, then totals even if interrupted.
            struct Reasons {
                jobs::Ctx& ctx;
                std::map<std::string,std::vector<std::string>> all;
                int64_t adopted=0;
                static bool milestone(size_t n) { while (n && n%10==0) n/=10; return n==1; }  // 1, 10, 100...
                void explain(const std::string& why,const std::vector<std::string>& ids) {
                    ctx.note("Pulizia IMAP: "+std::to_string(ids.size())+" saltate, "+why+". ID archivio: "+
                             util::join(std::vector<std::string>(ids.begin(),ids.begin()+std::min<size_t>(5,ids.size())),", "));
                }
                void add(const char* why,const json& id) {
                    auto& ids=all[why];
                    ids.push_back(id.dump());
                    if (milestone(ids.size())) explain(why,ids);
                }
                void write() {
                    if (adopted) ctx.note("Pulizia IMAP: "+std::to_string(adopted)+" copie Takeout sostituite in archivio con l’originale del server");
                    adopted=0;
                    for (auto& [why,ids]:all) if (!milestone(ids.size())) explain(why,ids);
                    all.clear();
                }
            } reasons{ctx,{},0};
            try {
            for (const auto& p:plan) {
                const auto& folder=p.f.raw;
                const auto& todo=pending[folder];
                int64_t last=0;
                for (size_t at=0;at<todo.size();at+=8) {
                    std::vector<std::string> chunk;
                    for (size_t k=at;k<std::min(todo.size(),at+8);++k) chunk.push_back(std::to_string(todo[k]));
                    checkpoint(folder,p.uv,true);
                    auto page=db::rows("SELECT DISTINCT l.uid,l.email_id,e.raw_sha256 FROM email_locations l "
                        "JOIN emails e ON e.id=l.email_id WHERE l.account_id=? AND l.folder=? AND l.uidvalidity=? "
                        "AND l.uid IN ("+util::join(chunk,",")+") AND l.internal_date<? AND l.remote_deleted_at IS NULL AND e.purged_at IS NULL "
                        "AND e.skel IS NOT NULL ORDER BY l.uid",acc.id,folder,p.uv,cutoff);
                    if (page.empty()) continue;
                    if((candidates+=page.size())>maximum)
                        throw std::runtime_error("soglia "+std::to_string(maximum)+" raggiunta, email già tolte: "+std::to_string(moved+removed)+"."+how);
                    if (!last && retry(folder,p.uv,true,0,[&]{ return cl->select_rw(folder); })!=p.uv) { ++skipped; break; }
                    refresh(folder,p.uv,true);
                    std::vector<int64_t> ids;
                    for (auto& r:page) ids.push_back(r["uid"].get<int64_t>());
                    last=ids.back();
                    std::vector<std::string> valid;
                    std::map<int64_t,std::string> gmailHashes;
                    const bool gmailPurge=permanent && cl->is_gmail();
                    std::set<int64_t> answered;
                    auto items=retry(folder,p.uv,true,0,[&]{ return cl->fetch(ids,gmailPurge ? "(UID INTERNALDATE X-GM-MSGID BODY.PEEK[])" :
                                                                                        "(UID INTERNALDATE BODY.PEEK[])"); });
                    for (auto& item:items) {
                        if (!item.has_body || !item.internal_date) continue;
                        for (auto& r:page) if (r["uid"]==item.uid) {
                            const char* why=nullptr;
                            const auto digest=util::sha256_hex(item.body);
                            if (*item.internal_date>=cutoff) why="più recenti secondo il server";
                            else if (gmailPurge && item.gm_msgid<=0) why="identificativo Gmail mancante";
                            else if (r["raw_sha256"]!=digest) {
                                // A Takeout copy is never enough: store the exact original before deleting it.
                                if (store::adopt_original(r["email_id"].get<int64_t>(),item.body)) ++reasons.adopted;
                                else why="contenuto diverso dalla copia in archivio";
                            }
                            else if (!store::verify_email(r["email_id"].get<int64_t>())) why="copia in archivio non integra";
                            answered.insert(item.uid);
                            if (why) { reasons.add(why,r["email_id"]); break; }
                            if (gmailPurge) gmailHashes[item.gm_msgid]=digest;
                            valid.push_back(std::to_string(item.uid));
                            break;
                        }
                    }
                    for (auto& r:page) if (!answered.count(r["uid"].get<int64_t>())) reasons.add("il server non ha restituito il messaggio",r["email_id"]);
                    skipped+=int(ids.size())-int(valid.size());
                    if (valid.empty()) { report(); continue; }
                    ctx.check_cancel();
                    auto checkPolicy=[&] {
                        ctx.check_cancel();
                        if (!db::scalar("SELECT count(*) FROM accounts WHERE id=? AND retention_days=? AND retention_mode=? "
                        "AND (retention_scope='all' OR retention_scope=?) AND host=? AND username=?",acc.id,days,mode,
                        ctx.params.value("automatic",false)?"automatic":"manual",acc.host,acc.username))
                        throw Stop("IMAP configuration changed");
                    };
                    auto record=[&](const std::vector<std::string>& uids) {
                        for (auto& uid:uids)
                            db::run("UPDATE email_locations SET remote_deleted_at=? WHERE account_id=? AND folder=? "
                                    "AND uidvalidity=? AND uid=?",util::now(),acc.id,folder,p.uv,int64_t(std::stoll(uid)));
                        (viaTrash ? moved : removed)+=int(uids.size());
                    };
                    // Never use unqualified EXPUNGE: other clients may have marked unrelated mail.
                    auto erase=[&](const std::string& uids) {
                        cl->must("UID STORE "+uids+" +FLAGS.SILENT (\\Deleted)");
                        cl->must("UID EXPUNGE "+uids);
                    };
                    auto left=valid;
                    for (int refused=0;!left.empty();) {
                        checkPolicy();
                        std::string why;
                        try {
                            if (viaTrash) cl->must("UID MOVE "+util::join(left,",")+" "+quote(trash->raw));
                            else erase(util::join(left,","));
                            record(left);
                            left.clear();
                            failures=0;
                            break;
                        } catch (const jobs::Cancelled&) { throw; }
                          catch (const std::exception& e) { why=e.what(); }
                        reconnect(why,folder,p.uv,true);
                        // The server may have carried out all or part of the command before failing.
                        auto found=retry(folder,p.uv,true,0,[&]{ return cl->uid_search("UID "+util::join(left,",")); });
                        const std::set<int64_t> present(found.begin(),found.end());
                        std::vector<std::string> done,rest;
                        for (auto& uid:left) (present.count(std::stoll(uid)) ? rest : done).push_back(uid);
                        record(done);
                        left=rest;
                        if (++refused<3) continue;
                        for (auto& uid:left) for (auto& r:page) if (r["uid"]==std::stoll(uid)) reasons.add("il server rifiuta la rimozione",r["email_id"]);
                        skipped+=int(left.size());
                        break;
                    }
                    if (gmailPurge) {
                        // Gmail removes labels outside Trash. Re-identify each message in Trash.
                        std::set<int64_t> handled;
                        bool again=false;
                        for (auto& item:items) for (auto& uid:left) if (std::to_string(item.uid)==uid) handled.insert(item.gm_msgid);
                        retry(folder,p.uv,true,0,[&] {
                            const bool repeated=again;
                            again=true;
                            if (!cl->select_rw(trash->raw)) throw Stop("Trash UIDVALIDITY unavailable");
                            for (const auto& entry:gmailHashes) {
                                if (handled.count(entry.first)) continue;
                                auto found=cl->uid_search("X-GM-MSGID "+std::to_string(entry.first));
                                if (found.empty() && repeated) { handled.insert(entry.first); --moved; ++removed; continue; }
                                if (found.size()!=1) { handled.insert(entry.first); ++skipped; continue; }
                                auto copy=cl->fetch(found,"(UID X-GM-MSGID BODY.PEEK[])");
                                if (copy.size()!=1 || copy.front().uid!=found.front() ||
                                    copy.front().gm_msgid!=entry.first || !copy.front().has_body ||
                                    util::sha256_hex(copy.front().body)!=entry.second) { handled.insert(entry.first); ++skipped; continue; }
                                checkPolicy();
                                erase(std::to_string(found.front()));
                                handled.insert(entry.first);
                                --moved;
                                ++removed;
                            }
                            return true;
                        });
                        if (retry(folder,p.uv,true,0,[&]{ return cl->select_rw(folder); })!=p.uv) throw Stop("UIDVALIDITY changed");
                    }
                    report();
                }
            }
            } catch (...) { reasons.write(); throw; }
            reasons.write();
            if (old) { report(true); ctx.update(old); }
        } catch (const jobs::Cancelled&) { throw; }
          catch (const std::exception& e) { ++skipped; ctx.log(std::string("Pulizia IMAP interrotta: ")+e.what()); }
        if (n_exch > 20) ctx.log("... e altri " + std::to_string(n_exch - 20) + " messaggi che Exchange non ha fornito");
        if (n_exch)
            db::run("UPDATE accounts SET last_sync_at=?, last_error=? WHERE id=?", util::now(),
                    std::to_string(n_exch) + " messaggi non forniti da Exchange via IMAP (\"Retrieval using the IMAP4 protocol failed\"): "
                    "controlla che l'accesso IMAP sia attivo per la casella; vengono ritentati a ogni sincronizzazione", acc.id);
        else
            db::run("UPDATE accounts SET sync_cursor=CASE WHEN ? THEN ? ELSE coalesce(sync_cursor,last_sync_at) END,"
                    "last_sync_at=?, last_error=NULL WHERE id=?", !dt_to && !n_err, sync_start,util::now(),acc.id);
    } catch (const jobs::Cancelled&) {
        throw;
    } catch (const std::exception& e) {
        db::run("UPDATE accounts SET last_error=? WHERE id=?", util::truncate_utf8(e.what(), 1000), acc.id);
        throw;
    }
    std::string msg = "nuove " + std::to_string(n_new) + ", già presenti " + std::to_string(n_dup) + ", errori " + std::to_string(n_err);
    if (moved || removed || skipped) {
        if (removed) msg+=" · Eliminate dal server "+std::to_string(removed);
        msg+=" · Cestino IMAP "+std::to_string(moved)+" · Avvisi "+std::to_string(skipped);
        ctx.log(msg);
    }
    return {{{"permanently_deleted",removed},{"moved_to_trash",moved},{"cleanup_skipped",skipped},{"new", n_new}, {"duplicates", n_dup}, {"errors", n_err}}, msg};
}

// ---------------------------------------------------------------- OAuth2 Microsoft (device code)
json ms_device_start(int64_t account_id) {
    (void)account_id;
    if (settings.ms_client_id.empty()) throw std::runtime_error("imposta client_id nella sezione [microsoft] del file MailArchiver.ini");
    json r = http_post_form("https://login.microsoftonline.com/" + settings.ms_tenant + "/oauth2/v2.0/devicecode",
                            "client_id=" + util::url_encode(settings.ms_client_id) + "&scope=" + util::url_encode(MS_SCOPE));
    if (!r.contains("device_code")) throw std::runtime_error(r.value("error_description", r.dump()));
    return r;
}

json ms_device_poll(int64_t account_id, const std::string& device_code) {
    json r = http_post_form("https://login.microsoftonline.com/" + settings.ms_tenant + "/oauth2/v2.0/token",
                            "grant_type=urn:ietf:params:oauth:grant-type:device_code&client_id=" + util::url_encode(settings.ms_client_id) +
                                "&device_code=" + util::url_encode(device_code));
    if (r.contains("access_token")) {
        r["expires_at"] = util::now() + r.value("expires_in", 3600);
        db::run("UPDATE accounts SET oauth_enc=?, auth_type='oauth2_ms' WHERE id=?", util::dpapi_protect(r.dump()), account_id);
        return {{"status", "ok"}};
    }
    std::string err = r.value("error", "");
    if (err == "authorization_pending" || err == "slow_down") return {{"status", "pending"}};
    return {{"status", "error"}, {"error", r.value("error_description", err)}};
}

// ---------------------------------------------------------------- cancellazione dal server delle email archiviate
namespace {

const Folder* trash_folder(const std::vector<Folder>& fs) {
    static const std::set<std::string> names = {"trash", "deleted items", "deleted messages", "posta eliminata", "cestino",
                                                "elementi eliminati", "[gmail]/trash", "[gmail]/cestino"};
    for (auto& f : fs) if (f.flags.count("\\trash")) return &f;
    for (auto& f : fs) {
        std::string l = util::lower(f.name);
        std::string last = l.substr(l.rfind(f.delim.empty() ? "/" : f.delim) == std::string::npos ? 0 : l.rfind(f.delim) + f.delim.size());
        if (names.count(l) || names.count(last)) return &f;
    }
    return nullptr;
}

std::string uidset(const std::vector<int64_t>& v, size_t a, size_t b) {
    std::string s;
    for (size_t i = a; i < b && i < v.size(); i++) { if (i > a) s += ','; s += std::to_string(v[i]); }
    return s;
}

struct Target { int64_t id; std::string msgid, sha; bool purged; };

}  // namespace

std::pair<json, std::string> delete_job(jobs::Ctx& ctx) {
    json p = ctx.params;
    bool dry = p.value("dry_run", true);
    std::string mode = p.value("mode", "trash");
    bool delete_local = p.value("delete_local", false);
    Account acc = load_account(p.at("account_id").get<int64_t>());
    std::string df = p.contains("date_from") && p["date_from"].is_string() ? p["date_from"].get<std::string>() : "";
    std::string dt = p.contains("date_to") && p["date_to"].is_string() ? p["date_to"].get<std::string>() : "";
    std::vector<int64_t> ids;
    if ((p.contains("email_ids") && p["email_ids"].is_array() && !p["email_ids"].empty()) || (p.contains("search") && p["search"].is_object()))
        ids = search::resolve_target_ids(p);
    else if (!df.empty() || !dt.empty()) {
        json crit = {{"date_from", df}, {"date_to", dt}};
        auto a = search::resolve_ids(crit);
        crit["trash"] = true;
        auto b = search::resolve_ids(crit);
        ids = a;
        ids.insert(ids.end(), b.begin(), b.end());
    } else throw std::runtime_error("nessun criterio di selezione");
    std::vector<Target> targets;
    {
        auto s = db::q("SELECT id, coalesce(msgid_norm,''), raw_sha256, purged_at IS NOT NULL FROM emails WHERE id=?");
        for (int64_t id : ids) {
            s.reset();
            s.args(id);
            if (s.step()) targets.push_back({s.i64(0), s.str(1), s.str(2), s.i64(3) != 0});
        }
    }
    ctx.log(std::to_string(targets.size()) + " email archiviate selezionate (modalità " + (dry ? std::string("SIMULAZIONE") : mode) + ")");
    if (targets.empty()) return {{{"matched", 0}, {"folders", json::object()}}, "nessuna email selezionata"};
    int64_t purged = 0;
    for (auto& t : targets) purged += t.purged;
    if (purged) ctx.log(std::to_string(purged) + " email sono nel cestino locale (solo dati): vengono riconosciute tramite Message-ID/hash e cancellate anche dal server");
    // sicurezza: si cancella solo ciò che è ricostruibile integralmente dall'archivio
    if (!dry) {
        std::vector<Target> ok;
        for (size_t i = 0; i < targets.size(); i++) {
            if (!db::scalar("SELECT count(*) FROM stripped_messages WHERE email_id=?",targets[i].id) && (targets[i].purged || store::verify_email(targets[i].id))) ok.push_back(targets[i]);
            else ctx.log("email " + std::to_string(targets[i].id) + " NON verificata: esclusa dalla cancellazione");
            if (i % 200 == 0) ctx.update({}, {}, "verifica integrità archivio " + std::to_string(i) + "/" + std::to_string(targets.size()));
        }
        targets = ok;
    }
    std::map<std::string, std::vector<Target*>> by_msgid;
    std::map<std::string, int64_t> by_sha;
    std::set<int64_t> different, adopted;
    for (auto& t : targets) {
        if (!t.msgid.empty()) by_msgid[t.msgid].push_back(&t);
        else by_sha[t.sha] = t.id;
    }
    struct Known { int64_t email_id; std::string folder; int64_t uv, uid; };
    std::vector<Known> known;
    {
        auto s = db::q("SELECT email_id, folder, coalesce(uidvalidity,0), uid FROM email_locations WHERE account_id=? AND email_id=? "
                       "AND uid IS NOT NULL AND remote_deleted_at IS NULL");
        for (auto& t : targets) {
            s.reset();
            s.args(acc.id, t.id);
            while (s.step()) known.push_back({s.i64(0), s.str(1), s.i64(2), s.i64(3)});
        }
    }
    json result = {{"folders", json::object()}, {"matched", 0}, {"deleted", 0}, {"dry_run", dry}, {"mode", mode},
                   {"delete_local", delete_local}, {"purged_selected", purged}};
    std::set<int64_t> matched_emails;
    int64_t matched_total = 0, deleted_total = 0;
    {
        Client cl(acc);
        cl.connect();
        auto folders = cl.folders();
        const Folder* trash = trash_folder(folders);
        std::vector<Folder> scan;
        const Folder* am = cl.is_gmail() ? all_mail(folders) : nullptr;
        if (am) scan.push_back(*am);
        else
            for (auto& f : folders)
                if (!calendar_folder(acc, f) && !f.flags.count("\\noselect") && !f.flags.count("\\nonexistent") && !(mode == "trash" && trash && f.raw == trash->raw))
                    scan.push_back(f);
        if (!dry && (mode == "trash" || cl.is_gmail()) && !trash)
            throw std::runtime_error("cartella Cestino non trovata sul server: usa la modalità 'definitiva'");
        for (size_t fi = 0; fi < scan.size(); fi++) {
            const std::string step = "Cartella " + std::to_string(fi + 1) + "/" + std::to_string(scan.size()) + ": ";
            auto report = [&](size_t n, size_t of, const char* what, bool force = false) {
                ctx.update(int64_t(std::min(n, of)), int64_t(of), step + std::to_string(n) + "/" + std::to_string(of) + what, force);
            };
            ctx.update(int64_t(fi), int64_t(scan.size()), step + "ricerca delle email sul server", true);
            const Folder& f = scan[fi];
            int64_t uv = cl.select(f.raw);
            std::set<int64_t> cand;
            if (!df.empty() || !dt.empty()) {
                std::string recv, sent;
                int64_t t0;
                if (!df.empty() && util::parse_iso(df, t0)) {
                    recv += "SINCE " + imap_date(t0 - 2 * 86400);
                    sent += "SENTSINCE " + imap_date(t0 - 2 * 86400);
                }
                if (!dt.empty() && util::parse_iso(dt, t0)) {
                    recv += std::string(recv.empty() ? "" : " ") + "BEFORE " + imap_date(t0 + 3 * 86400);
                    sent += std::string(sent.empty() ? "" : " ") + "SENTBEFORE " + imap_date(t0 + 3 * 86400);
                }
                for (auto u : cl.uid_search(recv.empty() ? "ALL" : recv)) cand.insert(u);
                try {
                    for (auto u : cl.uid_search(sent.empty() ? "ALL" : sent)) cand.insert(u);
                } catch (const std::exception& e) {
                    ctx.log(std::string("SENTSINCE non supportato dal server (") + e.what() + "): uso solo la data di ricezione");
                }
            } else if (by_msgid.size() > 150 || !by_sha.empty()) {
                for (auto u : cl.uid_search("ALL")) cand.insert(u);
            } else {
                for (auto& [mid, _] : by_msgid) {
                    std::string q = util::replace_all(mid, "\"", "");
                    auto r = cl.is_gmail() ? cl.uid_search("X-GM-RAW " + quote("rfc822msgid:" + q))
                                           : cl.uid_search("HEADER Message-ID " + quote(q));
                    cand.insert(r.begin(), r.end());
                }
            }
            for (auto& k : known) if (k.folder == f.raw && k.uv == uv) cand.insert(k.uid);
            if (cand.empty()) continue;
            struct Match { int64_t uid, email_id, gm; };
            std::vector<Match> matches;
            std::vector<int64_t> cl_uids(cand.begin(), cand.end());
            std::string items = std::string("(UID BODY.PEEK[HEADER.FIELDS (MESSAGE-ID)]") + (cl.is_gmail() ? " X-GM-MSGID)" : ")");
            size_t seen = 0;
            for (size_t i = 0; i < cl_uids.size(); i += 500) {
                std::vector<int64_t> chunk(cl_uids.begin() + i, cl_uids.begin() + std::min(cl_uids.size(), i + 500));
                for (auto& it : cl.fetch(chunk, items)) {
                    report(seen++, cl_uids.size(), " email confrontate con l’archivio");
                    std::string mid;
                    auto hs = mime::parse_headers(it.body);
                    for (auto& h : hs) if (util::iequals(h.name, "Message-ID")) { mid = mime::normalize_msgid(&h.value); break; }
                    if (!mid.empty()) {
                        auto m = by_msgid.find(mid);
                        if (m == by_msgid.end()) continue;
                        // Message-ID only finds candidates. It is enough by itself just when the
                        // contents were already deleted from the archive on purpose (local trash).
                        std::vector<Target*> active;
                        for (auto* t : m->second) if (!t->purged) active.push_back(t);
                        if (active.empty()) { matches.push_back({it.uid, m->second.front()->id, it.gm_msgid}); continue; }
                        auto full = cl.fetch({it.uid}, "(UID BODY.PEEK[])");
                        if (full.size() != 1 || full[0].uid != it.uid || !full[0].has_body) continue;
                        const auto sha = util::sha256_hex(full[0].body);
                        Target* same = nullptr;
                        for (auto* t : active) if (t->sha == sha) { same = t; break; }
                        for (size_t k = 0; !same && k < active.size(); k++)
                            if (store::adopt_original(active[k]->id, full[0].body, !dry)) {
                                same = active[k];
                                same->sha = sha;
                                adopted.insert(same->id);
                            }
                        if (same) matches.push_back({it.uid, same->id, it.gm_msgid});
                        else for (auto* t : active) different.insert(t->id);
                    } else if (!by_sha.empty()) {
                        auto full = cl.fetch({it.uid}, "(UID BODY.PEEK[])");
                        if (!full.empty() && full[0].has_body) {
                            auto m = by_sha.find(util::sha256_hex(full[0].body));
                            if (m != by_sha.end()) matches.push_back({it.uid, m->second, it.gm_msgid});
                        }
                    }
                }
            }
            if (matches.empty()) continue;
            result["folders"][f.name] = matches.size();
            matched_total += int64_t(matches.size());
            for (auto& m : matches) matched_emails.insert(m.email_id);
            ctx.log(f.name + ": " + std::to_string(matches.size()) + " messaggi corrispondenti all'archivio");
            if (!dry) {
                if (cl.select_rw(f.raw) != uv) throw std::runtime_error("UIDVALIDITY cambiata");
                std::vector<int64_t> uids;
                for (auto& m : matches) uids.push_back(m.uid);
                size_t done = 0;
                report(0, uids.size(), " email tolte dal server", true);
                for (size_t i = 0; i < uids.size(); i += 200) {
                    std::string set = uidset(uids, i, i + 200);
                    if (mode == "trash" || cl.is_gmail()) {
                        if (cl.has_cap("MOVE")) cl.must("UID MOVE " + set + " " + quote(trash->raw));
                        else {
                            cl.must("UID COPY " + set + " " + quote(trash->raw));
                            cl.expunge_uids(set);
                        }
                    } else {
                        cl.expunge_uids(set);
                    }
                    done += std::min<size_t>(200, uids.size() - i);
                    {
                        // Record each batch at once, so cancelling keeps what was already removed.
                        db::Tx tx;
                        auto up = db::q("UPDATE email_locations SET remote_deleted_at=? WHERE account_id=? AND folder=? AND uid=?");
                        for (size_t k = i; k < std::min(uids.size(), i + 200); k++) { up.reset(); up.args(util::now(), acc.id, f.raw, uids[k]).exec(); }
                        tx.commit();
                    }
                    ctx.log(f.name + ": rimossi " + std::to_string(done) + "/" + std::to_string(uids.size()));
                    report(done, uids.size(), " email tolte dal server", true);
                }
                if (cl.is_gmail() && mode == "permanent" && trash) {
                    cl.select_rw(trash->raw);
                    std::vector<int64_t> tuids;
                    size_t looked = 0;
                    for (auto& m : matches) {
                        report(looked++, matches.size(), " email cercate nel cestino");
                        if (m.gm) for (auto u : cl.uid_search("X-GM-MSGID " + std::to_string(m.gm))) tuids.push_back(u);
                    }
                    for (size_t i = 0; i < tuids.size(); i += 200) {
                        report(i, tuids.size(), " email eliminate dal cestino", true);
                        cl.expunge_uids(uidset(tuids, i, i + 200));
                    }
                    ctx.log("Gmail: svuotati " + std::to_string(tuids.size()) + " messaggi dal Cestino");
                }
                deleted_total += int64_t(done);
            }
        }
        ctx.update(int64_t(scan.size()), int64_t(scan.size()), {}, true);
    }
    result["matched"] = matched_total;
    result["deleted"] = deleted_total;
    int64_t found = int64_t(matched_emails.size());
    for (auto id : matched_emails) different.erase(id);
    int64_t not_found = int64_t(targets.size()) - found - int64_t(different.size());
    if (!adopted.empty() && !dry)
        ctx.log(std::to_string(adopted.size()) + " copie Takeout sostituite in archivio con l’originale del server");
    if (!different.empty()) {
        std::vector<std::string> sample;
        for (auto id : different) if (sample.size() < 5) sample.push_back(std::to_string(id));
        ctx.log(std::to_string(different.size()) + " email lasciate sul server, contenuto diverso dalla copia in archivio. ID archivio: " +
                util::join(sample, ", "));
    }
    result["emails_different"] = different.size();
    result["emails_found"] = found;
    result["emails_not_found"] = not_found;
    int64_t local_deleted = 0;
    if (delete_local && !dry && found) {
        std::vector<int64_t> v(matched_emails.begin(), matched_emails.end());
        db::Tx tx;
        local_deleted = archive::delete_emails(v).first;
        tx.commit();
        result["local_deleted"] = local_deleted;
        ctx.log("eliminate definitivamente anche dall'archivio locale: " + std::to_string(local_deleted) + " email");
    }
    std::string msg = std::string(dry ? "Simulazione: " : "") + std::to_string(matched_total) + " messaggi sul server corrispondono a " +
                      std::to_string(found) + " email archiviate; " + std::to_string(not_found) + " non trovate sul server";
    if (!different.empty()) msg += "; " + std::to_string(different.size()) + " con contenuto diverso";
    if (!dry) {
        msg += "; cancellati " + std::to_string(deleted_total);
        if (delete_local) msg += "; eliminate dall'archivio locale " + std::to_string(local_deleted) + " (le non trovate sul server restano)";
    } else if (delete_local) {
        msg += "; con la conferma verranno eliminate per sempre anche dall'archivio locale " + std::to_string(found) + " email";
    }
    if (purged) msg += "; " + std::to_string(purged) + " della selezione sono nel cestino locale";
    return {result, msg};
}

// ---------------------------------------------------------------- OAuth2 Microsoft con il browser (PKCE)
namespace {

struct Pending { int64_t account_id; std::string verifier; int64_t created; std::string status, error; };
std::map<std::string, Pending> g_pending;
std::mutex g_pending_mu;
const int64_t PENDING_TTL = 900;

std::string b64url(const std::string& raw) {
    std::string s = util::b64_encode(raw);
    std::string o;
    for (char c : s) {
        if (c == '+') o += '-';
        else if (c == '/') o += '_';
        else if (c == '=' || c == '\r' || c == '\n') continue;
        else o += c;
    }
    return o;
}

std::string random_token(size_t nbytes) {
    std::string b(nbytes, '\0');
#ifdef _WIN32
    if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&b[0]), ULONG(nbytes), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
        throw std::runtime_error("generatore casuale non disponibile");
#else
    randombytes_buf(b.data(), b.size());
#endif
    return b64url(b);
}

std::string sha256_raw(const std::string& s) {
    std::string h = util::sha256_hex(s), out;
    for (size_t i = 0; i + 1 < h.size(); i += 2) out += char(std::stoi(h.substr(i, 2), nullptr, 16));
    return out;
}

std::string ms_base() { return "https://login.microsoftonline.com/" + settings.ms_tenant + "/oauth2/v2.0"; }

}  // namespace

json ms_browser_start(int64_t account_id, const std::string& login_hint) {
    if (settings.ms_client_id.empty())
        throw std::runtime_error("imposta client_id nella sezione [microsoft] del file MailArchiver.ini e riavvia il programma");
    std::string verifier = random_token(64);
    std::string challenge = b64url(sha256_raw(verifier));
    std::string state = random_token(24);
    {
        std::lock_guard<std::mutex> g(g_pending_mu);
        int64_t now = util::now();
        for (auto it = g_pending.begin(); it != g_pending.end();)
            it = now - it->second.created > PENDING_TTL ? g_pending.erase(it) : std::next(it);
        g_pending[state] = {account_id, verifier, now, "pending", ""};
    }
    // nessun "prompt": come Thunderbird (prompt=select_account può far ripresentare la scelta all'infinito)
    std::string url = ms_base() + "/authorize?client_id=" + util::url_encode(settings.ms_client_id) +
                      "&response_type=code&redirect_uri=" + util::url_encode(settings.ms_redirect_uri) +
                      "&response_mode=query&scope=" + util::url_encode(MS_SCOPE) + "&state=" + state +
                      "&code_challenge=" + challenge + "&code_challenge_method=S256";
    if (!login_hint.empty()) url += "&login_hint=" + util::url_encode(login_hint);
    return {{"auth_url", url}, {"state", state}, {"redirect_uri", settings.ms_redirect_uri}};
}

json ms_browser_status(const std::string& state) {
    std::lock_guard<std::mutex> g(g_pending_mu);
    auto it = g_pending.find(state);
    if (it == g_pending.end()) return {{"status", "unknown"}, {"error", nullptr}};
    return {{"status", it->second.status}, {"error", it->second.error.empty() ? json(nullptr) : json(it->second.error)}};
}

int64_t ms_browser_finish(const std::string& state, const std::string& code, const std::string& error) {
    Pending p;
    {
        std::lock_guard<std::mutex> g(g_pending_mu);
        auto it = g_pending.find(state);
        if (it == g_pending.end() || util::now() - it->second.created > PENDING_TTL)
            throw std::runtime_error("richiesta di autorizzazione sconosciuta o scaduta: riprova dalla pagina Account IMAP");
        if (it->second.status == "done") throw std::runtime_error("autorizzazione già completata");
        p = it->second;
    }
    auto fail = [&](const std::string& e) {
        std::lock_guard<std::mutex> g(g_pending_mu);
        auto it = g_pending.find(state);
        if (it != g_pending.end()) { it->second.status = "error"; it->second.error = e; }
        throw std::runtime_error(e);
    };
    if (!error.empty()) fail(error);
    if (code.empty()) fail("codice di autorizzazione mancante");
    json r;
    try {
        r = http_post_form(ms_base() + "/token",
                           "grant_type=authorization_code&client_id=" + util::url_encode(settings.ms_client_id) + "&code=" +
                               util::url_encode(code) + "&redirect_uri=" + util::url_encode(settings.ms_redirect_uri) +
                               "&code_verifier=" + util::url_encode(p.verifier) + "&scope=" + util::url_encode(MS_SCOPE));
    } catch (const std::exception& e) {
        fail(e.what());
    }
    if (!r.contains("access_token")) fail(r.value("error_description", r.value("error", std::string("errore OAuth"))));
    r["expires_at"] = util::now() + r.value("expires_in", 3600) - 60;
    db::run("UPDATE accounts SET oauth_enc=?, auth_type='oauth2_ms', last_error=NULL WHERE id=?", util::dpapi_protect(r.dump()), p.account_id);
    {
        std::lock_guard<std::mutex> g(g_pending_mu);
        auto it = g_pending.find(state);
        if (it != g_pending.end()) { it->second.status = "done"; it->second.verifier.clear(); }
    }
    return p.account_id;
}

void parse_redirect_url(const std::string& url, std::string& state, std::string& code, std::string& error) {
    std::string u = util::trim(url);
    size_t q = u.find('?');
    std::string qs = q == std::string::npos ? u : u.substr(q + 1);
    size_t h = qs.find('#');
    if (h != std::string::npos) qs = qs.substr(0, h);
    std::string err, desc;
    for (auto& kv : util::split(qs, '&')) {
        size_t e = kv.find('=');
        std::string k = kv.substr(0, e), v = e == std::string::npos ? "" : util::url_decode(util::replace_all(kv.substr(e + 1), "+", " "));
        if (k == "state") state = v;
        else if (k == "code") code = v;
        else if (k == "error") err = v;
        else if (k == "error_description") desc = v;
    }
    error = desc.empty() ? err : desc;
}

}  // namespace imap
