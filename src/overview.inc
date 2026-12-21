    svr.Get("/api/overview",wrap([](const httplib::Request&,httplib::Response& res){
        auto result=db::row("SELECT count(*) AS messages,coalesce(sum(raw_size),0) AS bytes FROM emails WHERE purged_at IS NULL");
        result["months"]=db::rows(R"SQL(SELECT strftime('%Y-%m',date,'unixepoch','localtime') AS period,count(*) AS messages FROM emails WHERE purged_at IS NULL AND date IS NOT NULL GROUP BY 1 ORDER BY 1 DESC LIMIT 12)SQL");
        result["accounts"]=db::rows(R"SQL(SELECT a.id,a.name,count(e.id) AS messages,coalesce(sum(e.raw_size),0) AS bytes FROM accounts a
LEFT JOIN (SELECT DISTINCT account_id,email_id FROM email_locations WHERE account_id IS NOT NULL) l ON a.id=l.account_id
LEFT JOIN emails e ON e.id=l.email_id AND e.purged_at IS NULL GROUP BY a.id,a.name ORDER BY count(e.id) DESC,a.name)SQL");
        result["saved"]=db::scalar(R"SQL(SELECT coalesce(sum((refs.n-1)*b.size),0) FROM (SELECT sha256 AS hash,count(*) AS n FROM email_blobs WHERE sha256 IS NOT NULL GROUP BY sha256 HAVING count(*)>1) refs JOIN blobs b ON b.sha256=refs.hash)SQL");
        send_json(res,result);
    }));
    svr.Get("/api/duplicates",wrap([](const httplib::Request& req,httplib::Response& res){
        auto page=std::max(1,std::stoi(qparam(req,"page","1")));
        send_json(res,db::rows(R"SQL(SELECT MIN(id) AS anchor,MIN(subject) AS subject,from_addr,COUNT(*) AS copies,
       COUNT(DISTINCT raw_sha256) AS variants,SUM(raw_size) AS bytes
       FROM emails WHERE purged_at IS NULL AND msgid_norm IS NOT NULL AND msgid_norm<>''
       GROUP BY msgid_norm,from_addr HAVING COUNT(*)>1
       ORDER BY COUNT(*) DESC,MIN(id) LIMIT 26 OFFSET ?)SQL",int64_t(page-1)*25));
    }));
