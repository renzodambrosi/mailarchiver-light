"""Esegue una copia isolata della build con email sintetiche. Con WINELOADER testa anche la build Windows."""
import imaplib, json, os, shutil, socket, subprocess, sys, tempfile, time
from pathlib import Path
from urllib.request import urlopen, Request
from urllib.parse import parse_qs, urlparse
from urllib.error import URLError

def free_port():
    with socket.socket() as sock:
        sock.bind(("127.0.0.1",0))
        return sock.getsockname()[1]

def api(path, body=None, raw=False, headers=None):
    data=None if body is None else json.dumps(body).encode()
    with urlopen(Request(base+path,data,{"Content-Type":"application/json", **(headers or {})}),timeout=5) as r:
        return r.read() if raw else json.load(r)

def wait(fn):
    for _ in range(160):
        if proc.poll() is not None:
            raise RuntimeError("Programma terminato")
        try:
            result=fn()
            if result: return result
        except URLError:
            pass
        time.sleep(.25)
    raise RuntimeError("Timeout")

version=Path("VERSION").read_text().strip()
with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp).resolve()
    exe=shutil.copy2(sys.argv[1],root)
    port,imap=free_port(),free_port()
    base=f"http://127.0.0.1:{port}/api/"
    tenant=sys.argv[2] if len(sys.argv)>2 else None
    microsoft="" if tenant is None else f"[microsoft]\ntenant = {tenant}\n"
    (root/"MailArchiver.ini").write_text(f"{microsoft}[generale]\nporta={port}\n[imap_deposito]\nporta={imap}\n")
    folder=root/"importa"
    folder.mkdir()
    raw=b"From: Test <a@example.org>\r\nTo: b@example.org\r\nSubject: Fattura\r\nMessage-ID: <light@example.org>\r\nContent-Type: text/plain; charset=windows-1252\r\n\r\nCitt\xe0 Venezia\r\n"
    (folder/"città.eml").write_bytes(raw)
    cmd=[exe,"--no-browser"]
    if exe.endswith(".exe") and os.name!="nt": cmd.insert(0,os.environ.get("WINELOADER","wine"))
    proc=subprocess.Popen(cmd,cwd=root)
    try:
        cfg=wait(lambda:api("config"))
        assert cfg["version"]==version and cfg["windows"]==exe.endswith(".exe")
        assert version.encode() in urlopen(base[:-4]).read()
        for domain,expected in [("gmail.com","imap.gmail.com"),("outlook.com","outlook.office365.com"),
                                ("icloud.com","imap.mail.me.com"),("yahoo.it","imap.mail.yahoo.com")]:
            result=api("accounts/discover",dict(domain=domain))
            assert result[0]["host"]==expected and result[0]["port"]==993 and result[0]["security"]=="tls"
        print("Provider presets OK")
        a=api("accounts",dict(name="Test",username="test@example.org",provider="office365",password="test-secret",enabled=False))
        assert a["has_password"]
        url=urlparse(api(f"accounts/{a['id']}/oauth/authorize",{})["auth_url"])
        fields=parse_qs(url.query)
        assert f"/{tenant or 'organizations'}/" in url.path and fields["redirect_uri"]==["https://localhost"]
        assert fields["client_id"]==["9e5f94bc-e8a4-4e73-b8be-63364c29d753"]
        job=api("import/path",dict(root="i",path="città.eml"))["job_id"]
        wait(lambda:api(f"jobs/{job}")["status"] in ("done","error"))
        j=api(f"jobs/{job}")
        assert j["status"]=="done",j
        criteria=dict(q="citta",has_attachments=None)
        r=api("search",criteria)
        assert r["total"]==1,r
        assert api(f"emails/{r['items'][0]['id']}/eml",raw=True)==raw
        api("filters",dict(name="Test",criteria=criteria))
        from urllib.error import HTTPError
        for headers,it in [({},False), ({"Accept-Language":"it-IT,en;q=0.8"},True),
                           ({"Accept-Language":"it;q=0.3,de;q=0.8"},False),
                           ({"Accept-Language":"it","Cookie":"ma_language=en"},False),
                           ({"Cookie":"ma_language=it"},True)]:
            f = api("filters",headers=headers)["filters"][0]
            assert f["name"]=="Test" and f["criteria"]["q"]=="citta"
            assert f["summary"] == ('ovunque "citta"' if it else 'everywhere "citta"'), f
            msg = api(f"jobs/{job}",headers=headers)["message"]
            assert msg.startswith("nuove " if it else "new "), msg
            try:
                api("search",dict(q="a &"),headers=headers)
                raise AssertionError("Invalid expression accepted")
            except HTTPError as err:
                detail = json.load(err)["detail"]
                assert ("manca un termine" if it else "missing term") in detail, detail
        print("Language negotiation OK")
        api("imap/enabled",dict(enabled=True))
        wait(lambda:api("config")["imap_running"])
        with imaplib.IMAP4("127.0.0.1",imap,timeout=10) as server:
            server.login(cfg["imap_user"],cfg["imap_password"])
            assert server.append("INBOX",None,None,raw.replace(b"light@",b"second@"))[0]=="OK"
        assert api("search",criteria)["total"]==2
        if not cfg["windows"] and cfg["tools"]["pdftotext"] and shutil.which("gs"):
            from email.message import EmailMessage
            msg=EmailMessage()
            msg["Subject"]="Documento"
            msg.set_content("Test")
            pdf=subprocess.check_output(["gs","-q","-dBATCH","-dNOPAUSE","-sDEVICE=pdfwrite","-sOutputFile=-","-c",
                 "/Helvetica findfont 16 scalefont setfont 50 700 moveto (Parolacolibri nel documento allegato per la prova di indicizzazione PDF) show showpage"])
            msg.add_attachment(pdf,maintype="application",subtype="pdf",filename="prova.pdf")
            (folder/"pdf.eml").write_bytes(msg.as_bytes())
            api("import/path",dict(root="i",path="pdf.eml"))
            wait(lambda:api("search",dict(q="Parolacolibri"))["total"]==1)
            print("PDF OK")
        from email.message import EmailMessage
        from urllib.error import HTTPError
        samples = [("Scontrino", "scappato cane"), ("Info", "Scontrino 123 pagamento"),
                   ("Notizie", "scappato cavallo"), ("Altro", "cane e pagamento"),
                   ("Nota", "scappato"), ("Modello", "a & b (2026)")]
        for i,(subject,content) in enumerate(samples):
            msg=EmailMessage()
            msg["Subject"]=subject
            msg["Message-ID"]=f"<sample{i}@example.org>"
            msg.set_content(("abc "*1200 if i==2 else "")+content,cte="base64")
            if i==0:
                msg.add_attachment("pagamento ricevuto",filename="nota.txt")
            (folder/f"ex{i}.eml").write_bytes(msg.as_bytes())
        job=api("import/path",dict(root="i",path=""))["job_id"]
        wait(lambda:api(f"jobs/{job}")["status"]=="done")
        wait(lambda:api("search",dict(q="ricevuto"))["total"]==1)
        def check(n,query,body=False,regex=False):
            c=dict(adv=[dict(field="text",value=query,regex=regex)]) if body else dict(q=query,q_regex=regex)
            assert api("search",c)["total"]==n,(query,api("search",c))
            assert api("search/count",c)["total"]==n
        for body in [True,False]:
            check(2,"(scappato & (cavallo | cane))",body)
            check(2,"scappato&cane|cavallo",body)
            check(1 if body else 2,"scontrino & pagamento",body)
            check(2 if body else 3,"scontrino | pagamento",body)
            check(1,r"scontrino\s+\d+",body,True)
            check(2,"scappato.*(cavallo|cane)",body,True)
            check(1,r"a & b \(2026\)",body,True)
        check(1,"ricevuto",False,True)
        check(0,"ricevuto",True,True)
        check(0,"(?-i)SCONTRINO",False,True)
        for c in [dict(q="a &"),dict(q="(a | b"),dict(q="a||b"),dict(q="[",q_regex=True)]:
            try: api("search",c)
            except HTTPError as e: assert e.code==400
            else: raise AssertionError(c)
        c=dict(q="SCONTRINO|altro",q_regex=True,adv=[dict(field="text",value=r"\d+",regex=True)])
        api("filters",dict(name="Regex",criteria=c))
        saved=api("filters")["filters"][-1]["criteria"]
        assert saved==c and api("search",saved)["total"]==1
        print("Boolean & RE2 OK")
        # Offline Thunderbird mbox tree, including orphan indexes and deleted records.
        tb = folder / "Local Folders"
        sub = tb / "Clienti.sbd" / "Rossi.sbd"
        sub.mkdir(parents=True)
        separator = b"From - Tue Dec 15 08:00:00 2026\r\n"
        def mail(n, status="0001"):
            return (f"X-Mozilla-Status: {status}\r\nX-Mozilla-Status2: 00000000\r\n"
                    f"Message-ID: <tb{n}@example.org>\r\nSubject: thundercase{n}\r\n"
                    "From: sender@example.org\r\nX-Gmail-Labels: Inbox\r\n\r\n"
                    "first line\r\nFrom a colleague\r\n>From quoted text\r\n").encode()
        for box in (tb/"Clienti", sub.parent/"Rossi", sub/"Archivio.2025"):
            (box.parent/(box.name+".msf")).write_bytes(b"// <!-- <mdb:mork:z -->\n")
        (tb/"Clienti").write_bytes(separator+mail(1)+separator+mail(2)+separator+mail(3,"0009"))
        (sub.parent/"Rossi").write_bytes(separator+mail(4))
        (sub/"Archivio.2025").write_bytes(separator+mail(5))
        (tb/"Sent").write_bytes(separator+mail(6))
        (tb/"Ghost.msf").write_bytes(b"Subject: fake index\r\n\r\n")
        def import_tb(path, dest="", expect="done"):
            jid=api("import/path",dict(root="i",path="Local Folders"+path,vfolder=dest))["job_id"]
            wait(lambda:api(f"jobs/{jid}")["status"] in ("done","error"))
            job=api(f"jobs/{jid}")
            assert job["status"]==expect, job
            return job
        result=import_tb("", "TestTB")["result"]
        assert result==dict(new=5,errors=0,duplicates=0,skipped_deleted=1,missing_stores=1),result
        assert api("search",dict(vfolder="TestTB/Clienti/Rossi"))["total"]==2
        assert api("search",dict(vfolder="TestTB/Clienti/Rossi/Archivio.2025"))["total"]==1
        assert api("search",dict(q="thundercase3"))["total"]==0
        record=api("search",dict(q="thundercase1"))["items"][0]
        assert api(f"emails/{record['id']}/eml",raw=True)==mail(1).replace(b">From ",b"From ")
        assert import_tb("/Clienti.msf")["result"]["duplicates"]==2
        assert api("search",dict(vfolder="Import/Clienti"))["total"]==2
        assert import_tb("/Sent","Other")["result"]["duplicates"]==1
        assert import_tb("/Ghost.msf",expect="error")["message"].find("Thunderbird")>=0
        assert import_tb("","TestTB")["result"]["duplicates"]==5
        print("Thunderbird OK")
        # An offline profile can contain mbox and Maildir stores side by side.
        mixed=folder/"Mixed"
        md=mixed/"Inbox"
        child=mixed/"Inbox.sbd"/"Family"
        partial=mixed/"NoIndex"
        for bucket in [md/"cur",md/"new",md/"tmp",child/"cur",partial/"cur"]:
            bucket.mkdir(parents=True)
        for store in [md,child]:
            store.with_suffix(".msf").write_bytes(b"// <!-- <mdb:mork:z -->")
        (mixed/"Old").write_bytes(separator+mail(20))
        (mixed/"Old.msf").write_bytes(b"index")
        (md/"cur"/"111.eml").write_bytes(mail(21,"0005"))
        (md/"new"/"222").write_bytes(mail(22,"0000"))
        (md/"tmp"/"partial.eml").write_bytes(mail(23))
        (md/"cur"/".hidden.eml").write_bytes(mail(24))
        (md/"cur"/"removed!2,T").write_bytes(mail(25))
        (md/"cur"/"removed.eml").write_bytes(mail(26,"0009"))
        (md/"cur"/"not-mail").write_bytes(b"some metadata")
        (child/"cur"/"333!2,FS").write_bytes(mail(27,"0000"))
        (partial/"cur"/"444").write_bytes(mail(28))
        (mixed/"Inbox.sbd"/"Legacy").write_bytes(separator+mail(29))
        def load_mixed(path="",dest="Archive"):
            jid=api("import/path",dict(root="i",path="Mixed"+path,vfolder=dest))["job_id"]
            wait(lambda:api(f"jobs/{jid}")["status"] in ("done","error"))
            job=api(f"jobs/{jid}")
            assert job["status"]=="done",job
            return job["result"]
        result=load_mixed()
        assert result==dict(new=6,errors=0,duplicates=0,skipped_deleted=2,missing_stores=0),result
        for n,vf in [(20,"Old"),(21,"Inbox"),(22,"Inbox"),(27,"Inbox/Family"),(28,"NoIndex"),(29,"Inbox/Legacy")]:
            item=api("search",dict(q=f"thundercase{n}"))["items"][0]
            info=api(f"emails/{item['id']}")
            assert [x["vfolder"] for x in info["locations"]]==["Archive/"+vf],info["locations"]
            if n in (21,27): assert item["seen"] and item["flagged"],item
            if n==22: assert not item["seen"] and not item["flagged"]
            if n in (21,22,27,28):
                payload=api(f"emails/{item['id']}/eml",raw=True)
                assert payload==mail(n,{21:"0005",28:"0001"}.get(n,"0000"))
        for n in (23,24,25,26):
            assert not api("search",dict(q=f"thundercase{n}"))["total"]
        assert load_mixed("/Inbox.msf","")["duplicates"]==2
        assert api("search",dict(vfolder="Import/Inbox"))["total"]==2
        assert load_mixed("/Inbox","Second")["duplicates"]==2
        assert api("search",dict(vfolder="Second/Inbox"))["total"]==2
        assert load_mixed("/Inbox/new","Third")["duplicates"]==1
        assert load_mixed("/Inbox/cur/111.eml","Fourth")["duplicates"]==1
        assert load_mixed()["duplicates"]==6
        print("Maildir + mbox OK")
        import gzip, zipfile, io
        def export_all(fmt=None, **options):
            jid=api("export",dict(format=fmt,**options) if fmt else {})["job_id"]
            wait(lambda:api(f"jobs/{jid}")["status"] in ("done","error"))
            job=api(f"jobs/{jid}")
            assert job["status"]=="done",job
            res=job["result"]
            data=api("exports/"+res["file"],raw=True)
            assert len(data)==res["size"]
            return data
        import sqlite3
        def credentials(data):
            assert data.startswith(b"SQLite format 3")
            path=root/"inspect.sqlite"
            path.write_bytes(data)
            conn=sqlite3.connect(path)
            try:
                assert conn.execute("SELECT count(*) FROM emails").fetchone()[0]>0
                return conn.execute("SELECT username,secret_enc,oauth_enc FROM accounts WHERE name='Test'").fetchone()
            finally:
                conn.close()
        default=export_all()
        saved=export_all("sqlite",include_credentials=True)
        assert credentials(default)==("test@example.org",None,None)
        _,secret,_=credentials(saved)
        assert secret and secret.encode() not in default and b"test-secret" not in saved
        assert credentials(export_all("sqlite",include_credentials=False))==credentials(default)
        assert credentials(export_all("sqlite",include_credentials=True))==credentials(saved)
        print("SQLite credential handling OK")
        def quoted(msg):
            return msg.replace(b"\n>From ",b"\n>>From ").replace(b"\nFrom ",b"\n>From ")
        one=export_all("mbox")
        assert one.startswith(b"From ") and one.count(quoted(mail(21,"0005")))==1
        assert gzip.decompress(export_all("mbox.gz"))==one
        for fmt in ["eml-folders","mbox-folders"]:
            with zipfile.ZipFile(io.BytesIO(export_all(fmt))) as z:
                assert not z.testzip()
                files={name:z.read(name) for name in z.namelist()}
                for path in ["Archive/Inbox/","Second/Inbox/","Archive/Inbox/Family/"]:
                    data=mail(27,"0000") if "Family" in path else mail(21,"0005")
                    if fmt=="eml-folders":
                        assert data in [v for k,v in files.items() if k.startswith(path) and k.endswith(".eml")],list(files)
                    else:
                        assert quoted(data) in files[path+"messages.mbox"]
        print("Full export OK")
        target=api("search",dict(q="thundercase21"))["items"][0]["id"]
        for sel in [dict(email_ids=[target]),dict(search=dict(q="thundercase21"))]:
            for fmt in ("mbox","mbox.gz","eml-folders","mbox-folders"):
                jid=api("archive/export",dict(format=fmt,**sel))["job_id"]
                wait(lambda:api(f"jobs/{jid}")["status"] in ("done","error"))
                job=api(f"jobs/{jid}")
                assert job["status"]=="done",job
                data=api("exports/"+job["result"]["file"],raw=True)
                if fmt.endswith("folders"):
                    with zipfile.ZipFile(io.BytesIO(data)) as z:
                        assert len(z.namelist())>=2
                        for fn in z.namelist():
                            assert z.read(fn).count(b"Message-ID:")==1 and b"<tb21@" in z.read(fn)
                else:
                    if fmt=="mbox.gz": data=gzip.decompress(data)
                    assert data.count(b"Message-ID:")==1 and b"<tb21@" in data
        print("Selection exports OK")
        from sync_test import test_batch
        def restart():
            global proc
            proc.terminate()
            proc.wait(timeout=15)
            proc=subprocess.Popen(cmd,cwd=root)
            wait(lambda:api("config"))
        test_batch(api,wait,restart, 55 if exe.endswith(".exe") else 2005,
                   None if exe.endswith(".exe") else root/"dati"/"archivio.sqlite",base)
        # Two independent imports, including more than one commit and one
        # automatic filter batch. Only the chosen job may change the archive.
        fid=api("filters",dict(name="Imported",criteria=dict(q="ImportBatchMarker")))["id"]
        for kind,params in [("export",dict(format="eml-folders")),
                            ("assign",dict(folder="ImportedBatch",exclusive=True))]:
            api(f"filters/{fid}/actions",dict(type=kind,params=params))
        def import_batch(path,expected):
            jid=api("import/path",dict(root="i",path=path))["job_id"]
            wait(lambda:api(f"jobs/{jid}")["status"] in ("done","waiting","error"))
            job=api(f"jobs/{jid}")
            assert job["status"]==expected,job
            return jid,job["result"]
        def message(i):
            return (f"From: t@example.org\r\nMessage-ID: <file-{i}@example.org>\r\n"
                    f"Subject: ImportBatchMarker {i}\r\n\r\nBody {i}\r\n").encode()
        before=len(api("exports"))
        single=folder/"single.eml"
        single.write_bytes(message(0))
        skip,r=import_batch("single.eml","waiting")
        assert r["new"]==1
        sub=folder/"Many"/"Nested"
        sub.mkdir(parents=True)
        n=205 if exe.endswith(".exe") else 2005
        with (sub/"batch.mbox").open("wb") as stream:
            for i in range(n):
                stream.write(b"From t@example.org Fri Dec 11 12:00:00 2026\n"+message(i)+b"\n")
        (sub.parent/"extra.eml").write_bytes(message(n))
        apply,r=import_batch("Many","waiting")
        assert r["new"]==n and r["duplicates"]==1 and not r["errors"],r
        restart()
        assert len(api("exports"))==before and not api("search",dict(vfolder="ImportedBatch"))["total"]
        assert api(f"jobs/{skip}")["status"]==api(f"jobs/{apply}")["status"]=="waiting"
        # A confirmed batch must not try to import from disk again.
        sub.parent.rename(folder/"Moved")
        endpoint=f"jobs/{apply}/filters"
        preview=api(endpoint+"/preview")
        assert preview["total"]==n and preview["filters"][-1]["count"]==n
        assert [x["type"] for x in preview["filters"][-1]["actions"]]==["export","assign"]
        assert api(f"jobs/{apply}")["status"]=="waiting"
        api(endpoint,dict(action="apply",token=preview["token"]))
        wait(lambda:api(f"jobs/{apply}")["status"] in ("done","error"))
        job=api(f"jobs/{apply}")
        assert job["status"]=="done" and job["result"]["duplicates"]==1,job
        assert api(f"jobs/{skip}")["status"]=="waiting"
        assert api("search",dict(vfolder="ImportedBatch"))["total"]==n
        exported=job["result"]["filters"][0]["steps"][0]["result"]["file"]
        with zipfile.ZipFile(io.BytesIO(api("exports/"+exported,raw=True))) as z:
            assert len(z.namelist())==n and not z.testzip()
            assert all(b"<file-0@" not in z.read(fn) for fn in z.namelist())
        api(f"jobs/{skip}/filters",dict(action="skip"))
        assert api(f"jobs/{skip}")["status"]=="done"
        _,r=import_batch("single.eml","done")
        assert r["duplicates"]==1 and r["new"]==0
        assert len(api("exports"))==before+1
        assert not any(j["type"]=="filter_run" for j in api("jobs"))
        print("File and folder filter batches OK",n)
        print("OK",version,sys.argv[1])
    finally:
        proc.terminate()
        proc.wait(timeout=15)
