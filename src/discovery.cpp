#include "platform.h"
#include "imap.h"
#include "util.h"
#ifdef _WIN32
#include <winsock2.h>
#include <windows.h>
#include <windns.h>
#else
#include <arpa/nameser.h>
#include <resolv.h>
#endif
#include <curl/curl.h>
#include "re2/re2.h"
#include <algorithm>
#include <set>
#include <tuple>

namespace imap {
namespace {
bool hostname(const std::string& value) {
    if (value.empty() || value.size()>253 || value.find('.')==std::string::npos ||
        value.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-.")!=std::string::npos ||
        value.find("..")!=std::string::npos || value.front()=='.' || value.back()=='.') return false;
    for (auto& label:util::split(value,'.'))
        if (label.empty() || label.size()>63 || label.front()=='-' || label.back()=='-') return false;
    return value.substr(value.rfind('.')+1).find_first_not_of("0123456789")!=std::string::npos;
}

struct Record { int priority,port; std::string host; };
std::vector<Record> lookup(const std::string& name,bool mx) {
    std::vector<Record> records;
    auto add=[&](int priority,int port,std::string host) {
        host=util::lower(host);
        if (!host.empty() && host.back()=='.') host.pop_back();
        if (hostname(host)) records.push_back({priority,port,host});
    };
#ifdef _WIN32
    PDNS_RECORDA answer=nullptr;
    WORD type=mx?DNS_TYPE_MX:DNS_TYPE_SRV;
    if (DnsQuery_A(name.c_str(),type,DNS_QUERY_STANDARD,nullptr,&answer,nullptr)==0) {
        for(auto r=answer;r;r=r->pNext) {
            if (r->wType!=type || r->Flags.S.Section!=DnsSectionAnswer) continue;
            if (mx) add(r->Data.MX.wPreference,0,r->Data.MX.pNameExchange);
            else add(r->Data.SRV.wPriority,r->Data.SRV.wPort,r->Data.SRV.pNameTarget);
        }
        DnsRecordListFree(answer,DnsFreeRecordList);
    }
#else
    unsigned char buf[16384];
    int type=mx?ns_t_mx:ns_t_srv;
    int n=res_query(name.c_str(),ns_c_in,type,buf,sizeof buf);
    ns_msg answer;
    if (n>0 && n<=int(sizeof buf) && ns_initparse(buf,n,&answer)==0) {
        for(int i=0;i<ns_msg_count(answer,ns_s_an);++i) {
            ns_rr rr;
            if (ns_parserr(&answer,ns_s_an,i,&rr)!=0 || ns_rr_type(rr)!=type) continue;
            int skip=mx?2:6;
            if (ns_rr_rdlen(rr)<=skip) continue;
            auto data=ns_rr_rdata(rr);
            char target[NS_MAXDNAME];
            if (dn_expand(buf,buf+n,data+skip,target,sizeof target)>0)
                add(ns_get16(data),mx?0:ns_get16(data+4),target);
        }
    }
#endif
    std::stable_sort(records.begin(),records.end(),[](auto& a,auto& b){return a.priority<b.priority;});
    return records;
}

std::string download(const std::string& url) {
    std::unique_ptr<CURL,decltype(&curl_easy_cleanup)> c(curl_easy_init(),curl_easy_cleanup);
    if (!c) return {};
    std::string data;
    curl_easy_setopt(c.get(),CURLOPT_URL,url.c_str());
    curl_easy_setopt(c.get(),CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(c.get(),CURLOPT_TIMEOUT,5L);
    curl_easy_setopt(c.get(),CURLOPT_CONNECTTIMEOUT,3L);
    curl_easy_setopt(c.get(),CURLOPT_MAXFILESIZE,262144L);
    curl_easy_setopt(c.get(),CURLOPT_USERAGENT,"MailArchiver-Light/" APP_VERSION);
    curl_easy_setopt(c.get(),CURLOPT_WRITEDATA,&data);
    curl_easy_setopt(c.get(),CURLOPT_WRITEFUNCTION,+[](char* p,size_t size,size_t count,void* out)->size_t{
        auto& text=*static_cast<std::string*>(out);
        if (text.size()+size*count>262144) return 0;
        text.append(p,size*count);
        return size*count;
    });
    if (curl_easy_perform(c.get())!=CURLE_OK) return {};
    long status=0;
    curl_easy_getinfo(c.get(),CURLINFO_RESPONSE_CODE,&status);
    return status==200?data:"";
}

struct Suggestions {
    json options=json::array();
    std::set<std::tuple<std::string,int,std::string>> seen;
    void add(std::string host,int port,std::string security,std::string source,json auth=json::array({"password"}),bool local=false) {
        host=util::lower(util::trim(host));
        if (!hostname(host) || port<1 || port>65535 || options.size()>=12 || !seen.emplace(host,port,security).second) return;
        auto provider=host=="imap.gmail.com"?"gmail":host=="outlook.office365.com"?"office365":"generic";
        if (host=="outlook.office365.com") auth=json::array({"oauth2_ms"});
        options.push_back({{"host",host},{"port",port},{"security",security},{"auth",auth},{"source",source},
                           {"provider",provider},{"localpart",local}});
    }
    void preset(const std::string& domain,const std::string& source,bool mx=false) {
        auto match=[&](const std::string& d){return domain==d || (mx && util::iends(domain,"."+d));};
        if (match("gmail.com") || match("googlemail.com") || (mx && match("google.com"))) add("imap.gmail.com",993,"tls",source);
        else if (match("outlook.com") || match("hotmail.com") || match("live.com") || match("msn.com") ||
                 (mx && match("protection.outlook.com"))) add("outlook.office365.com",993,"tls",source);
        else if (match("icloud.com") || match("me.com") || match("mac.com")) add("imap.mail.me.com",993,"tls",source);
        else if (match("yahoo.com") || match("yahoo.it")) add("imap.mail.yahoo.com",993,"tls",source);
    }
    // Read only literal IMAP fields. No external entities, scripts, or URLs from XML.
    void config(std::string xml,const std::string& domain,const std::string& source) {
        if (xml.empty() || xml.find("<!DOCTYPE")!=std::string::npos) return;
        RE2::GlobalReplace(&xml,RE2("(?s)<!--.*?-->"),"");
        static const RE2 incoming(R"xml((?is)<incomingServer\s+[^>]*\btype\s*=\s*["']imap["'][^>]*>(.*?)</incomingServer\s*>)xml");
        re2::StringPiece rest(xml);
        std::string block;
        while (options.size()<12 && RE2::FindAndConsume(&rest,incoming,&block)) {
            auto field=[&](const std::string& tag){
                std::string value;
                RE2::PartialMatch(block,RE2("(?i)<"+tag+">([^<]*)</"+tag+">"),&value);
                return util::trim(value);
            };
            auto sec=util::lower(field("socketType")),port=field("port");
            if ((sec!="ssl" && sec!="starttls") || port.empty() || port.size()>5 || port.find_first_not_of("0123456789")!=std::string::npos) continue;
            auto host=util::replace_all(field("hostname"),"%EMAILDOMAIN%",domain);
            json methods=json::array();
            if (field("authentication")=="SCRAM-SHA-256") methods.push_back("scram");
            methods.push_back("password");
            add(host,std::stoi(port),sec=="ssl"?"tls":"starttls",source,methods,field("username")=="%EMAILLOCALPART%");
        }
    }
};
}

json discover_domain(const std::string& domain) {
    if (!hostname(domain)) throw std::runtime_error("server o porta non validi");
    Suggestions s;
    s.preset(domain,"Mail Archiver");
    if (!s.options.empty()) return s.options;
    if (!util::iends(domain,".local") && !util::iends(domain,".localhost") && !util::iends(domain,".internal")) {
        s.config(download("https://autoconfig."+domain+"/mail/config-v1.1.xml"),domain,"Autoconfig");
        if (s.options.empty()) s.config(download("https://"+domain+"/.well-known/autoconfig/mail/config-v1.1.xml"),domain,"Autoconfig");
        if (s.options.empty()) s.config(download("https://autoconfig.thunderbird.net/v1.1/"+domain),domain,"Thunderbird ISPDB");
    }
    if (s.options.empty()) {
        for (auto& r:lookup("_imaps._tcp."+domain,false)) s.add(r.host,r.port,"tls","DNS SRV");
        for (auto& r:lookup("_imap._tcp."+domain,false)) s.add(r.host,r.port,"starttls","DNS SRV");
    }
    if (s.options.empty()) {
        for (auto& r:lookup(domain,true)) s.preset(r.host,"DNS MX",true);
    }
    if (!s.options.empty()) return s.options;
    // A mail exchanger is not necessarily an IMAP host. Verify conventional names.
    for (auto prefix:{"imap.","mail."}) {
        auto found=discover(prefix+domain);
        if (found.empty()) continue;
        for (auto& item:found) { item["source"]="IMAP"; item["provider"]="generic"; }
        return found;
    }
    return json::array();
}
}  // namespace imap
