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
        print("Overview, duplicates and attachment queries OK")
    finally:
        proc.terminate()
        proc.wait(timeout=10)
