// Link with the Light objects except main.o. Uses a private in-memory database.
#include "search.h"
#include <iostream>
int main() {
    db::open(":memory:");
    db::run("CREATE TABLE emails(id INTEGER PRIMARY KEY,purged_at INTEGER)");
    db::run("WITH RECURSIVE seq(id) AS (SELECT 1 UNION ALL SELECT id+1 FROM seq WHERE id<2000003) "
            "INSERT INTO emails(id) SELECT id FROM seq");
    db::run("UPDATE emails SET purged_at=1 WHERE id=2");
    auto criteria=json::object();
    auto ids=search::resolve_target_ids(json{{"search",criteria}});
    if(ids.size()!=2000002 || ids.size()!=size_t(search::count(criteria)) ||
       ids.front()!=1 || ids[1]!=3 || ids.back()!=2000003)return 1;
    std::cout<<ids.size()<<" active IDs, including the last one\n";
}
