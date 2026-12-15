"""Loopback-only IMAP fixture. Called from smoke.py with an isolated archive."""
import gzip
import io
import socketserver
import threading
import zipfile
from urllib.error import HTTPError


def test_batch(api, wait, restart, count=2005):
    class Mailbox(socketserver.StreamRequestHandler):
        def handle(self):
            self.wfile.write(b"* OK IMAP4rev1\r\n")
            for line in self.rfile:
                tag, cmd = line.decode().strip().split(" ", 1)
                data = b""
                if cmd.startswith("CAPABILITY"):
                    data = b"* CAPABILITY IMAP4rev1\r\n"
                elif cmd.startswith("LIST"):
                    data = b'* LIST () "/" "INBOX"\r\n'
                elif cmd.startswith("EXAMINE"):
                    data = b"* OK [UIDVALIDITY 123] valid\r\n"
                elif cmd.startswith("UID SEARCH"):
                    data = ("* SEARCH "+" ".join(map(str,range(1,self.server.count+1)))+"\r\n").encode()
                elif cmd.startswith("UID FETCH"):
                    for uid in cmd.split()[2].split(","):
                        subject="ExceptionTest" if uid=="2" else "BundleTest"
                        msg=(f"Message-ID: <sync-{uid}@example.org>\r\nSubject: {subject}\r\n"
                             f"From: t@example.org\r\n\r\nSyncMarker {uid}\r\n").encode()
                        data+=(f"* {uid} FETCH (UID {uid} FLAGS () BODY[] {{{len(msg)}}}\r\n").encode()+msg+b")\r\n"
                else:
                    assert cmd.split()[0] in ("LOGIN","CLOSE","LOGOUT"),cmd.split()[0]
                self.wfile.write(data+tag.encode()+b" OK success\r\n")
                if cmd=="LOGOUT": return

    def finished(jid,status="done"):
        def poll():
            j=api(f"jobs/{jid}")
            assert j["status"] not in ("error","cancelled"),j.get("message")
            return j if j["status"]==status else None
        return wait(poll)

    def rejected(path,data,code):
        try:
            api(path,data)
        except HTTPError as ex:
            assert ex.code==code,ex
        else:
            raise AssertionError(path)

    with socketserver.TCPServer(("127.0.0.1",0),Mailbox) as server:
        server.count=1
        threading.Thread(target=server.serve_forever,daemon=True).start()
        acc=api("accounts",dict(name="Local test",username="test",password="test",
            host="127.0.0.1",port=server.server_address[1],use_ssl=False))["id"]
        def sync():
            return api(f"accounts/{acc}/sync",{})["job_id"]
        # The first message predates the rules, even though its body matches.
        assert finished(sync())["result"]["new"]==1
        api("filters",dict(name="Exception",criteria=dict(adv=[dict(field="subject",value="ExceptionTest")])))
        fid=api("filters",dict(name="Group",criteria=dict(q="SyncMarker")))["id"]
        actions=f"filters/{fid}/actions"
        rejected(actions,dict(type="export",params=dict(format="sqlite")),400)
        for fmt in ["mbox","mbox.gz","eml-folders","mbox-folders"]:
            api(actions,dict(type="export",params=dict(format=fmt)))
        api(actions,dict(type="assign",params=dict(folder="BatchDone",exclusive=True)))
        server.count=count
        job=sync()
        assert finished(job,"waiting")["result"]["new"]==count-1
        before=len(api("exports"))
        restart()
        assert api(f"jobs/{job}")["status"]=="waiting"
        assert not api("search",dict(vfolder="BatchDone"))["total"]
        assert finished(sync())["result"]["new"]==0
        assert len(api("exports"))==before
        endpoint=f"jobs/{job}/filters"
        rejected(endpoint,dict(action="apply"),409)
        preview=api(endpoint+"/preview")
        assert preview["total"]==count-1 and preview["unmatched"]==0,preview
        amounts={f["name"]:f["count"] for f in preview["filters"]}
        assert amounts["Exception"]==1 and amounts["Group"]==count-2,amounts
        assert len(api("exports"))==before
        api("filters",dict(name="Added",criteria=dict(q="nevermatch126")))
        rejected(endpoint,dict(action="apply",token=preview["token"]),409)
        updated=api(endpoint+"/preview")
        assert updated["filters"][-1]["count"]==0 and updated["token"]!=preview["token"]
        api(endpoint,dict(action="apply",token=updated["token"]))
        rejected(endpoint,dict(action="apply"),409)
        result=finished(job)["result"]
        assert result["new"]==count-1 and len(result["filters"])==1,result
        steps=result["filters"][0]["steps"]
        assert len(steps)==5 and len(api("exports"))==before+4
        assert api("search",dict(vfolder="BatchDone"))["total"]==count-2
        assert not any(j["type"]=="filter_run" for j in api("jobs"))
        files=[api("exports/"+s["result"]["file"],raw=True) for s in steps[:4]]
        assert gzip.decompress(files[1])==files[0]
        assert files[0].count(b"Message-ID:")==count-2 and b"<sync-1@" not in files[0] and b"<sync-2@" not in files[0]
        with zipfile.ZipFile(io.BytesIO(files[2])) as z:
            assert len(z.namelist())==count-2 and not z.testzip()
        with zipfile.ZipFile(io.BytesIO(files[3])) as z:
            assert len(z.namelist())==1 and z.read(z.namelist()[0])==files[0]
        server.count+=1
        skip=sync()
        finished(skip,"waiting")
        api(f"jobs/{skip}/filters",dict(action="skip"))
        finished(skip)
        assert len(api("exports"))==before+4
        server.shutdown()
        print("IMAP batch OK",count)
