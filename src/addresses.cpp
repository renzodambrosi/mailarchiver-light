#include "addresses.h"
#include "log.h"
#include "mime.h"
#include "util.h"
#include <chrono>
#include <thread>

namespace addresses {
namespace {
class Indexer {
    db::Stmt insert=db::q("INSERT INTO email_addresses(email_id,role,address) VALUES(?,?,ulower(?)) "
                          "ON CONFLICT DO NOTHING");
    void field(int64_t id,int role,const std::string& text) {
        if (text.empty()) return;
        for (const auto& pair:mime::parse_addresses(text)) {
            const auto& addr=pair.second;
            auto at=addr.rfind('@');
            if (at==addr.npos || at==0 || at+1==addr.size() || addr.find_first_of("\r\n<>")!=addr.npos) continue;
            insert.reset();
            insert.args(id,role,addr);
            insert.exec();
            // The same domain may occur in multiple To, Cc and Bcc addresses.
            // The primary key guarantees a single increment per message and role.
            insert.reset();
            auto domain=addr.substr(at+1);
            insert.args(id,role_id(role==1,true),domain);
            insert.exec();
            insert.reset();
            insert.args(id,combined_role(false),addr);
            insert.exec();
            insert.reset();
            insert.args(id,combined_role(true),domain);
            insert.exec();
        }
    }
public:
    void add(int64_t id,const std::string& from,const std::string& to,
             const std::string& cc,const std::string& bcc) {
        field(id,0,from);
        field(id,1,to);
        field(id,1,cc);
        field(id,1,bcc);
    }
};

// The cursor and counts commit together. The upper bound is fixed at upgrade.
// Newly delivered messages are already indexed in their insertion transaction.
bool batch() {
    db::Tx tx;
    int64_t cursor=db::scalar("SELECT cursor FROM address_build");
    int64_t target=db::scalar("SELECT target FROM address_build");
    if (cursor>=target) return false;
    auto rows=db::q("SELECT id,from_addr,to_addrs,cc_addrs,bcc_addrs FROM emails "
                    "WHERE id>? AND id<=? AND purged_at IS NULL ORDER BY id LIMIT 300",cursor,target);
    Indexer index;
    int n=0;
    while (rows.step()) {
        cursor=rows.i64(0);
        index.add(cursor,rows.str(1),rows.str(2),rows.str(3),rows.str(4));
        ++n;
    }
    if (n<300) cursor=target;
    db::run("UPDATE address_build SET cursor=?,processed=processed+?",cursor,n);
    tx.commit();
    return cursor<target;
}
}

void start() {
    db::exec(R"SQL(
CREATE TABLE IF NOT EXISTS address_build(
  singleton INTEGER PRIMARY KEY CHECK(singleton=1),cursor INTEGER,target INTEGER,processed INTEGER
);
INSERT OR IGNORE INTO address_build VALUES(1,0,(SELECT coalesce(max(id),0) FROM emails),0);
CREATE TABLE IF NOT EXISTS email_addresses(
  email_id INTEGER NOT NULL REFERENCES emails(id) ON DELETE CASCADE,
  role INTEGER NOT NULL,address TEXT NOT NULL,PRIMARY KEY(email_id,role,address)
) WITHOUT ROWID;
CREATE INDEX IF NOT EXISTS by_address ON email_addresses(role,address,email_id);
CREATE TABLE IF NOT EXISTS address_counts(
  role INTEGER NOT NULL,address TEXT NOT NULL,n INTEGER NOT NULL,PRIMARY KEY(role,address)
) WITHOUT ROWID;
CREATE INDEX IF NOT EXISTS by_frequency ON address_counts(role,n DESC,address);
CREATE INDEX IF NOT EXISTS by_frequency_asc ON address_counts(role,n,address);
-- Use the closing quote for quoted local parts that themselves contain @.
DROP INDEX IF EXISTS address_domain_members;
CREATE INDEX IF NOT EXISTS address_domain_members_all ON address_counts(
  role,substr(address,CASE WHEN instr(address,'"@')>0 THEN instr(address,'"@')+2
                         ELSE instr(address,'@')+1 END),n DESC,address
) WHERE role IN (0,1,4);
CREATE TRIGGER IF NOT EXISTS address_increment AFTER INSERT ON email_addresses BEGIN
  INSERT INTO address_counts VALUES(new.role,new.address,1)
  ON CONFLICT(role,address) DO UPDATE SET n=n+1;
END;
CREATE TRIGGER IF NOT EXISTS address_decrement AFTER DELETE ON email_addresses BEGIN
  UPDATE address_counts SET n=n-1 WHERE role=old.role AND address=old.address;
  DELETE FROM address_counts WHERE role=old.role AND address=old.address AND n=0;
END;
CREATE TRIGGER IF NOT EXISTS address_purge AFTER UPDATE OF purged_at ON emails
WHEN new.purged_at IS NOT NULL BEGIN
  DELETE FROM email_addresses WHERE email_id=new.id;
END;
)SQL");
    if (db::meta_get("address_combined").empty()) {
        // Also covers a partially built pre-domain archive. Existing mailbox
        // links are idempotent and remain searchable throughout the upgrade.
        db::Tx tx;
        db::exec("UPDATE address_build SET cursor=0,target=(SELECT coalesce(max(id),0) FROM emails),processed=0");
        db::meta_set("address_combined","1");
        tx.commit();
    }
    if (!db::scalar("SELECT cursor<target FROM address_build")) return;
    std::thread([] {
        for (;;) {
            try {
                if (!batch()) return;
                std::this_thread::sleep_for(std::chrono::milliseconds(25));
            } catch (const std::exception& e) {
                LOG("Indice indirizzi: "<<e.what());
                std::this_thread::sleep_for(std::chrono::seconds(10));
            }
        }
    }).detach();
}

void add(int64_t id,const std::string& from,const std::string& to,const std::string& cc,const std::string& bcc) {
    Indexer().add(id,from,to,cc,bcc);
}

db::Stmt Directory::rows(int limit,int64_t offset) const {
    // All four ordering combinations use fixed SQL, including the tie breaker.
    const char* order=alphabetical ? (descending ? "address DESC" : "address ASC")
                                   : (descending ? "n DESC,address ASC" : "n ASC,address ASC");
    if (!domain.empty()) {
        return db::q(std::string(R"SQL(
            SELECT address,n FROM address_counts WHERE role IN (0,1,4) AND role=? AND
            substr(address,CASE WHEN instr(address,'"@')>0 THEN instr(address,'"@')+2
                                ELSE instr(address,'@')+1 END)=ulower(?) ORDER BY )SQL")
            +order+" LIMIT ? OFFSET ?",role,domain,limit,offset);
    }
    return db::q(std::string("SELECT address,n FROM address_counts WHERE role=? AND "
                             "(?='' OR instr(address,ulower(?))>0) ORDER BY ")+order+" LIMIT ? OFFSET ?",
                 role,query,query,limit,offset);
}

json Directory::list(int page) const {
    constexpr int size=50;
    auto status=db::row("SELECT cursor,target,processed FROM address_build");
    auto cursor=rows(size+1,int64_t(page-1)*size);
    json rows=json::array();
    while (cursor.step()) rows.push_back(cursor.row_json());
    bool more=rows.size()>size;
    if (more) rows.erase(size_t(size));
    return {{"items",rows},{"more",more},{"page",page},{"index",status}};
}
}
