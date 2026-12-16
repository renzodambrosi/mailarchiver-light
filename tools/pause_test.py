"""Run against the Linux binary with an isolated, synthetic TGZ and SQLite database."""
import gzip, io, json, shutil, socket, subprocess, sys, tarfile, tempfile, time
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
        def run_archive(payload,status):
            (folder/"sizes.tgz").write_bytes(gzip.compress(payload))
            path="jobs/"+str(api("import/path",dict(root="i",path="sizes.tgz"))["job_id"])
            return wait(path,lambda j:j["status"]==status)
        # A >8 GiB size with a deliberately short payload must not be read as size zero.
        big=15*1024**3+123
        for fmt in [tarfile.PAX_FORMAT,tarfile.GNU_FORMAT]:
            info=tarfile.TarInfo("Takeout/Mail/large.mbox")
            info.size=big
            result=run_archive(info.tobuf(format=fmt)+b"abc","error")
            assert f"3/{big} B" in result["message"],result
        # The PAX record overrides a zero size in the legacy header.
        msg=b"From: t@example.org\nSubject: PaxTest\nMessage-ID: <pax@example.org>\n\nbody\n"
        info=tarfile.TarInfo("Takeout/Mail/test.eml")
        info.pax_headers={"size":str(len(msg)),"path":"Takeout/Mail/città.eml"}
        payload=info.tobuf(format=tarfile.PAX_FORMAT)+msg.ljust(512,b"\0")+bytes(1024)
        assert run_archive(payload,"done")["result"]["new"]==1
        assert "checksum" in run_archive(b"X"+payload[1:],"error")["message"]
        conflict=tarfile.TarInfo("Takeout").tobuf()+tarfile.TarInfo("Takeout/Mail/a.eml").tobuf()
        error=run_archive(conflict,"error")["message"]
        assert "mkdir" in error and "available" in error and "a.eml" in error,error
        print("PAX size override, GNU and PAX 15 GiB headers, checksum and write diagnostics OK")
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
