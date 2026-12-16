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
    if not sys.argv[1].endswith(".exe"):
        fake=root/"mock-readpst"
        fake.write_text("#!/bin/sh\ntouch started\nsleep 30\n")
        fake.chmod(0o700)
        with (root/"MailArchiver.ini").open("a") as out:
            out.write(f"[strumenti]\nreadpst={fake}\n")
    cmd=[shutil.copy2(sys.argv[1],root),"--no-browser"]
    if sys.argv[1].endswith(".exe") and sys.platform!="win32": cmd.insert(0,"wine")
    proc=subprocess.Popen(cmd,cwd=d)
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
        # No process can create an extraction directory under a regular file.
        work=root/"temp"
        work.rmdir()
        work.write_bytes(b"no temporary files")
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
        print("PAX size override, GNU and PAX 15 GiB headers, checksum OK")
        with tarfile.open(folder/"mixed.tar.gz","w:gz") as tar:
            def message(i):
                return f"From: t@example.org\r\nSubject: MixedStream\r\nMessage-ID: <mix{i}@example.org>\r\n\r\nTest {i}\r\n".encode()
            sep=b"From - Mon Jan  1 00:00:00 2024\r\n"
            add("Takeout/Mail/All.mbox",sep+b"X-Gmail-Labels: Inviati,Test\r\n"+message(1)+b"\r\n")
            add("Takeout/Mail/sub/letter.eml",message(2))
            add("Takeout/Mail/sub/letter.emlx",str(len(message(3))).encode()+b"\n"+message(3)+b"metadata")
            add("Maildir/cur/one!2,S",message(4))
            add("Maildir/new/two",message(5))
            add("Maildir/cur/del!2,T",message(6))
            add("Maildir/tmp/ignored",message(7))
            add("Local/People.sbd/Team",sep+message(8)+b"\r\n"+sep+message(9)+b"\r\n")
            add("Local/People.sbd/Team.msf",b"index")
            add("../escape.eml",message(10))
            add("Takeout/Mail/Long.mbox",sep+message(11)+b"z"*180000+b"\r\n\r\n"+sep+message(12)+b"\r\n")
        def mixed():
            path="jobs/"+str(api("import/path",dict(root="i",path="mixed.tar.gz",vfolder="Stream"))["job_id"])
            return wait(path,lambda j:j["status"]=="done")["result"]
        result=mixed()
        assert result["new"]==9 and result["errors"]==0,result
        for vf,n in [("Inviati",1),("Test",1),("mixed/Takeout/Mail/sub",2),("mixed/Maildir",2),
                     ("mixed/Local/People/Team",2),("mixed/Takeout/Mail/Long",2)]:
            found=api("search",dict(vfolder="Stream/"+vf))
            assert found["total"]==n,(vf,found)
        with urlopen(f"http://127.0.0.1:{port}/api/emails/{found['items'][0]['id']}/eml") as r:
            assert r.read() in (message(11)+b"z"*180000+b"\r\n",message(12))
        assert mixed()["duplicates"]==9
        print("Nested mail, EMLX, Maildir, Thunderbird, labels, large messages and deduplication OK")
        for action in ["resume","cancel"]:
            path="jobs/"+str(api("import/path",dict(root="i",path="test.tgz"))["job_id"])
            j=wait(path,lambda j:(j["message"] or "").startswith("TAR"))
            assert j["total"]==archive.stat().st_size
            if action=="resume":
                assert api("jobs/clean",dict(what="done"))["deleted"]==3
                jobs=api("jobs")
                assert not any(row["status"] in ("done","cancelled") for row in jobs)
                assert any(row["status"]=="error" for row in jobs)
                assert any(str(row["id"])==path.split("/")[-1] for row in jobs)
                assert api("jobs/clean",dict(what="error"))["deleted"]==3
                assert len(api("jobs"))==1
                print("History cleanup during TGZ import OK")
            api(path+"/pause",{})
            paused=wait(path,lambda j:j["status"]=="paused")
            time.sleep(.5)
            assert api(path)["progress"]==paused["progress"]
            assert api("folders",dict(path="Alive"+action)) is not None
            api(path+"/"+action,{})
            if action=="cancel":
                wait(path,lambda j:j["status"]=="cancelled")
            else:
                assert wait(path,lambda j:j["status"]=="done")["result"]["new"]==4000
            assert work.read_bytes()==b"no temporary files"
            print("TGZ",action,"OK")
        if not sys.argv[1].endswith(".exe"):
            import sqlite3
            path="jobs/"+str(api("import/path",dict(root="i",path="test.tgz"))["job_id"])
            wait(path,lambda j:(j["message"] or "").startswith("TAR"))
            conn=sqlite3.connect(root/"dati"/"archivio.sqlite")
            try:
                conn.execute("BEGIN IMMEDIATE")
                start=time.monotonic()
                assert api(path+"/cancel",{})["ok"]
                elapsed=time.monotonic()-start
                assert elapsed<2,elapsed
                assert api(path)["cancel_requested"]
            finally:
                conn.rollback()
                conn.close()
            wait(path,lambda j:j["status"]=="cancelled")
            print("TGZ active cancellation with DB locked OK",elapsed)
            work.unlink()
            work.mkdir()
            (folder/"fixture.pst").write_bytes(b"fixture")
            path="jobs/"+str(api("import/path",dict(root="i",path="fixture.pst"))["job_id"])
            wait(path,lambda j:(root/"started").exists())
            start=time.monotonic()
            api(path+"/cancel",{})
            wait(path,lambda j:j["status"]=="cancelled")
            assert time.monotonic()-start<5
            print("External readpst cancellation OK")
    finally:
        proc.terminate()
        proc.wait(timeout=10)
