"""Dashboard and attachment query checks on a disposable portable profile."""
import json,shutil,socket,sqlite3,subprocess,sys,tempfile,time
from pathlib import Path
from urllib.request import Request,urlopen
from urllib.error import HTTPError

with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    exe=shutil.copy2(sys.argv[1],root)
    with socket.socket() as sock:
        sock.bind(("127.0.0.1",0))
        port=sock.getsockname()[1]
    (root/"MailArchiver.ini").write_text(f"[generale]\nporta={port}\ndeduplica=hash\n")
    folder=root/"importa"
    folder.mkdir()
    def api(path,body=None):
        data=json.dumps(body).encode() if body is not None else None
        req=Request(f"http://127.0.0.1:{port}/api/"+path,data,{"Content-Type":"application/json"})
        with urlopen(req,timeout=20) as r:return json.load(r)
    def start():
        global proc
        proc=subprocess.Popen([exe,"--no-browser"],cwd=root)
        for _ in range(100):
            try:return api("accounts")
            except OSError:time.sleep(.15)
        raise AssertionError("startup")
    def done(j):
        for _ in range(1200):
            row=api(f"jobs/{j}")
            assert row["status"]!="error",row["message"]
            if row["status"]=="done":return row["result"]
            time.sleep(.15)
        raise AssertionError("timeout")
    try:
        start()
        expected=3
        def submit(path):
            return api("import/path",dict(root="i",path=path.name))["job_id"]
        from email.message import EmailMessage
        for i in range(3):
            msg=EmailMessage()
            msg["From"]="source@example.test"
            msg["Message-ID"]="<shared@example.test>"
            if i==2:
                msg.replace_header("From","other@example.test")
            msg["Subject"]=f"Report {i}"
            msg["Date"]="Sat, 1 Jan 2022 12:00:00 +0000"
            msg.set_content(f"Test {i}")
            msg.add_attachment(b"a"*8192,maintype="text",subtype="plain",filename="data.TxT")
            path=folder/f"report{i}.eml"
            path.write_bytes(msg.as_bytes())
            done(submit(path))
        data=api("overview")
        assert data["messages"]==expected and data["months"][0]["messages"]==expected,data
        assert data["saved"]>=8192 and data["bytes"]>=expected*8192,data
        assert api("stats")["db_bytes"]>0
        def matches(field,value):
            return api("search",dict(adv=[dict(field=field,value=value,op="AND")]))["total"]
        for field,value,count in [("extension",".txt",expected),("extension","TXT",expected),
                                  ("extension","xt",0),("mime","Text/Plain",expected),("mime","image/jpeg",0)]:
            assert matches(field,value)==count,(field,value)
        groups=api("duplicates")
        if expected==3:
            assert len(groups)==1 and groups[0]["copies"]==groups[0]["variants"]==2,groups
            assert matches("duplicate_of",str(groups[0]["anchor"]))==2
            assert not api("duplicates?page=2")
        else:
            assert not groups,groups
        for field,value,count in [("message_min","1",expected),("message_max","1",0),
                                  ("part_min","8",expected),("part_max","7",0)]:
            assert matches(field,value)==count,(field,value)
        largest=api("largest")
        assert len(largest)==expected and largest[0]["size"]==8192
        api("smart",{"name":"Reports","criteria":{"adv":[{"field":"extension","value":"txt"}]}})
        assert api("smart")[0]["name"]=="Reports"
        api("smart",dict(previous=api("smart"),replace=[dict(name="Work/Reports",criteria=dict(q="Report"))]))
        assert api("smart")[0]["criteria"]["_order"]==0
        api("smart",dict(previous=api("smart"),replace=[dict(name="Reports",criteria={})]))
        api("smart",{"name":"Reports","remove":True})
        assert not api("smart")
        for i in range(2):
            msg=EmailMessage()
            msg["From"]="reply@example.test"
            msg["Message-ID"]=f"<reply{i}@example.test>"
            msg["References"]="<shared@example.test>" if not i else "<reply0@example.test>"
            msg.set_content("Test")
            path=folder/f"reply{i}.eml"
            path.write_bytes(msg.as_bytes())
            done(submit(path))
        assert matches("thread",str(largest[0]["email_id"]))==expected+2
        import threading,socketserver
        received=[]
        created=[]
        aborted=[]
        commands=[]
        class Box(socketserver.StreamRequestHandler):
            def handle(self):
                self.wfile.write(b"* OK ready\r\n")
                while line:=self.rfile.readline():
                    tag,cmd=line.split(b" ",1)
                    if cmd.startswith(b"CAPABILITY"):self.wfile.write(b"* CAPABILITY IMAP4rev1\r\n")
                    if cmd.startswith(b"LIST"):self.wfile.write(b'* LIST () "/" "INBOX"\r\n')
                    if cmd.startswith(b"CREATE"):created.append(cmd)
                    if cmd.startswith(b"UID SEARCH") and received:
                        uids=" ".join(str(i+1) for i in range(len(received)))
                        self.wfile.write(f"* SEARCH {uids}\r\n".encode())
                    if cmd.startswith(b"UID FETCH"):
                        uid=int(cmd.split()[2])
                        raw=received[uid-1]
                        if created:
                            raw=b"Received: by relay\r\n"+raw.replace(b"\r\n",b"\n").replace(b"\n",b"\r\n")
                        self.wfile.write(f"* {uid} FETCH (UID {uid} BODY[] {{{len(raw)}}}\r\n".encode()+raw+b")\r\n")
                    if cmd.startswith(b"APPEND"):
                        if len(received)==1 and not aborted:
                            aborted.append(True)
                            self.wfile.write(tag+b" NO interruption\r\n")
                            continue
                        commands.append(cmd)
                        self.wfile.write(b"+ ready\r\n")
                        received.append(self.rfile.read(int(cmd.split(b"{")[-1].split(b"}")[0])))
                        assert self.rfile.read(2)==b"\r\n"
                    self.wfile.write(tag+b" OK done\r\n")
                    if cmd.startswith(b"LOGOUT"):break
        with socketserver.ThreadingTCPServer(("127.0.0.1",0),Box) as box:
            threading.Thread(target=box.serve_forever,daemon=True).start()
            a=api("accounts",dict(name="Target",username="test",password="demo",host="127.0.0.1",
                port=box.server_address[1],security="none",auth_type="password",enabled=False))
            job=api("restore-imap",dict(search={},account_id=a["id"],folder="INBOX"))
            for _ in range(120):
                if api(f"jobs/{job['job_id']}")["status"]=="error":break
                time.sleep(.1)
            assert aborted
            api("restore-imap",dict(resume=job["job_id"]))
            done(job["job_id"])
            assert any(b"01-Jan-2022 12:00:00 +0000" in cmd for cmd in commands)
            job=api("restore-imap",dict(search={},account_id=a["id"],folder="Backup",tree=True,original=True,tolerant=True))
            assert done(job["job_id"])["restored"]==0 and created
            box.shutdown()
            assert sorted(received)==sorted(p.read_bytes() for p in folder.glob("*.eml"))
        split=EmailMessage()
        split["From"]="source@example.test"
        split["Message-ID"]="<separate-parts@example.test>"
        split.set_content("Test")
        split.add_attachment(b"a"*100,maintype="application",subtype="pdf",filename="tiny.PDF")
        split.add_attachment(b"b"*16384,maintype="image",subtype="jpeg",filename="photo.jpg")
        path=folder/"split.eml"
        path.write_bytes(split.as_bytes())
        done(submit(path))
        def query(adv,group=True):
            rules=[dict(field=f,value=v,op=op,**{"not":neg}) for f,v,op,neg in adv]
            return api("search",dict(adv=rules,same_attachment=group))["total"]
        size=("part_min","10","AND",False)
        pdf=("extension","pdf","AND",False)
        assert query([pdf,size],False)==1
        assert query([pdf,size])==0
        assert query([pdf,("mime","image/jpeg","AND",False)])==0
        assert query([pdf,("part_min","10","OR",False)])==1
        assert query([pdf,("part_min","10","AND",True)])==1
        assert query([size,("attachments","photo.jpg","AND",False)])==1
        assert query([size,("attachments","tiny.PDF","AND",False)])==0
        assert query([size,("part_max","1","AND",False)])==0
        threads=api("search",dict(group_threads=True,size=1))
        assert threads["total"]==2,threads
        groups=api("search",dict(group_threads=True))["items"]
        ids=max((g["members"] for g in groups),key=len)
        assert len(ids)==expected+2
        assert len(api("search?count=0",dict(subset=ids[1:]))["items"])==expected+1
        duplicates=api("duplicate-plan",{"mode":1})
        assert len(duplicates)==expected-2
        assert all(r["keeper"]!=r["id"] for r in duplicates)
        preview=api("search?count=0",dict(attachment_preview=True,size=250))
        multi=next(r for r in preview["items"] if len(r["parts"])==2)
        assert len({p["path"] for p in multi["parts"]})==2
        for _ in range(120):
            parts=api("emails/"+str(largest[0]["email_id"]))["parts"]
            if not any(p.get("extract_status") in ("running","pending") for p in parts):
                break
            time.sleep(.25)
        api("remove-attachment",largest[0])
        assert matches("extension","txt")==expected-1
        assert api("overview")["messages"]==expected+3
        request=api("update-request",dict(version="1.11.0"))
        assert Path(request["path"]).read_text().strip()=="1.11.0"
        backup=done(api("export",{"format":"sqlite"})["job_id"])
        api("smart",dict(name="After backup",criteria={}))
        assert api("exports/import",dict(name=backup["file"],confirm="RESTORE"))["restart"]
        proc.terminate()
        proc.wait(timeout=10)
        start()
        assert not api("smart") and list((root/"dati").glob("before-restore-*.sqlite"))
        assert api("overview")["messages"]==expected+3
        for _ in range(120):
            parts=api("emails/"+str(multi["id"]))["parts"]
            if not any(p["extract_status"] in ("running","pending") for p in parts):
                break
            time.sleep(.25)
        else:
            raise AssertionError("Indexing still busy")
        api("remove-attachment",dict(email_id=multi["id"],paths=[p["path"] for p in multi["parts"]],
                                     raw_sha256=multi["parts"][0]["raw_sha256"]))
        assert not matches("extension","pdf") and not matches("extension","jpg")
        assert api("overview")["messages"]==expected+3
        print("Overview, duplicates and attachment queries OK")
    finally:
        proc.terminate()
        proc.wait(timeout=10)
