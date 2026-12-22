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
        send_json(res,db::rows(R"SQL(SELECT p.email_id,p.path,e.raw_sha256,p.filename,p.size,e.subject FROM parts p JOIN emails e ON e.id=p.email_id
WHERE p.is_attachment AND p.size>0 AND e.purged_at IS NULL ORDER BY p.size DESC,p.id LIMIT 51 OFFSET ?)SQL",int64_t(page-1)*50));
    }));
    svr.Get("/api/smart",wrap([](const httplib::Request&,httplib::Response& res){
        send_json(res,db::rows("SELECT name,criteria FROM smart_folders ORDER BY name"));
    }));
    svr.Post("/api/smart",wrap([](const httplib::Request& req,httplib::Response& res){
        auto b=body(req);
        if(b.contains("replace")){
            db::Tx tx;
            if(!b["replace"].is_array()||!b.contains("previous")||
                db::rows("SELECT name,criteria FROM smart_folders ORDER BY name")!=b["previous"])
                throw HttpError(409,"Reload smart folders");
            db::run("DELETE FROM smart_folders");
            int64_t i=0;
            for(auto& row:b["replace"]){
                auto key=util::trim(row.at("name").get<std::string>());
                if(key.empty()||key.size()>300||!row["criteria"].is_object())throw HttpError(400,"Invalid smart folder");
                row["criteria"]["_order"]=i++;
                db::run("INSERT INTO smart_folders VALUES(?,?)",key,row["criteria"].dump());
            }
            tx.commit();
            send_json(res,json::object());
            return;
        }
        auto name=util::trim(b.value("name",""));
        if(name.empty()||name.size()>300)throw HttpError(400,"Invalid name");
        if(b.value("remove",false))db::run("DELETE FROM smart_folders WHERE name=?",name);
        else if(b["criteria"].is_object())db::run("INSERT INTO smart_folders VALUES(?,?)",name,b["criteria"].dump());
        else throw HttpError(400,"Invalid search");
        send_json(res,json::object());
    }));
    svr.Post("/api/restore-imap",wrap([](const httplib::Request& req,httplib::Response& res){
        auto b=body(req);
        if(b.contains("resume")){
            auto id=b.at("resume").get<int64_t>();
            auto q=db::q("UPDATE jobs SET status='queued',cancel_requested=0,finished_at=NULL WHERE id=? AND type='restore_imap' AND status IN ('cancelled','error') RETURNING id",id);
            if(!q.step())throw HttpError(409,"Cannot resume");
            send_json(res,{{"job_id",id}});
            return;
        }
        if(!b["email_ids"].is_array() && !b["search"].is_object())throw HttpError(400,"Select messages");
        if(b["email_ids"].is_null())b.erase("email_ids");
        if(b["search"].is_null())b.erase("search");
        send_json(res,{{"job_id",jobs::enqueue("restore_imap",b)}});
    }));

    svr.Post("/api/remove-attachment",wrap([](const httplib::Request& req,httplib::Response& res){
        auto b=body(req);
        auto id=b.at("email_id").get<int64_t>();
        auto paths=b.contains("paths")?b.at("paths"):json::array({b.at("path")});
        if(!paths.is_array()||paths.empty())throw HttpError(400,"Select attachments");
        db::Tx tx;
        auto raw=store::load_raw(id);
        auto sha=util::sha256_hex(raw);
        if(b.at("raw_sha256")!=sha||!store::verify_email(id))throw HttpError(409,"Message changed");
        auto root=mime::parse(raw);
        std::map<size_t,size_t,std::greater<size_t>> ranges;
        for(auto& value:paths){
            auto path=value.get<std::string>();
            const mime::Part* target=nullptr;
            root.walk([&](auto& p){if(p.path==path&&p.is_attachment())target=&p;});
            if(path.empty()||!target||!db::scalar("SELECT count(*) FROM parts WHERE email_id=? AND path=? AND is_attachment AND NOT is_body AND extract_status!='running'",id,path))
                throw HttpError(409,"Invalid or busy part");
            ranges[target->start]=target->end-target->start;
            db::run("DELETE FROM parts_fts WHERE rowid IN (SELECT id FROM parts WHERE email_id=? AND path=? AND text_content IS NOT NULL)",id,path);
            db::run("DELETE FROM parts WHERE email_id=? AND path=?",id,path);
            db::run("INSERT INTO parts(email_id,path,content_type,size,extract_status) VALUES(?,?,'application/x-removed',0,'skipped')",id,path);
        }
        for(auto& range:ranges)raw.replace(range.first,range.second,"Content-Type: application/x-removed\r\n\r\n");
        db::run("INSERT INTO stripped_messages VALUES(?,?)",id,sha);
        auto refs=db::rows("SELECT sha256 FROM email_blobs WHERE email_id=?",id);
        auto result=store::store_message(raw,{}, {},false,false,id);
        if(!result.is_new||store::load_raw(id)!=raw)throw HttpError(409,"Cannot rebuild message");
        for(auto& ref:refs)
            db::run("DELETE FROM blobs WHERE sha256=? AND NOT EXISTS (SELECT 1 FROM email_blobs WHERE email_blobs.sha256=blobs.sha256)",ref["sha256"].get<std::string>());
        tx.commit();
        send_json(res,{{"ok",true}});
    }));

    svr.Post("/api/duplicate-plan",wrap([](const httplib::Request& req,httplib::Response& res){
        const std::vector<std::string> orders={"raw_size DESC","attachment_count DESC,raw_size DESC","date DESC NULLS LAST","date ASC NULLS LAST"};
        auto mode=body(req).at("mode").get<int>();
        send_json(res,db::rows(util::replace_all(R"SQL(WITH ranked AS (
 SELECT id,subject,raw_size,
 first_value(id) OVER (PARTITION BY msgid_norm,coalesce(from_addr,'') ORDER BY SORT_KEY,id DESC) AS keeper
 FROM emails WHERE purged_at IS NULL AND msgid_norm IS NOT NULL AND msgid_norm<>''
) SELECT * FROM ranked WHERE id<>keeper ORDER BY keeper,id)SQL","SORT_KEY",orders.at(mode-1))));
    }));

    svr.Post("/api/update-request",wrap([](const httplib::Request& req,httplib::Response& res){
        if(req.get_header_value("Content-Type").find("application/json")!=0||
           req.get_header_value("Sec-Fetch-Site")=="cross-site")throw HttpError(403,"Forbidden");
        auto v=body(req).at("version").get<std::string>();
        auto path=settings.data_dir/"update.request";
        if(v.empty()||v.size()>32||v.find_first_not_of("0123456789.")!=v.npos||fs::is_symlink(path))
            throw HttpError(400,"Invalid version");
        if(!util::write_file(path,v+"\n"))throw HttpError(500,"Update request failed");
        send_json(res,{{"path",util::path_u8(path)}});
    }));
