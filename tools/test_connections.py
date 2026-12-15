"""Loopback-only IMAP integration checks using disposable keys and a synthetic account."""
import base64, hashlib, hmac, json, os, shutil, socket, socketserver, ssl, subprocess, sys
import tempfile, threading, time, urllib.request, urllib.error, sqlite3
from pathlib import Path
from contextlib import ExitStack

b64=lambda b: base64.b64encode(b).decode()
def mac(k,b):
    return hmac.digest(k,b,"sha256")

class IMAP(socketserver.StreamRequestHandler):
    def handle(self):
        sock=self.request
        def tls():
            nonlocal sock
            sock=self.server.ctx.wrap_socket(sock,server_side=True)
        def say(line):
            sock.sendall((line+"\r\n").encode())
        def read():
            data=b""
            while not data.endswith(b"\r\n"):
                x=sock.recv(1)
                if not x: return ""
                data+=x
            return data.decode().strip()
        if self.server.mode=="tls": tls()
        say("* OK local")
        while True:
            line=read()
            if not line: return
            tag,cmd=line.split(" ",1)
            word=cmd.split()[0]
            self.server.cmds.append(word)
            if word=="STARTTLS":
                if self.server.mode!="starttls":
                    say(tag+" NO unavailable")
                    continue
                say(tag+" OK ready")
                tls()
                continue
            if word=="CAPABILITY": say("* CAPABILITY IMAP4rev1 AUTH=SCRAM-SHA-256 AUTH=EXTERNAL STARTTLS")
            elif word=="LIST": say('* LIST () "/" "INBOX"')
            elif word=="EXAMINE": say("* OK [UIDVALIDITY 1] valid")
            elif cmd.startswith("UID SEARCH"):
                self.server.searches.append(cmd)
                if self.server.delay: time.sleep(2)
                say("* SEARCH")
            elif cmd=="AUTHENTICATE EXTERNAL":
                assert sock.getpeercert(binary_form=True)
                say("+ ")
                assert base64.b64decode(read())==b"tester"
            elif cmd=="AUTHENTICATE SCRAM-SHA-256":
                say("+ ")
                first=base64.b64decode(read()).decode()
                assert first.startswith("n,,n=tester,r=")
                salt=b"localsalt"
                server="r="+first.split("r=")[1]+"SERVER,s="+b64(salt)+",i=4096"
                say("+ "+b64(server.encode()))
                final=base64.b64decode(read()).decode()
                msg=(first[3:]+","+server+","+final.split(",p=")[0]).encode()
                key=hashlib.pbkdf2_hmac("sha256",b"fixture",salt,4096)
                client=mac(key,b"Client Key")
                sig=mac(hashlib.sha256(client).digest(),msg)
                assert bytes(a^b for a,b in zip(client,sig))==base64.b64decode(final.split(",p=")[1])
                say("+ "+b64(("v="+b64(mac(mac(key,b"Server Key"),msg))).encode()))
                assert read()==""
            elif word=="LOGIN":
                assert self.server.mode=="none" or isinstance(sock,ssl.SSLSocket)
            else: assert word in ("LOGOUT","CLOSE"),word
            say(tag+" OK done")
            if word=="LOGOUT": return

