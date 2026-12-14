// iconv: conversione dei corpi MIME e delle proprietà MAPI.
std::string to_utf8(std::string_view data, std::string_view charset) {
    if(data.empty()) return {};
    auto cs=lower(trim(charset));
    if(cs.size()>1 && cs.front()=='"' && cs.back()=='"') cs=cs.substr(1,cs.size()-2);
    if(cs.empty() || cs=="utf8" || cs=="utf-8" || cs=="us-ascii"){
        if(valid_utf8(data)) return std::string(data);
        cs="cp1252";
    }
    if(cs=="iso-8859-1" || cs=="latin1" || cs.find('/')!=std::string::npos) cs="cp1252";
    if(istarts(cs,"windows-")) cs="cp"+cs.substr(8);
    iconv_t cd=iconv_open("UTF-8",cs.c_str());
    if(cd==(iconv_t)-1){
        if(valid_utf8(data)) return std::string(data);
        cd=iconv_open("UTF-8","CP1252");
        if(cd==(iconv_t)-1) return sanitize_utf8(data);
    }
    std::string out;
    char* src=const_cast<char*>(data.data());
    size_t left=data.size();
    while(left){
        char buf[8192], *dest=buf;
        size_t free=sizeof buf;
        auto rc=iconv(cd,&src,&left,&dest,&free);
        int error=errno;
        out.append(buf,dest-buf);
        if(rc==(size_t)-1 && error!=E2BIG && left){
            out+="�"; ++src; --left;
        }
    }
    iconv_close(cd);
    return out;
}
