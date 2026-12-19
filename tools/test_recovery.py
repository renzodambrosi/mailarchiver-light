"""Offline restart, vault and integrity checks on a disposable portable profile."""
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
    (root/"MailArchiver.ini").write_text(f"[generale]\nporta={port}\n")
    folder=root/"importa"
    folder.mkdir()
    with (folder/"large.mbox").open("w") as f:
        for i in range(5000):
            f.write(f"From a@example.org Wed Dec 10 12:00:00 2025\nMessage-ID: <{i}@example.test>\nFrom: a@example.test\n\nTest {i}\n\n")
    db=root/"dati/archivio.sqlite"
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
        api("accounts",dict(name="Fake",username="test@example.test",provider="gmail",password="demo",enabled=False))
        j=api("import/path",dict(root="i",path="large.mbox"))["job_id"]
        with sqlite3.connect(db) as c:
            for _ in range(500):
                offset=c.execute("SELECT json_extract(params,'$.resume.offset') FROM jobs WHERE id=?",(j,)).fetchone()[0]
                if offset:break
                time.sleep(.02)
            assert offset
            proc.kill()
            proc.wait()
        c.close()
        start()
        result=done(j)
        assert result["new"]==5000 and result["duplicates"]==0,result
        assert done(api("integrity",{})["job_id"])["errors"]==0
        password="Portable-demo-123"
        name=done(api("export",dict(format="sqlite",include_credentials=True,password=password))["job_id"])["file"]
        file=root/"esportazioni"/name
        assert password.encode() not in file.read_bytes()
        proc.terminate()
        proc.wait()
        with sqlite3.connect(file) as copy, sqlite3.connect(db) as target:
            copy.backup(target)
            target.execute("UPDATE emails SET raw_sha256='broken' WHERE id=1")
        target.close()
        copy.close()
        start()
        try:api("vault/unlock",dict(password="bad"))
        except HTTPError:pass
        else:raise AssertionError("wrong password accepted")
        api("vault/unlock",dict(password=password))
        assert done(api("integrity",{})["job_id"])["errors"]==1
        print("Restart, integrity and vault OK")
    finally:
        proc.terminate()
        proc.wait()
