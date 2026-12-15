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
        print("OK",version,sys.argv[1])
    finally:
        proc.terminate()
        proc.wait(timeout=15)
