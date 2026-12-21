// Included in namespace jobs. Intervals in hours, disk reserve in MiB.
json protection(){
    json p={{"reserve",256},{"keep",3},{"backup",0},{"verify",0},{"limit",100}};
    auto stored=json::parse(db::meta_get("protection","{}"));
    for(auto& item:p.items())if(stored.contains(item.key()))item.value()=stored[item.key()];
    return p;
}
bool low_space(){
    auto reserve=protection().at("reserve").get<uint64_t>()*1048576ULL;
    for(auto path:{settings.data_dir,settings.work_dir,settings.export_dir}){
        while(!path.empty()&&!fs::exists(path)&&path!=path.parent_path())path=path.parent_path();
        if(!path.empty()&&fs::space(path).available<reserve)return true;
    }
    return false;
}
void space_check(){
    if(low_space()) throw std::runtime_error("Spazio insufficiente / Insufficient disk space");
}
static void schedule_checks(){
    auto p=protection();
    for(std::string key:{"backup","verify"}){
        int hours=p.at(key);
        if(!hours)continue;
        std::string type=key=="backup"?"export":"integrity";
        auto now=util::now();
        if(now-std::stoll(db::meta_get("last_"+key,"0"))<hours*3600LL)continue;
        if(db::scalar("SELECT count(*) FROM jobs WHERE type IN ('export','integrity') AND status IN ('queued','running','paused')"))continue;
        enqueue(type,{{"maintenance",true}});
        db::meta_set("last_"+key,std::to_string(now));
    }
}
