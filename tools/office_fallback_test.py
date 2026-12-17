"""Linux end-to-end test. Requires LibreOffice Writer and Calc."""
import json, shutil, socket, sqlite3, subprocess, sys, tempfile, time
from pathlib import Path
from email.message import EmailMessage
from urllib.request import Request, urlopen

def run(root, installed):
    root.mkdir()
    exe=shutil.copy2(sys.argv[1],root)
    with socket.socket() as sock:
        sock.bind(("127.0.0.1",0))
        port=sock.getsockname()[1]
    tool="" if installed else "/nonexistent/test/soffice"
    (root/"MailArchiver.ini").write_text(f"[generale]\nporta={port}\n[strumenti]\nlibreoffice={tool}\n")
    folder=root/"importa"
    folder.mkdir()
    msg=EmailMessage()
    msg["From"]="demo@example.org"
    msg["Subject"]="Office test"
    msg.set_content("Test")
    for name in ["test.fodt","test.docx","empty.rtf","billing.fods","broken.docx"]:
        msg.add_attachment((root.parent/name).read_bytes(),maintype="application",subtype="octet-stream",filename=name)
    (folder/"demo.eml").write_bytes(msg.as_bytes())
    def get(path):
        with urlopen(f"http://127.0.0.1:{port}/api/index/"+path,timeout=10) as response:
            return json.load(response)
    def post(path,body):
        req=Request(f"http://127.0.0.1:{port}/api/"+path,json.dumps(body).encode(),{"Content-Type":"application/json"})
        with urlopen(req,timeout=10) as response:
            return json.load(response)
    proc=subprocess.Popen([exe,"--no-browser"],cwd=root,stdout=subprocess.DEVNULL)
    try:
        for i in range(100):
            try:
                post("import/path",dict(root="i",path=""))
                break
            except OSError:
                if i==99: raise
                time.sleep(.1)
        with sqlite3.connect(root/"dati"/"archivio.sqlite") as db:
            for i in range(450):
                rows={n:(s,m,e,t) for n,s,m,e,t in db.execute("SELECT filename,extract_status,extract_method,extract_error,text_content FROM parts WHERE filename IS NOT NULL AND filename<>''")}
                if len(rows)==5 and all(r[0] not in ("pending","running") for r in rows.values()): break
                time.sleep(.2)
            print(installed,{k:v[:3] for k,v in rows.items()},flush=True)
            assert rows["test.docx"][1]=="office"
            assert rows["broken.docx"][0]=="error"
            assert "zip/Office" in rows["broken.docx"][2]
            assert ("LibreOffice" in rows["broken.docx"][2])==installed
            if installed:
                assert "LibreOffice" in (rows["empty.rtf"][2] or "")
                assert rows["test.fodt"][1]=="libreoffice" and "WordMarker" in rows["test.fodt"][3]
                assert rows["billing.fods"][1]=="libreoffice"
                assert all(x in rows["billing.fods"][3] for x in ["NorthMarker","SouthMarker"])
                assert post("search",{"q":"SouthMarker"})["total"]==1
            else:
                assert rows["test.fodt"][0]=="skipped" and rows["empty.rtf"][1]=="rtf"
                # Simulate installing LibreOffice after indexing. The DOCX and
                # message body must remain untouched, including their timestamps.
                def preserved():
                    return db.execute("SELECT id,extracted_at,extract_status,text_content FROM parts WHERE is_body=1 OR filename='test.docx' ORDER BY id").fetchall()
                assert get("progress")["empty"]==4
                assert {r["filename"] for r in get("empty")["items"]}=={"broken.docx","billing.fods","empty.rtf","test.fodt"}
                before=preserved()
                assert len(before)==2
                proc.terminate()
                proc.wait(timeout=10)
                db.execute("UPDATE parts SET text_content=? WHERE filename='empty.rtf'",(" \t\r\n",))
                db.commit()
                (root/"MailArchiver.ini").write_text(f"[generale]\nporta={port}\n")
                proc=subprocess.Popen([exe,"--no-browser"],cwd=root,stdout=subprocess.DEVNULL)
                for i in range(100):
                    try:
                        job=post("reindex?only_empty=true",{})["job_id"]
                        break
                    except ConnectionRefusedError:
                        time.sleep(.1)
                    except OSError as err:
                        if getattr(err,"code",None) or i==99: raise
                        time.sleep(.1)
                for i in range(450):
                    status,result=db.execute("SELECT status,result FROM jobs WHERE id=?",(job,)).fetchone()
                    if status=="done" and not db.execute("SELECT 1 FROM parts WHERE extract_status IN ('pending','running')").fetchone(): break
                    time.sleep(.2)
                assert status=="done" and json.loads(result)["parts"]==4,(status,result)
                assert preserved()==before
                assert post("search",{"q":"SouthMarker"})["total"]==1
                assert db.execute("SELECT count(*) FROM parts WHERE extract_method='libreoffice'").fetchone()==(2,)
                assert get("progress")["empty"]==2
                assert {r["filename"] for r in get("empty")["items"]}=={"broken.docx","empty.rtf"}
                email_id=db.execute("SELECT id FROM emails LIMIT 1").fetchone()[0]
                db.executemany("INSERT INTO parts(email_id,path,content_type,size,extract_status) VALUES(?,?,?,30000,'done')",
                               [(email_id,"extra"+str(i),"application/pdf") for i in range(101)])
                db.commit()
                assert get("progress")["empty"]==103
                first=get("empty?type=application%2Fpdf")
                second=get("empty?type=application%2Fpdf&page=2")
                assert {t["content_type"]:t["n"] for t in first["types"]}["application/pdf"]==101
                assert first["more"] and len(first["items"])==100 and not second["more"] and len(second["items"])==1
                assert len({r["id"] for r in first["items"]+second["items"] if r["content_type"]=="application/pdf"})==101
                # Populate two pages of real DOCX parts, plus an image eligible
                # for OCR. Simulate an earlier extraction with no text.
                subtype="vnd.openxmlformats-officedocument.wordprocessingml.document"
                batch=EmailMessage()
                batch["Subject"]="MIME selection"
                batch.set_content("Test")
                for i in range(101):
                    batch.add_attachment((root.parent/"test.docx").read_bytes(),
                                         maintype="application",subtype=subtype,filename=f"doc{i}.docx")
                batch.add_attachment(bytes(30000),maintype="image",subtype="png",filename="keep.png")
                (folder/"batch.eml").write_bytes(batch.as_bytes())
                post("import/path",dict(root="i",path="batch.eml"))
                for i in range(300):
                    if db.execute("SELECT count(*) FROM parts WHERE (filename LIKE 'doc%.docx' OR filename='keep.png') AND extract_status NOT IN ('pending','running')").fetchone()==(102,): break
                    time.sleep(.1)
                else: raise TimeoutError("batch import")
                db.execute("UPDATE parts SET text_content=NULL,extract_status='done',extracted_at=1 WHERE filename LIKE 'doc%.docx' OR filename='keep.png'")
                db.commit()
                def other_parts():
                    return db.execute("SELECT * FROM parts WHERE filename NOT LIKE 'doc%.docx' ORDER BY id").fetchall()
                untouched=other_parts()
                query="type=application%2F"+subtype
                assert len(get("empty?page=2&"+query)["items"])==1
                job=post("reindex?only_empty=true&"+query,{})["job_id"]
                for i in range(300):
                    status,result=db.execute("SELECT status,result FROM jobs WHERE id=?",(job,)).fetchone()
                    if status=="done" and not db.execute("SELECT 1 FROM parts WHERE extract_status IN ('pending','running')").fetchone(): break
                    time.sleep(.1)
                assert status=="done" and json.loads(result)["parts"]==101
                assert db.execute("SELECT count(*) FROM parts WHERE filename LIKE 'doc%.docx' AND text_content LIKE '%WordMarker%'").fetchone()==(101,)
                assert untouched==other_parts()
                assert not get("empty?"+query)["items"]
                print("101 DOCX parts retried, PNG and other MIME types untouched")
                # More than the legacy 500 rows, including a non-failed DOCX.
                db.executemany("INSERT INTO parts(email_id,path,content_type,size,extract_status,extract_error) VALUES(?,?,?,30000,'error','timeout')",
                               [(email_id,"failed"+str(i),"application/pdf") for i in range(501)])
                db.execute("UPDATE parts SET text_content=NULL,extract_status='error',extract_error='timeout' WHERE filename LIKE 'doc%.docx' OR filename='keep.png'")
                db.execute("INSERT INTO parts(email_id,path,content_type,size,extract_status) VALUES(?,?,?,30000,'done')",
                           (email_id,"notfailed","application/"+subtype))
                db.commit()
                pdf=[get("errors?type=application%2Fpdf&page="+str(n)) for n in range(1,7)]
                assert len({r["id"] for page in pdf for r in page["items"]})==501
                assert len(pdf[-1]["items"])==1 and not pdf[-1]["more"] and pdf[4]["more"]
                counts={t["content_type"]:t["n"] for t in pdf[0]["types"]}
                assert counts["application/pdf"]==501 and counts["application/"+subtype]==101
                assert sum(pdf[0]["categories"].values())==501
                assert len(get("errors?limit=2"))==2
                assert len(get("errors?page=2&"+query)["items"])==1
                untouched=other_parts()
                job=post("reindex?only_errors=true&"+query,{})["job_id"]
                for i in range(300):
                    status,result=db.execute("SELECT status,result FROM jobs WHERE id=?",(job,)).fetchone()
                    if status=="done" and not db.execute("SELECT 1 FROM parts WHERE extract_status IN ('pending','running')").fetchone(): break
                    time.sleep(.1)
                assert status=="done" and json.loads(result)["parts"]==101
                assert not get("errors?page=1&"+query)["items"]
                assert untouched==other_parts()
                print("501 PDF failures across six pages, 101 DOCX failures retried, other parts unchanged")
                print("Empty count, types and filtered pagination OK")
                print("Selective retry OK: 4 queued, 2 recovered, DOCX and body unchanged")
    finally:
        proc.terminate()
        proc.wait(timeout=10)

with tempfile.TemporaryDirectory(prefix="ma office ") as d:
    p=Path(d)
    (p/"test.txt").write_text("WordMarker")
    for fmt in ["fodt","docx"]:
        subprocess.run(["soffice","-env:UserInstallation="+(p/"profile").as_uri(),"--headless","--convert-to",fmt,"test.txt"],cwd=p,check=True,timeout=40)
    (p/"empty.rtf").write_bytes(br"{\rtf1\ansi \par }")
    (p/"broken.docx").write_bytes(b"PK\x03\x04bad")
    sheets="".join(f'<table:table table:name="{n}"><table:table-row><table:table-cell office:value-type="string"><text:p>{n}Marker</text:p></table:table-cell></table:table-row></table:table>' for n in ("North","South"))
    (p/"billing.fods").write_text(f'''<?xml version="1.0"?>
<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0" xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" office:mimetype="application/vnd.oasis.opendocument.spreadsheet" office:version="1.2"><office:body><office:spreadsheet>{sheets}</office:spreadsheet></office:body></office:document>''')
    run(p/"installed",True)
    run(p/"missing",False)
