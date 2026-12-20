"""Integration with isolated credentials. Requires openssl, LibreOffice, ImageMagick, Tesseract and Tika App."""
import imaplib, io, json, os, shutil, socket, sqlite3, ssl, subprocess, sys, tarfile, tempfile, time
from email.message import EmailMessage
from pathlib import Path
from urllib.request import urlopen, Request


def port():
    with socket.socket() as s:
        s.bind(("127.0.0.1",0))
        return s.getsockname()[1]


def api(path,body=None,raw=False):
    data=None if body is None else json.dumps(body).encode()
    with urlopen(Request(url+path,data,{"Content-Type":"application/json"}),timeout=45) as r:
        return r.read() if raw else json.load(r)


def wait(fn):
    for _ in range(250):
        if proc.poll() is not None: raise RuntimeError("Exited")
        try:
            value=fn()
            if value:return value
        except ConnectionError:pass
        time.sleep(.2)
    raise RuntimeError("Timeout")


def message(i):
    msg=EmailMessage()
    msg["From"]="sample@example.test"
    msg["Subject"]="NewFeatureTest"
    msg["Message-ID"]=f"<{i}@example.test>"
    msg.set_content(str(i))
    return msg


with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    exe=shutil.copy2(sys.argv[1],root)
    web,imap,imaps=port(),port(),port()
    url=f"http://127.0.0.1:{web}/api/"
    if os.getenv("TLS_FIXTURE"):
        for name in ("cert.pem","key.pem"):shutil.copy(Path(os.environ["TLS_FIXTURE"])/name,root)
    else:
        subprocess.run(["openssl","req","-newkey","rsa:2048","-nodes","-x509","-subj","/CN=localhost",
                        "-addext","subjectAltName=IP:127.0.0.1","-days","1","-keyout","key.pem","-out","cert.pem"],
                       cwd=root,check=True,stderr=subprocess.DEVNULL)
    ini=(f"[generale]\nporta={web}\n[imap_deposito]\nporta={imap}\nporta_tls={imaps}\ncertificato=cert.pem\nchiave=key.pem\n"
         "[indicizzazione]\nlingue=en\nocr_min_byte=0\n[strumenti]\ntika="+(str(Path(sys.argv[2]).resolve()) if len(sys.argv)>2 else "")+"\n")
    (root/"MailArchiver.ini").write_text(ini)
    folder=root/"importa"
    folder.mkdir()
    cmd=[exe,"--no-browser"]
    if exe.endswith(".exe") and os.name!="nt":cmd.insert(0,"wine")
    proc=subprocess.Popen(cmd,cwd=root)
    try:
        from urllib.error import URLError
        for _ in range(120):
            try:
                cfg=api("config")
                break
            except URLError:time.sleep(.25)
        else:raise RuntimeError("Server did not start")
        assert cfg["imap_tls"],cfg["tools"]
        for i,suffix in enumerate([".tar.bz2",".tbz2",".tar.xz"]):
            raw=message(i).as_bytes()
            p=folder/("mail"+suffix)
            with tarfile.open(p,"w:xz" if i==2 else "w:bz2") as t:
                info=tarfile.TarInfo("deep/test.eml")
                info.size=len(raw)
                t.addfile(info,io.BytesIO(raw))
            job=api("import/path",dict(root="i",path=p.name))["job_id"]
            wait(lambda:api(f"jobs/{job}")["status"] in ("done","error"))
            done=api(f"jobs/{job}")
            assert done["result"]["new"]==1,done
        print("Compressed TAR OK")
        if len(sys.argv)>2:
            assert cfg["tools"]["magick"]
            msg=message(4)
            rtf=b"{\\rtf1\\ansi PreviewText}"
            msg.add_attachment(rtf,maintype="application",subtype="rtf",filename="hello.rtf")
            (root/"letter.rtf").write_bytes(rtf)
            subprocess.run(["libreoffice","-env:UserInstallation="+(root/"lo-test").as_uri(),"--headless","--convert-to","docx","letter.rtf"],cwd=root,check=True)
            docx=(root/"letter.docx").read_bytes()
            msg.add_attachment(docx,maintype="application",subtype="vnd.openxmlformats-officedocument.wordprocessingml.document",filename="letter.docx")
            msg.add_attachment(b"TextViaTika",maintype="application",subtype="x-unknown",filename="data.bin")
            png=subprocess.check_output(["convert","-size","900x220","xc:white","-font","DejaVu-Sans","-pointsize","62","-draw","text 70,130 'ARCHIVE 1234'","png:-"])
            for name,data in [("bad.png",png[:49]),("ok.png",png)]:
                msg.add_attachment(data,maintype="image",subtype="png",filename=name)
            (folder/"preview.eml").write_bytes(msg.as_bytes())
            api("import/path",dict(root="i",path="preview.eml"))
            with sqlite3.connect(root/"dati/archivio.sqlite") as db:
                def part(name):
                    return db.execute("SELECT email_id,path,extract_status,extract_method,text_content,extract_error FROM parts WHERE filename=?",(name,)).fetchone()
                eid,path,*_=wait(lambda:part("hello.rtf"))
                route=f"emails/{eid}/parts/{path}"
                assert api(route,raw=True)==rtf
                pdf=api(route+"?preview=1",raw=True)
                assert pdf.startswith(b"%PDF")
                eid,path,*_=wait(lambda:part("letter.docx"))
                route=f"emails/{eid}/parts/{path}"
                assert api(route,raw=True)==docx
                converted=api(route+"?preview=1",raw=True)
                assert converted.startswith(b"%PDF")
                print("DOCX preview and original OK")
                msg=message(5)
                msg.add_attachment(pdf,maintype="application",subtype="pdf",filename="sample.pdf")
                (folder/"pdf.eml").write_bytes(msg.as_bytes())
                api("import/path",dict(root="i",path="pdf.eml"))
                eid,path,*_=wait(lambda:part("sample.pdf"))
                assert api(f"emails/{eid}/parts/{path}?preview=1",raw=True)==pdf
                print("PDF and Office preview OK")
                wait(lambda:all(part(n)[2] not in ("pending","running") for n in ("data.bin","ok.png","bad.png")))
                for n in ("data.bin","ok.png","bad.png"):print(n,str(part(n))[:200])
                assert part("data.bin")[3]=="tika" and "TextViaTika" in part("data.bin")[4]
                assert part("bad.png")[2]=="error" and "1234" in part("ok.png")[4]
        data=os.urandom(3*1024*1024+15)
        big=message(444)
        big.add_attachment(data,maintype="application",subtype="octet-stream",filename="random.bin")
        raw=big.as_bytes()
        (folder/"stream.eml").write_bytes(raw)
        jid=api("import/path",dict(root="i",path="stream.eml"))["job_id"]
        wait(lambda:api(f"jobs/{jid}")["status"]=="done")
        eid=api("search",dict(q="random.bin"))["items"][0]["id"]
        assert api(f"emails/{eid}/eml",raw=True)==raw
        assert api(f"emails/{eid}/parts/2",raw=True)==data
        jid=api("export",dict(format="tgz"))["job_id"]
        wait(lambda:api(f"jobs/{jid}")["status"] in ("done","error"))
        result=api(f"jobs/{jid}")["result"]
        with tarfile.open(fileobj=io.BytesIO(api("exports/"+result["file"],raw=True))) as tar:
            assert tar.extractfile(f"{eid}.eml").read()==raw
        print("Streaming and tgz OK")
        fid=api("filters",dict(name="Deposit",criteria=dict(q="NewFeatureTest")))["id"]
        api(f"filters/{fid}/actions",dict(type="assign",params=dict(folder="Deposited",exclusive=True)))
        api("imap/enabled",dict(enabled=True))
        wait(lambda:api("config")["imap_running"])
        with imaplib.IMAP4_SSL("127.0.0.1",imaps,ssl_context=ssl.create_default_context(cafile=str(root/"cert.pem")),timeout=10) as tls:
            tls.login(cfg["imap_user"],cfg["imap_password"])
            assert "STARTTLS" not in tls.capabilities
        print("IMAPS OK")
        with imaplib.IMAP4("127.0.0.1",imap,timeout=10) as server:
            assert "LOGINDISABLED" in server.capabilities
            try:server.login("dummy","dummy")
            except imaplib.IMAP4.error:pass
            else:raise AssertionError()
            server.starttls(ssl.create_default_context(cafile=str(root/"cert.pem")))
            server.login(cfg["imap_user"],cfg["imap_password"])
            for i in [6,7,7]:server.append("INBOX",None,None,message(i).as_bytes())
            jobs=[j for j in api("jobs") if j["type"]=="deposit"]
            assert len(jobs)==1 and jobs[0]["status"]=="waiting",jobs
            endpoint="jobs/"+str(jobs[0]["id"])+"/filters"
            preview=api(endpoint+"/preview")
            assert preview["total"]==2,preview
            api(endpoint,dict(action="apply",token=preview["token"]))
            wait(lambda:api("search",dict(vfolder="Deposited"))["total"]==2)
            api("deposit/filters",dict(enabled=True))
            for i in [8,9]:server.append("INBOX",None,None,message(i).as_bytes())
            wait(lambda:api("search",dict(vfolder="Deposited"))["total"]==4)
            assert len([j for j in api("jobs") if j["type"]=="deposit"])==2
        print("TLS, manual and automatic batches OK")
    finally:
        proc.terminate()
        proc.wait(timeout=10)
