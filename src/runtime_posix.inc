// Chiave indipendente dal DB. Non rigenerarla durante la decifratura.
static std::string load_key(bool create) {
    static std::mutex guard;
    std::lock_guard<std::mutex> lock(guard);
    auto path=settings.data_dir/"credentials.key";
    std::string key(crypto_secretbox_KEYBYTES,0);
    int fd=open(path.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
    if(fd<0 && errno==ENOENT && create){
        randombytes_buf(key.data(),key.size());
        fd=open(path.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
        if(fd<0) throw std::runtime_error("Creazione credentials.key fallita");
        bool ok=write(fd,key.data(),key.size())==ssize_t(key.size()) && fsync(fd)==0;
        close(fd);
        if(ok) return key;
    } else if(fd>=0){
        struct stat st{};
        bool ok=!fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_uid==getuid() &&
            !(st.st_mode&077) && st.st_size==off_t(key.size()) &&
            read(fd,key.data(),key.size())==ssize_t(key.size());
        close(fd);
        if(ok) return key;
    }
    throw std::runtime_error("Verifica dati/credentials.key e permessi 0600");
}
std::string dpapi_protect(std::string_view plain){
    auto key=load_key(true);
    std::string data(crypto_secretbox_NONCEBYTES+crypto_secretbox_MACBYTES+plain.size(),0);
    auto p=reinterpret_cast<unsigned char*>(data.data());
    randombytes_buf(p,crypto_secretbox_NONCEBYTES);
    crypto_secretbox_easy(p+crypto_secretbox_NONCEBYTES,(const unsigned char*)plain.data(),
                          plain.size(),p,(const unsigned char*)key.data());
    sodium_memzero(key.data(),key.size());
    return "sb1:"+b64_encode(data);
}
std::string dpapi_unprotect(std::string_view encoded){
    if(encoded.substr(0,4)!="sb1:") throw std::runtime_error("Reinserire le credenziali di Windows");
    auto data=b64_decode(encoded.substr(4));
    if(data.size()<crypto_secretbox_NONCEBYTES+crypto_secretbox_MACBYTES)
        throw std::runtime_error("Credenziali incomplete");
    auto key=load_key(false);
    auto p=reinterpret_cast<unsigned char*>(data.data());
    std::string plain(data.size()-crypto_secretbox_NONCEBYTES-crypto_secretbox_MACBYTES,0);
    int rc=crypto_secretbox_open_easy((unsigned char*)plain.data(),p+crypto_secretbox_NONCEBYTES,
        data.size()-crypto_secretbox_NONCEBYTES,p,(const unsigned char*)key.data());
    sodium_memzero(key.data(),key.size());
    if(rc) throw std::runtime_error("Chiave errata o credenziali danneggiate");
    return plain;
}
fs::path exe_dir(){
#ifdef __APPLE__
    uint32_t size=0;
    _NSGetExecutablePath(nullptr,&size);
    std::vector<char> path(size);
    if(_NSGetExecutablePath(path.data(),&size)) throw std::runtime_error("Percorso eseguibile");
    return fs::canonical(path.data()).parent_path();
#else
    return fs::canonical("/proc/self/exe").parent_path();
#endif
}

// Niente shell: percorsi e nomi dei file sono argomenti distinti.
int run_process(const std::vector<std::string>& args,std::string& out,int timeout_sec,
                size_t max_out,const fs::path& cwd,const std::function<bool()>& stop){
    using namespace std::chrono;
    out.clear();
    if(args.empty()) return -1;
    std::vector<char*> argv;
    for(auto& a:args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    int fds[2];
    if(pipe(fds)) return -1;
    for(int fd:fds) fcntl(fd,F_SETFD,FD_CLOEXEC);
    auto pid=fork();
    if(!pid){
        setpgid(0,0);
        close(fds[0]);
        dup2(fds[1],STDOUT_FILENO);
        close(fds[1]);
        if(!cwd.empty() && chdir(cwd.c_str())) _exit(126);
        execv(argv[0],argv.data());
        _exit(127);
    }
    close(fds[1]);
    if(pid<0){close(fds[0]); return -1;}
    setpgid(pid,pid);
    fcntl(fds[0],F_SETFL,O_NONBLOCK);
    auto deadline=steady_clock::now()+seconds(timeout_sec);
    int status=0;
    pollfd r{fds[0],POLLIN,0};
    bool done=false;
    for(;;){
        char buf[16384];
        auto n=read(r.fd,buf,sizeof buf);
        if(n>0 && out.size()<max_out) out.append(buf,std::min(size_t(n),max_out-out.size()));
        if(done && n<=0) break;
        if(!done){
            auto ret=waitpid(pid,&status,WNOHANG);
            if(ret<0 && errno!=EINTR){close(r.fd);return -1;}
            done=ret==pid;
        }
        if((stop && stop()) || (timeout_sec>0 && steady_clock::now()>=deadline)){
            if(!done){
                kill(-pid,SIGKILL);
                while(waitpid(pid,&status,0)<0 && errno==EINTR){}
            }
            close(r.fd);
            return -2;
        }
        if(!done && n<0) poll(&r,1,50);
        if(!done && n==0) usleep(10000);
    }
    close(r.fd);
    return WIFEXITED(status)?WEXITSTATUS(status):-1;
}
