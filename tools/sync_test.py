"""Loopback-only IMAP fixture. Called from smoke.py with an isolated archive."""
import urllib.request, json
import gzip
import io
import socketserver
import threading
import zipfile
from urllib.error import HTTPError


def test_batch(api, wait, restart, count=2005,dbpath=None,base=None):
    class Mailbox(socketserver.StreamRequestHandler):
        def handle(self):
            self.wfile.write(b"* OK IMAP4rev1\r\n")
            for line in self.rfile:
                tag, cmd = line.decode().strip().split(" ", 1)
                data = b""
                if cmd.startswith("CAPABILITY"):
                    data = b"* CAPABILITY IMAP4rev1 MOVE"+(b" UIDPLUS" if self.server.uidplus else b"")+b"\r\n"
                elif cmd.startswith("LIST"):
                    data = b'* LIST () "/" "INBOX"\r\n* LIST (\\Trash) "/" "Trash"\r\n'
                elif cmd.startswith(("EXAMINE","SELECT")):
                    data = b"* OK [UIDVALIDITY 123] valid\r\n"
                elif cmd.startswith("UID SEARCH X-GM-MSGID"):
                    assert cmd.split()[-1]=="103"
                    data=b"* SEARCH 9003\r\n"
                elif cmd.startswith("UID SEARCH"):
                    data = ("* SEARCH "+" ".join(map(str,range(1,self.server.count+1)))+"\r\n").encode()
                elif cmd.startswith("UID FETCH"):
                    if self.server.gate:
                        self.server.gate=False
                        self.server.fetching.set()
                        assert self.server.release.wait(15)
                    for uid in cmd.split()[2].split(","):
                        remote_uid=uid
                        if uid=="9003": uid="3"
                        subject="ExceptionTest" if uid=="2" else "BundleTest"
                        msg=(f"Message-ID: <sync-{uid}@example.org>\r\nSubject: {subject}\r\n"
                             f"From: t@example.org\r\n\r\nSyncMarker {uid}\r\n").encode()
                        date="01-Jan-2020" if uid in ("1","2","3") else "01-Jan-2099"
                        if self.server.changed==1 and uid=="2": msg+=b"changed"
                        if self.server.changed in (1,2) and uid=="3": date="01-Jan-2099"
                        data+=(f"* {uid} FETCH (UID {remote_uid} X-GM-MSGID {100+int(uid)} FLAGS () INTERNALDATE \"{date} 10:00:00 +0000\" BODY[] {{{len(msg)}}}\r\n").encode()+msg+b")\r\n"
                elif cmd.startswith(("UID STORE","UID EXPUNGE","EXPUNGE")):
                    self.server.deletions.append(cmd)
                elif cmd.startswith("UID MOVE"):
                    self.server.moves.append(cmd)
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
        server.gate=False
        server.fetching=threading.Event()
        server.release=threading.Event()
        server.uidplus=False
        server.deletions=[]
        server.moves=[]
        server.changed=False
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
        server.gate=True
        job=sync()
        assert server.fetching.wait(10)
        api(f"jobs/{job}/pause",{})
        server.release.set()
        finished(job,"paused")
        assert next(j for j in api("jobs") if j["id"]==job)["pausable"]
        rejected(f"accounts/{acc}/sync",{},409)
        api(f"jobs/{job}/resume",{})
        print("IMAP pause, exclusion and resume OK")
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
        # Opt-in is per account. Advance only the isolated fixture's timer.
        if dbpath:
            import sqlite3
            def timer(enabled,days=0,mode="trash",provider="generic"):
                values=dict(name="Local test",username="test",host="127.0.0.1",
                            port=server.server_address[1],security="none",enabled=True,
                            retention_days=days,retention_mode=mode,provider=provider,sync_minutes=60,sync_range="all",auto_filters=enabled)
                data=json.dumps(values).encode()
                req=urllib.request.Request(base+f"accounts/{acc}",data,{"Content-Type":"application/json"},method="PUT")
                with urllib.request.urlopen(req,timeout=5) as response:
                    assert json.load(response)["ok"]
                account=next(a for a in api("accounts") if a["id"]==acc)
                assert account["retention_mode"]==mode
                assert account["auto_filters"]==enabled
                previous=max(j["id"] for j in api("jobs"))
                with sqlite3.connect(dbpath) as conn:
                    conn.execute("UPDATE accounts SET next_check=1 WHERE id=?",(acc,))
                return wait(lambda:next((j["id"] for j in api("jobs") if j["id"]>previous and j["type"]=="imap_sync"),None))
            server.count+=1
            old=timer(False)
            finished(old,"waiting")
            server.count+=51
            start=len(api("exports"))
            automatic=timer(True)
            report=finished(automatic)
            assert report["params"]["automatic"] and report["result"]["new"]==51,report
            assert len(report["result"]["filters"])==1
            assert report["result"]["filters"][0]["emails"]==51
            assert len(api("exports"))==start+4
            assert api(f"jobs/{old}")["status"]=="waiting"
            server.count+=1
            manual=sync()
            finished(manual,"waiting")
            assert api(f"jobs/{manual}/filters/preview")["total"]==1
            assert len(api("exports"))==start+4
            for jid in [old,manual]:
                api(f"jobs/{jid}/filters",dict(action="skip"))
            print("Scheduled batch OK, manual and previous jobs preserved")
            assert not server.moves
            protection={k:v for k,v in api("protection").items() if k in ("reserve","keep","backup","verify","limit")}
            api("protection",dict(protection,limit=1))
            blocked=finished(timer(True,90))
            logs={}
            for lang in ("it","en"):
                req=urllib.request.Request(base+f"jobs/{blocked['id']}",headers={"Accept-Language":lang})
                with urllib.request.urlopen(req,timeout=5) as response:
                    logs[lang]=json.load(response)["log"]
            assert "email più vecchie di 90 giorni da togliere, soglia 1. Nessuna tolta. Per procedere alza" in logs["it"],logs
            assert "messages older than 90 days to remove, limit 1. None removed. To proceed raise" in logs["en"],logs
            assert not server.moves
            api("protection",protection)
            print("Cleanup limit message OK")
            server.changed=True
            report=finished(timer(True,90))
            assert report["result"]["moved_to_trash"]==1,report
            assert report["result"]["cleanup_skipped"]==2,report
            assert server.moves==['UID MOVE 1 "Trash"'],server.moves
            assert "retention_days" not in finished(sync())["params"]
            assert api("search",dict(q="SyncMarker"))["total"]>=count
            print("IMAP retention OK, changed body and recent messages kept")
            server.changed=2
            assert finished(timer(True,90,"permanent"))["result"]["cleanup_skipped"]>0
            assert not server.deletions and len(server.moves)==1
            server.uidplus=True
            assert finished(timer(True,90,"permanent"))["result"]["permanently_deleted"]==1
            assert server.deletions==[r"UID STORE 2 +FLAGS.SILENT (\Deleted)","UID EXPUNGE 2"]
            server.changed=3
            assert finished(timer(True,90,"permanent","gmail"))["result"]["permanently_deleted"]==1
            assert server.moves[-1]=='UID MOVE 3 "Trash"'
            assert server.deletions[2:]==[r"UID STORE 9003 +FLAGS.SILENT (\Deleted)","UID EXPUNGE 9003"]
            assert api("search",dict(q="SyncMarker"))["total"]>=count
            print("Permanent cleanup OK, UIDPLUS guard and Gmail trash UID remapping")
        server.shutdown()
        print("IMAP batch OK",count)
