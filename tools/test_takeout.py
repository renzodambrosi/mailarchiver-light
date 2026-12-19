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
            for date,expected in [("","2025-12-08"),("2025-12-07T10:00:00Z","2025-12-07")]:
                jid=api("import/path",dict(root="i",path="Takeout",gmail_account_id=aid,
                                            takeout_complete=True,takeout_date=date))["job_id"]
                for _ in range(80):
                    row=api(f"jobs/{jid}")
                    if row["status"] in ("done","error"):break
                    time.sleep(.25)
                assert row["status"]=="done",row["message"]
                assert api("accounts")[0]["takeout_cursor_at"].startswith(expected),row["log"]
                assert api("search",dict(q="Test"))["total"]==2
            print("Takeout OK")
        finally:
            proc.terminate()
            proc.wait(timeout=10)


if __name__=="__main__":
    check(sys.argv[1])
