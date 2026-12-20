"""Offline regression for a multipart Gmail Takeout, with a temporary Light profile."""
import json
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path
from urllib.request import Request, urlopen


def check(binary):
    with tempfile.TemporaryDirectory() as tmp:
        root=Path(tmp)
        exe=shutil.copy2(binary,root)
        with socket.socket() as sock:
            sock.bind(("127.0.0.1",0))
            port=sock.getsockname()[1]
        (root/"MailArchiver.ini").write_text(f"[generale]\nporta={port}\n")
        folder=root/"importa"/"Takeout"
        folder.mkdir(parents=True)
        for day in (5,10):
            (folder/f"part{day}.mbox").write_bytes(
                (f"From test@example.org Wed Dec 10 12:00:00 2025\n"
                 f"Message-ID: <{day}@example.test>\nFrom: a@example.test\n"
                 f"X-Gmail-Labels: Inbox\nX-Received: by 2002:db8::1;\n"
                 f" {day} Dec 2025 12:00:00 +0000\n\nTest\n").encode())
        def api(path,body=None):
            data=json.dumps(body).encode() if body is not None else None
            req=Request(f"http://127.0.0.1:{port}/api/"+path,data,{"Content-Type":"application/json"})
            with urlopen(req,timeout=5) as r:
                return json.load(r)
        proc=subprocess.Popen([exe,"--no-browser"],cwd=root)
        try:
            for _ in range(60):
                try:
                    api("accounts")
                    break
                except OSError:
                    time.sleep(.25)
            aid=api("accounts",dict(name="Fake",username="test@example.test",provider="gmail",enabled=False))["id"]
            def done(jid):
                for _ in range(160):
                    row=api(f"jobs/{jid}")
                    if row["status"] in ("done","error"):break
                    time.sleep(.2)
                assert row["status"]=="done",row["message"]
                return row
            done(api("import/path",dict(root="i",path="Takeout",vfolder="Cartella à"))["job_id"])
            shutil.rmtree(folder)
            assert not api("accounts")[0].get("takeout_cursor_at")
            def link(**kwargs):
                return done(api(f"accounts/{aid}/takeout",dict(folder="Cartella à",username="test@example.test",**kwargs))["job_id"])
            preview=link()
            print(preview["result"])
            assert preview["result"]["count"]==2
            assert preview["result"]["since"].startswith("2025-12-08")
            assert not api("accounts")[0].get("takeout_cursor_at")
            from urllib.error import HTTPError
            try:link(preview=preview["id"])
            except HTTPError:pass
            else:raise AssertionError("Confirmation was not enforced")
            link(preview=preview["id"],confirm=True,since="2025-12-07T10:00:00Z")
            assert api("accounts")[0]["takeout_cursor_at"].startswith("2025-12-07")
            assert api("search",dict(q="Test"))["total"]==2
            try:link(preview=preview["id"],confirm=True)
            except HTTPError:pass
            else:raise AssertionError("Stale preview accepted")
            print("Existing Takeout OK")
        finally:
            proc.terminate()
            proc.wait(timeout=10)


if __name__=="__main__":
    check(sys.argv[1])