def run():
    with tempfile.TemporaryDirectory() as tmp,ExitStack() as stack:
        root=Path(tmp)
        def openssl(*args):
            if "--discover" in sys.argv and Path("/fixture").exists():
                for name in ("cert","key","client.p12"):
                    shutil.copyfile("/fixture/"+name,root/name)
                return
            subprocess.run(["openssl",*args],cwd=root,check=True,stderr=subprocess.DEVNULL)
        openssl("req","-newkey","rsa:2048","-nodes","-x509","-subj","/CN=localhost","-days","1",
                "-addext","subjectAltName=IP:127.0.0.1","-keyout","key","-out","cert")
        openssl("pkcs12","-export","-in","cert","-inkey","key","-passout","pass:fixture","-out","client.p12")
        ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.load_cert_chain(root/"cert",root/"key")
        ctx.load_verify_locations(root/"cert")
        ctx.verify_mode=ssl.CERT_OPTIONAL
        def start(mode,port=0):
            s=stack.enter_context(socketserver.ThreadingTCPServer(("127.0.0.1",port),IMAP))
            s.mode=mode;s.ctx=ctx;s.cmds=[];s.searches=[];s.delay=False
            threading.Thread(target=s.serve_forever,daemon=True).start()
            stack.callback(s.shutdown)
            return s
        with socket.socket() as sock:
            sock.bind(("127.0.0.1",0)); port=sock.getsockname()[1]
        (root/"MailArchiver.ini").write_text(f"[generale]\nporta={port}\n")
        exe=shutil.copy2(sys.argv[1],root)
        proc=subprocess.Popen([exe,"--no-browser"],cwd=root,stdout=subprocess.DEVNULL)
        stack.callback(proc.wait,10); stack.callback(proc.terminate)
        def api(path,body=None):
            data=json.dumps(body).encode() if body is not None else None
            req=urllib.request.Request(f"http://127.0.0.1:{port}/api/"+path,data,{"Content-Type":"application/json"})
            with urllib.request.urlopen(req,timeout=15) as r: return json.load(r)
        for t in range(60):
            try: api("config");break
            except OSError: time.sleep(.15)
        def account(s,mode,auth,**params):
            return api("accounts",dict(name=mode+auth+str(len(api("accounts"))),username="tester",password="fixture",host="127.0.0.1",
                 port=s.server_address[1],security=mode,tls_verify=False,auth_type=auth,**params))
        if "--discover" in sys.argv:
            s=start("none",143)
            assert api("accounts/discover",{"host":"127.0.0.1"})==[]
            assert "LOGIN" not in s.cmds
            print("Discovery refuses failed STARTTLS")
            s.mode="starttls"
            tls=start("tls",993)
            options=api("accounts/discover",{"host":"127.0.0.1"})
            assert [(r["port"],r["security"]) for r in options]==[(993,"tls"),(143,"starttls")],options
            assert all("scram" in r["auth"] and "external" in r["auth"] for r in options)
            assert set(s.cmds+tls.cmds)<=set(["CAPABILITY","STARTTLS"])
            print("Discovery TLS + STARTTLS, no credentials OK")
        for mode,auth in [("starttls","password"),("tls","external"),("starttls","scram"),("tls","password")]:
            s=start(mode)
            a=account(s,mode,auth,cert_path=str(root/"client.p12") if auth=="external" else "")
            assert a["security"]==mode and a["auth_type"]==auth and not a["sync_minutes"]
            r=api(f"accounts/{a['id']}/test",{})
            assert r["ok"] and r["folders"]==["INBOX"],(mode,auth,r,s.cmds)
            print(mode,auth,"OK",flush=True)
        s=start("none")
        a=account(s,"starttls","password")
        assert not api(f"accounts/{a['id']}/test",{})["ok"] and "LOGIN" not in s.cmds
        print("No downgrade OK")
        if "--timer" not in sys.argv: return
        servers=[]
        for window in ["all","last","24h","7d","30d"]:
            s=start("none")
            a=account(s,"none","password",sync_minutes=1,sync_range=window)
            assert a["sync_range"]==window
            servers.append(s)
        s.delay=True
        path=f"accounts/{a['id']}/sync"
        api(path,{})
        try: api(path,{})
        except urllib.error.HTTPError as ex: assert ex.code==409
        else: raise AssertionError("overlap")
        time.sleep(3)
        s.delay=False
        for server in servers: server.searches.clear()
        with sqlite3.connect(root/"dati"/"archivio.sqlite") as db:
            db.execute("UPDATE accounts SET next_check=1,last_sync_at=?,sync_cursor=NULL WHERE sync_minutes>0",(int(time.time())-7200,))
        for _ in range(140):
            if all(server.searches for server in servers):break
            time.sleep(.1)
        for server,hours in zip(servers,[0,3,24,168,720]):
            expected="UID SEARCH ALL" if not hours else "UID SEARCH SINCE "+time.strftime("%d-%b-%Y",time.gmtime(time.time()-3600*hours-86400)).lstrip("0")
            assert server.searches==[expected],(server.searches,expected)
        print("Timer, 5 date windows, no overlap OK")
if __name__=="__main__": run()
