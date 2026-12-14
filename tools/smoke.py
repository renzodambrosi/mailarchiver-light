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

def api(path, body=None, raw=False):
    data=None if body is None else json.dumps(body).encode()
    with urlopen(Request(base+path,data,{"Content-Type":"application/json"}),timeout=5) as r:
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
        print("OK",version,sys.argv[1])
    finally:
        proc.terminate()
        proc.wait(timeout=15)
