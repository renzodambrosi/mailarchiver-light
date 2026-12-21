"""Linux only. Run in an isolated container with a dedicated 512 KiB tmpfs at /tiny."""
import os
from pathlib import Path
assert os.path.ismount('/tiny') and os.statvfs('/tiny').f_blocks*os.statvfs('/tiny').f_frsize<=524288
import json,shutil,socket,sqlite3,subprocess,sys,tempfile,time
from urllib.request import Request,urlopen
from urllib.error import HTTPError

with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    exe=shutil.copy2(sys.argv[1],root)
    with socket.socket() as sock:
        sock.bind(("127.0.0.1",0))
        port=sock.getsockname()[1]
    (root/"MailArchiver.ini").write_text(f"[generale]\nporta={port}\ncartella_esportazioni=/tiny\n")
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
        api("protection",dict(backup=0,verify=0,reserve=0,limit=100,keep=3))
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

        print("SIGKILL recovery, 5000 SHA checks OK")
        account=api("accounts",dict(name="offline",provider="generic",username="test",password="demo",host="127.0.0.1",port=1))["id"]
        assert not api(f"accounts/{account}/test",{})["ok"]
        print("Unavailable IMAP OK")
        j=api("export",dict(format="mbox"))["job_id"]
        for _ in range(300):
            row=api(f"jobs/{j}")
            if row["status"]=="error":break
            assert row["status"]!="done", row
            time.sleep(.2)
        assert row["status"]=="error"
        assert not any(Path("/tiny").glob("*.mbox"))
        print("Full volume rejected", row["message"])
        assert done(api("integrity",{})["job_id"])["errors"]==0
        print("Archive readable after failure")
    finally:
        proc.terminate()
        proc.wait()
