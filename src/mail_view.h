#pragma once
#include "platform.h"
#include "config.h"
#include "db.h"
#include "mime.h"
#include "miniz.h"
#include "util.h"
#include <fstream>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#include <fcntl.h>
#endif
namespace store {
using json=nlohmann::json;
// File-backed MIME view. Keep the spool alive until httplib releases its provider.
struct MailView {
    util::TempDir temp{settings.work_dir};
    std::string_view view;
    ~MailView(){
        if(view.empty())return;
#ifdef _WIN32
        UnmapViewOfFile(view.data());
#else
        munmap(const_cast<char*>(view.data()),view.size());
#endif
    }

    void map_file(const fs::path& path) {
        size_t length=fs::file_size(path);
        if(!length)throw std::runtime_error("Empty message");
#ifdef _WIN32
        HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
        if(file==INVALID_HANDLE_VALUE)throw std::runtime_error("Open spool");
        HANDLE mapping=CreateFileMappingW(file,nullptr,PAGE_READONLY,0,0,nullptr);
        CloseHandle(file);
        if(!mapping)throw std::runtime_error("Map spool");
        auto data=MapViewOfFile(mapping,FILE_MAP_READ,0,0,length);
        CloseHandle(mapping);
        if(!data)throw std::runtime_error("Map view");
#else
        int fd=open(path.c_str(),O_RDONLY);
        if(fd<0)throw std::runtime_error("Open spool");
        auto data=mmap(nullptr,length,PROT_READ,MAP_PRIVATE,fd,0);
        close(fd);
        if(data==MAP_FAILED)throw std::runtime_error("Map spool");
#endif
        view={static_cast<const char*>(data),length};
    }

    explicit MailView(int64_t id){
        auto path=temp.path/"message";
        std::ofstream out(path,std::ios::binary);
        out.exceptions(std::ios::failbit|std::ios::badbit);
        auto meta=db::q("SELECT raw_size,segs FROM emails WHERE id=? AND purged_at IS NULL",id);
        if(!meta.step())throw std::runtime_error("Email not found");
        const auto size=meta.i64(0);
        auto segments=meta.null(1)?json::array():json::parse(meta.str(1));
        size_t pos=0, index=0;
        auto consume=[&](std::string_view chunk){
            while(index<segments.size() && segments[index].at("o").get<size_t>()<=pos+chunk.size()){
                auto& seg=segments[index++];
                auto delta=seg.at("o").get<size_t>()-pos;
                if(delta>chunk.size())throw std::runtime_error("Invalid segment");
                out<<chunk.substr(0,delta);
                chunk.remove_prefix(delta);
                pos+=delta;
                auto hash=seg.at("h").get<std::string>();
                auto width=seg.at("l").get<size_t>();
                if(!width)throw std::runtime_error("Invalid base64 width");
                auto eol=seg.at("e").get<std::string>();
                size_t col=0;
                for(int64_t start=1;;){
                    auto query=db::q("SELECT substr(data,?,196608) FROM blobs WHERE sha256=?",start,hash);
                    if(!query.step())throw std::runtime_error("Missing blob");
                    auto bytes=query.blob(0);
                    if(bytes.empty())break;
                    start+=bytes.size();
                    auto encoded=util::b64_encode(bytes);
                    std::string_view remaining(encoded);
                    while(!remaining.empty()){
                        if(col==width){out<<eol;col=0;}
                        auto n=std::min(width-col,remaining.size());
                        out<<remaining.substr(0,n);
                        remaining.remove_prefix(n);
                        col+=n;
                    }
                }
                out<<seg.value("s","");
            }
            out<<chunk;
            pos+=chunk.size();
        };
        mz_stream z{};
        if(mz_inflateInit(&z)!=MZ_OK)throw std::runtime_error("Inflate");
        struct Guard {mz_stream* z; ~Guard(){mz_inflateEnd(z);}} guard{&z};
        std::vector<unsigned char> data(262144);
        std::string input;
        int64_t cursor=1;
        for(;;){
            if(!z.avail_in){
                auto q=db::q("SELECT substr(skel,?,262144) FROM emails WHERE id=?",cursor,id);
                if(!q.step())throw std::runtime_error("Missing skeleton");
                input=q.blob(0);cursor+=input.size();
                z.next_in=reinterpret_cast<const unsigned char*>(input.data());
                z.avail_in=input.size();
            }
            z.next_out=data.data();z.avail_out=data.size();
            int rc=mz_inflate(&z,MZ_NO_FLUSH);
            consume({reinterpret_cast<char*>(data.data()),data.size()-z.avail_out});
            if(rc==MZ_STREAM_END)break;
            if(rc!=MZ_OK || z.total_out>uint64_t(size))throw std::runtime_error("Invalid compressed message");
        }
        out.close();
        if(fs::file_size(path)!=uint64_t(size) || index!=segments.size())throw std::runtime_error("Invalid message length");
        map_file(path);
    }

    MailView(std::string_view encoded,const std::string& cte){
        auto path=temp.path/"decoded";
        std::ofstream out(path,std::ios::binary);
        out.exceptions(std::ios::failbit|std::ios::badbit);
        std::string buf;
        if(cte!="base64"){
            while(!encoded.empty()){
                size_t size=std::min<size_t>(encoded.size(),262144);
                if(size<encoded.size()){
                    if(cte=="quoted-printable"){
                        if(encoded[size-1]=='=')--size;
                        else if(encoded[size-2]=='=')size-=2;
                    }else{
                        size=encoded.substr(0,size).rfind('\n');
                        if(size==encoded.npos)throw std::runtime_error("Invalid uuencode line");
                        ++size;
                    }
                }
                out<<mime::decode_body(encoded.substr(0,size),cte);
                encoded.remove_prefix(size);
            }
        }else for(char c:encoded){
            if(c==' '||c=='\t'||c=='\r'||c=='\n')continue;
            buf+=c;
            if(buf.size()==262144){out<<util::b64_decode(buf);buf.clear();}
        }
        if(!buf.empty())out<<util::b64_decode(buf);
        out.close();
        if(fs::file_size(path))map_file(path);
    }
};
}
