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

    svr.Get("/api/largest",wrap([](const httplib::Request& req,httplib::Response& res){
        int page=std::max(1,std::stoi(qparam(req,"page","1")));
        send_json(res,db::rows(R"SQL(SELECT p.email_id,p.filename,p.size,e.subject FROM parts p JOIN emails e ON e.id=p.email_id
WHERE p.is_attachment AND p.size>0 AND e.purged_at IS NULL ORDER BY p.size DESC,p.id LIMIT 51 OFFSET ?)SQL",int64_t(page-1)*50));
    }));
    svr.Get("/api/smart",wrap([](const httplib::Request&,httplib::Response& res){
        send_json(res,db::rows("SELECT name,criteria FROM smart_folders ORDER BY name"));
    }));
    svr.Post("/api/smart",wrap([](const httplib::Request& req,httplib::Response& res){
        auto b=body(req);
        auto name=util::trim(b.value("name",""));
        if(name.empty()||name.size()>300)throw HttpError(400,"Invalid name");
        if(b.value("remove",false))db::run("DELETE FROM smart_folders WHERE name=?",name);
        else if(b["criteria"].is_object())db::run("INSERT INTO smart_folders VALUES(?,?)",name,b["criteria"].dump());
        else throw HttpError(400,"Invalid search");
        send_json(res,json::object());
    }));
    svr.Post("/api/restore-imap",wrap([](const httplib::Request& req,httplib::Response& res){
        auto b=body(req);
        if(!b["email_ids"].is_array() && !b["search"].is_object())throw HttpError(400,"Select messages");
        if(b["email_ids"].is_null())b.erase("email_ids");
        if(b["search"].is_null())b.erase("search");
        send_json(res,{{"job_id",jobs::enqueue("restore_imap",b)}});
    }));
