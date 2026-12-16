"""Run against the Linux binary with an isolated, synthetic TGZ and SQLite database."""
import io, json, shutil, socket, subprocess, sys, tarfile, tempfile, time
from pathlib import Path
from urllib.request import Request, urlopen

with tempfile.TemporaryDirectory() as d:
    root=Path(d)
    with socket.socket() as sock:
        sock.bind(("127.0.0.1",0))
        port=sock.getsockname()[1]
    (root/"MailArchiver.ini").write_text(f"[generale]\nporta={port}\n")
    folder=root/"importa"
    folder.mkdir()
    archive=folder/"test.tgz"
    with tarfile.open(archive,"w:gz",compresslevel=1) as tar:
        def add(name,data):
            info=tarfile.TarInfo(name)
            info.size=len(data)
            tar.addfile(info,io.BytesIO(data))
        for i in range(32):
            add(f"extra{i}.bin",bytes(8*1024*1024))
        add("mail.mbox",b"".join(
            f"From sender Mon Jan  1 00:00:00 2024\nFrom: test@example.org\nMessage-ID: <{i}@example.org>\nSubject: PauseTest\n\nBody {i}\n\n".encode()
            for i in range(4000)))
    proc=subprocess.Popen([shutil.copy2(sys.argv[1],root),"--no-browser"],cwd=d)
    def api(path,body=None):
        data=json.dumps(body).encode() if body is not None else None
        with urlopen(Request(f"http://127.0.0.1:{port}/api/"+path,data,{"Content-Type":"application/json"}),timeout=10) as r:
            return json.load(r)
    def wait(path,condition):
        for i in range(900):
            try:
                j=api(path)
                if condition(j): return j
                if j.get("status") in ("error","done","cancelled"): raise AssertionError(str(j)[:500])
            except ConnectionError: pass
            except OSError:
                if path!="config":raise
            time.sleep(.025)
        raise TimeoutError(path)
    try:
        wait("config",lambda j:True)
        for action in ["resume","cancel"]:
            path="jobs/"+str(api("import/path",dict(root="i",path="test.tgz"))["job_id"])
            j=wait(path,lambda j:(j["message"] or "").startswith("1/2"))
            assert j["total"]==archive.stat().st_size
            api(path+"/pause",{})
            paused=wait(path,lambda j:j["status"]=="paused")
            time.sleep(.5)
            assert api(path)["progress"]==paused["progress"]
            assert api("folders",dict(path="Alive"+action)) is not None
            api(path+"/"+action,{})
            if action=="cancel":
                wait(path,lambda j:j["status"]=="cancelled")
            else:
                j=wait(path,lambda j:(j["message"] or "").startswith("2/2"))
                assert j["total"]>archive.stat().st_size
                api(path+"/pause",{})
                wait(path,lambda j:j["status"]=="paused")
                api(path+"/resume",{})
                assert wait(path,lambda j:j["status"]=="done")["result"]["new"]==4000
            assert not list((root/"temp").iterdir())
            print("TGZ",action,"OK")
    finally:
        proc.terminate()
        proc.wait(timeout=10)
