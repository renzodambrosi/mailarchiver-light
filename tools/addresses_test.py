"""Integration test against a temporary archive, optionally seeded with N synthetic header rows."""
import io,json,shutil,socket,sqlite3,subprocess,sys,tarfile,tempfile,time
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
        exact=search("sender","ALICE@mail.test")
        assert exact["total"]==2,exact
        for mode,item in zip(["purge","full"],exact["items"]):
            job("archive/delete",dict(mode=mode,email_ids=[item["id"]]))
        assert addresses("recipient","bob")["items"][0]["n"]==1
        assert addresses("sender","alice")["items"]==[dict(address="malice@mail.test",n=1)]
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
