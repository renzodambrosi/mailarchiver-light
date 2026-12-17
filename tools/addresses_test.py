"""Integration test against a temporary archive, optionally seeded with N synthetic header rows."""
import csv,io,json,shutil,socket,sqlite3,subprocess,sys,tarfile,tempfile,time
from pathlib import Path
from urllib.request import Request,urlopen

with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    exe=shutil.copy2(sys.argv[1],root)
    count=int(sys.argv[2]) if len(sys.argv)>2 else 3000
    with socket.socket() as sock:
        sock.bind(("127.0.0.1",0))
        port=sock.getsockname()[1]
    (root/"MailArchiver.ini").write_text(f"[generale]\nporta={port}\n")
    folder=root/"importa"
    folder.mkdir()
    (root/"dati").mkdir()
    schema=Path("src/db.cpp").read_text().split("CREATE TABLE IF NOT EXISTS emails (")[1].split(");")[0]
    with sqlite3.connect(root/"dati"/"archivio.sqlite") as db:
        db.execute("CREATE TABLE emails ("+schema+")")
        db.executemany("INSERT INTO emails(raw_sha256,raw_size,imported_at,from_addr,to_addrs,cc_addrs) VALUES(?,0,1,?,?,?)",
                       ((str(i),f"user{i%50000}@example.org","test@example.org","TEST@example.org") for i in range(count)))
    def api(path,body=None):
        data=None if body is None else json.dumps(body).encode()
        with urlopen(Request(f"http://127.0.0.1:{port}/api/"+path,data,{"Content-Type":"application/json"}),timeout=10) as r:
            return json.load(r)
    def wait(fn):
        for i in range(2400):
            if proc.poll() is not None: raise RuntimeError("stopped")
            try:
                result=fn()
                if result:return result
            except OSError:
                if i>100:raise
            time.sleep(.05)
        raise TimeoutError()
    def start():
        cmd=[exe,"--no-browser"]
        if exe.endswith(".exe"):cmd.insert(0,"wine")
        return subprocess.Popen(cmd,cwd=root,stdout=subprocess.DEVNULL)
    def stop():
        proc.terminate();proc.wait(timeout=8)
    def job(path,params):
        jid=api(path,params)["job_id"]
        def progress():
            row=api(f"jobs/{jid}")
            assert row["status"]!="error",row
            if row["status"]=="running" and row.get("result") and row["result"].get("bytes_sec",0)>0:
                rates.append(row["result"])
            return row["result"] if row["status"]=="done" else None
        return wait(progress)
    def addresses(role,q=""):
        return api(f"addresses?role={role}&q={q}")
    def search(role,email):
        return api("search",dict(adv=[dict(field=role,value=email)]))
    rates=[]
    proc=start()
    try:
        index=wait(lambda:addresses("recipient"))["index"]
        if index["cursor"]<count:
            wait(lambda:addresses("recipient")["index"]["processed"]>0)
            stop()
            proc=start()
        wait(lambda:addresses("sender")["index"]["cursor"]==count)
        assert addresses("recipient")["items"]==[dict(address="test@example.org",n=count)]
        t=time.monotonic()
        result=addresses("sender")
        print(count,"headers, first page ms",round(1000*(time.monotonic()-t),2),flush=True)
        assert result["more"] and len(result["items"])==50
        assert addresses("sender","USER99%40example.org")["items"][0]["address"]=="user99@example.org"
        for i in range(3):
            sender="Alice" if i<2 else "malice"
            recipient=["To","Cc","Bcc"][i]
            (folder/f"{i}.eml").write_text(f"From: User <{sender}@mail.test>\n{recipient}: BOB@mail.test\nMessage-ID: <{i}@mail.test>\nSubject: demo\n\nbody")
        assert job("import/path",dict(root="i",path=""))["new"]==3
        assert job("import/path",dict(root="i",path=""))["duplicates"]==3
        assert addresses("recipient","bob")["items"][0]["n"]==3
        assert search("recipient","bob@mail.test")["total"]==3
        def download(params,language="it"):
            req=Request(f"http://127.0.0.1:{port}/api/addresses?format=csv&"+params,
                        headers={"Accept-Language":language})
            with urlopen(req,timeout=20) as response:
                assert response.headers.get_content_type()=="text/csv"
                assert "attachment" in response.headers["Content-Disposition"]
                records=list(csv.reader(io.StringIO(response.read().decode("utf-8-sig"))))
            domain="group=domain" in params
            assert records[0]==(["Dominio" if domain else "Indirizzo","Email"] if language=="it" else ["Domain" if domain else "Address","Emails"])
            return records[1:]
        for sort in ["address","count"]:
            for direction in ["asc","desc"]:
                params=f"role=sender&sort={sort}&dir={direction}"
                records=download(params)
                assert len(records)==min(50000,count)+2
                values=[int(r[1]) if sort=="count" else r[0] for r in records]
                assert values==sorted(values,reverse=direction=="desc")
                for page in [1,2]:
                    view=api("addresses?"+params+"&page="+str(page))
                    assert records[50*(page-1):50*page]==[[i["address"],str(i["n"])] for i in view["items"]]
        assert download("role=recipient&q=BOB","en")==[["bob@mail.test","3"]]
        assert download("role=sender&q=absent")==[]
        assert download("role=sender&q=mail.test&sort=count&dir=asc")==[["malice@mail.test","1"],["alice@mail.test","2"]]
        assert download("role=sender&group=domain&q=example")==[["example.org",str(count)]]
        assert download("role=sender&group=domain&q=mail.test")==[["mail.test","3"]]
        assert search("sender_domain","MAIL.TEST")["total"]==3
        print("CSV, all pages, both roles, sort order and filters OK",flush=True)
        exact=search("sender","ALICE@mail.test")
        assert exact["total"]==2,exact
        for mode,item in zip(["purge","full"],exact["items"]):
            job("archive/delete",dict(mode=mode,email_ids=[item["id"]]))
        assert addresses("recipient","bob")["items"][0]["n"]==1
        assert addresses("sender","alice")["items"]==[dict(address="malice@mail.test",n=1)]
        assert search("sender_domain","mail.test")["total"]==1
        assert download("role=recipient&group=domain&q=mail.test")==[["mail.test","1"]]
        extra=folder/"domain"
        extra.mkdir()
        (extra/"x.eml").write_text("From: a@else.test\nTo: a@mail.test, b@MAIL.TEST\nCc: c@mail.test\nBcc: d@mail.test, e@sub.mail.test\nMessage-ID: <domain@mail.test>\n\nbody")
        (extra/"y.eml").write_text("From: b@sub.mail.test\nTo: x@sub.mail.test\nMessage-ID: <domain2@mail.test>\n\nbody")
        assert job("import/path",dict(root="i",path="domain"))["new"]==2
        assert job("import/path",dict(root="i",path="domain"))["duplicates"]==2
        assert search("recipient_domain","mail.test")["total"]==2
        members=api("addresses?role=recipient&domain=MAIL.TEST")["items"]
        assert {r["address"]:r["n"] for r in members}=={a+"@mail.test":1 for a in ["bob","a","b","c","d"]},members
        assert api("addresses?role=sender&domain=mail.test")["items"]==[dict(address="malice@mail.test",n=1)]
        pages=[api("addresses?role=sender&domain=example.org&sort=address&dir=asc&page="+str(n)) for n in (1,2)]
        assert len(pages[0]["items"])==50 and pages[0]["more"]
        assert pages[0]["items"][-1]["address"]<pages[1]["items"][0]["address"]
        assert search("recipient_domain","sub.mail.test")["total"]==2
        assert search("sender_domain","mail.test")["total"]==1
        assert download("role=recipient&group=domain&q=MAIL.TEST&sort=address&dir=desc","en")==[
            ["sub.mail.test","2"],["mail.test","2"]]
        assert download("role=recipient&group=domain&q=mail.test&sort=count&dir=asc")==[
            ["mail.test","2"],["sub.mail.test","2"]]
        assert len(download("role=all&domain=example.org"))==min(50000,count)+1
        assert download("role=recipient&domain=mail.test&sort=address&dir=asc")==[[a+"@mail.test","1"] for a in ["a","b","bob","c","d"]]
        (extra/"self.eml").write_text("From: Bob@mail.test\nTo: bob@mail.test\nCc: a@mail.test\nBcc: BOB@mail.test\nMessage-ID: <self@mail.test>\n\nbody")
        assert job("import/path",dict(root="i",path="domain"))["new"]==1
        assert search("all","BOB@mail.test")["total"]==2
        assert search("all_domain","mail.test")["total"]==3
        assert download("role=all&domain=mail.test&sort=address&dir=asc")==[[a+"@mail.test",str(n)] for a,n in zip(["a","b","bob","c","d","malice"],[2,1,2,1,1,1])]
        assert download("role=sender&domain=MAIL.TEST&sort=address&dir=asc")==[["bob@mail.test","1"],["malice@mail.test","1"]]
        assert addresses("all","bob")["items"]==[dict(address="bob@mail.test",n=2)]
        assert download("role=all&group=domain&q=mail.test&sort=count&dir=desc")==[["mail.test","3"],["sub.mail.test","2"]]
        print("Combined counts, self-addressed mail and domain CSV OK")
        print("Exact domains, To/CC/BCC distinct count, subdomains and CSV OK")
        print("Address counts, restart, exact match, duplicate, purge and delete OK",flush=True)
        with tarfile.open(folder/"rates.tgz","w:gz",compresslevel=1) as tar:
            info=tarfile.TarInfo("mail.mbox")
            payload=b"".join(f"From sender Mon Jan  1 00:00:00 2024\nFrom: a@rate.test\nTo: b@rate.test\nMessage-ID: <r{i}@example.org>\n\nbody\n\n".encode() for i in range(14000))
            info.size=len(payload)
            tar.addfile(info,io.BytesIO(payload))
        assert job("import/path",dict(root="i",path="rates.tgz"))["new"]==14000
        assert any(r["mail_sec"]>0 and r.get("remaining_sec",0)>0 for r in rates),rates[:1]
        print("Live TAR metrics OK",rates[0])
    finally:
        stop()
