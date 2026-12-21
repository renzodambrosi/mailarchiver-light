    svr.Post(R"(/api/jobs/(\d+)/recover)",wrap([](const httplib::Request& req,httplib::Response& res){
        const auto id=id_param(req);
        auto b=body(req);
        auto action=jstr(b,"action");
        if(!b.value("confirm",false))throw HttpError(400,italian(req)?"Conferma richiesta":"Confirmation required");
        db::Tx tx;
        auto row=db::row("SELECT type,params FROM jobs WHERE id=? AND status='held'",id);
        if(row.is_null())throw HttpError(409,italian(req)?"Attività non più sospesa":"Job no longer held");
        auto old=row.at("params");
        json_strip_nulls(old);
        auto type=row.at("type").get<std::string>();
        auto members=db::scalar("SELECT count(*) FROM sync_members WHERE job_id=?",id);
        if(action=="close"){
            db::run("DELETE FROM sync_members WHERE job_id=?",id);
            db::run("UPDATE jobs SET status='cancelled',finished_at=? WHERE id=?",util::now(),id);
        }else if(action=="batch" && members && (type=="import_path" || type=="imap_sync" || type=="deposit")){
            db::run("UPDATE jobs SET status='waiting',params='{}',result=json_object('new',?),cancel_requested=0 WHERE id=?",members,id);
        }else if(action=="restart"){
            json p=json::object();
            if(type=="import_path"){
                auto file=resolve_import(jstr(b,"root"),jstr(b,"path"));
                if(!fs::exists(file))throw HttpError(404,italian(req)?"Sorgente di importazione mancante":"Missing import source");
                p["path"]=util::path_u8(file);
                p["cache_stream"]=old["cache_stream"]==true || old["cache_stream"]==1;
                p["display"]=util::path_u8(file.filename());
                p["vfolder"]=old.value("vfolder","Import/"+util::path_u8(file.filename()));
                p["explicit_vfolder"]=old["explicit_vfolder"]==true || old["explicit_vfolder"]==1;
                if(old.contains("resume") && old["resume"].value("offset",0LL)>0)
                    p["portable_resume"]=old["resume"];
            }else if(type=="imap_sync"){
                int64_t aid=old.value("account_id",int64_t(0));
                if(!db::scalar("SELECT count(*) FROM accounts WHERE id=? AND enabled=1",aid))
                    throw HttpError(409,italian(req)?"Abilita prima l’account IMAP":"Enable the IMAP account first");
                if(db::scalar("SELECT count(*) FROM jobs WHERE status IN ('queued','running','paused','pausing','indexing') AND (json_extract(params,'$.account_id')=? OR json_extract(params,'$.gmail_account_id')=?)",aid,aid))
                    throw HttpError(409,italian(req)?"Account occupato":"Account busy");
                for(auto key:{"account_id","date_from","date_to"})if(old.contains(key))p[key]=old[key];
                p["full"]=old["full"]==true || old["full"]==1;
            }else if(type!="integrity")throw HttpError(400,italian(req)?"Riavvio non supportato":"Unsupported restart");
            db::run("UPDATE jobs SET params=?,status='queued',progress=0,started_at=NULL,finished_at=NULL,result=NULL,cancel_requested=0 WHERE id=?",p.dump(),id);
        }else throw HttpError(400,italian(req)?"Azione non valida":"Invalid action");
        tx.commit();
        send_json(res,{{"ok",true}});
    }));
    svr.Post("/api/tools/check",wrap([](const httplib::Request& req,httplib::Response& res){
        static std::mutex guard;
        std::unique_lock<std::mutex> lock(guard,std::try_to_lock);
        if(!lock)throw HttpError(409,italian(req)?"Verifica già in corso":"Busy");
        json result={{"tika",nullptr},{"office",nullptr}};
        if(settings.tika_port){
            httplib::Client c("127.0.0.1",settings.tika_port);
            c.set_connection_timeout(3,0);
            c.set_read_timeout(8,0);
            auto response=c.Put("/tika",{{"Accept","text/plain"}},std::string("MailArchiverProbe"),"text/plain");
            result["tika"]=bool(response && response->status==200 && response->body.find("MailArchiverProbe")!=std::string::npos);
        }
        if(!settings.office_container.empty()){
            try{
                result["office"]=extract::document_pdf("application/rtf","probe.rtf",R"({\rtf1\ansi Test})").rfind("%PDF",0)==0;
            }catch(...){result["office"]=false;}
        }
        send_json(res,result);
    }));
    svr.Get("/api/protection",wrap([](const httplib::Request&,httplib::Response& res){
        auto p=jobs::protection();
        p["low"]=jobs::low_space();
        p["alerts"]=db::rows("SELECT id,type FROM jobs WHERE status='error' OR json_extract(result,'$.errors')>0 OR json_extract(result,'$.cleanup_skipped')>0 OR message LIKE 'STOP %' ORDER BY id DESC LIMIT 10");
        send_json(res,p);
    }));
    svr.Post("/api/protection",wrap([](const httplib::Request& req,httplib::Response& res){
        auto p=jobs::protection(),b=body(req);
        for(auto& item:p.items()){
            auto v=b[item.key()];
            if(!v.is_number_integer()||v<(item.key()=="keep"||item.key()=="limit"?1:0)||v>1000000)
                throw HttpError(400,"Invalid value");
            item.value()=v;
        }
        db::meta_set("protection",p.dump());
        send_json(res,p);
    }));
