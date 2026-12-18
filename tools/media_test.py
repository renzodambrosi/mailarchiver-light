"""Integration with synthetic MIME and Office fixtures. Needs Pillow, DejaVu Sans and optionally Tesseract."""
from email.message import EmailMessage
from io import BytesIO
from pathlib import Path
import tempfile, sqlite3, shutil, socket, subprocess, sys, json, time, zipfile, re
from urllib.request import Request, urlopen
from PIL import Image,ImageDraw,ImageFont

image=Image.new("RGB",(1600,500),"white")
draw=ImageDraw.Draw(image)
font=ImageFont.truetype("DejaVuSans.ttf",70)
for y,word in enumerate(["ORANGE MOUNTAIN","BLUE OCEAN","GREEN FOREST"]):
    draw.text((40,50+120*y),word,fill="black",font=font)
def pixels(fmt):
    buffer=BytesIO()
    image.save(buffer,fmt)
    return buffer.getvalue()
jpg=pixels("JPEG")
assert len(jpg)>15000
def office(path,media):
    buf=BytesIO()
    with zipfile.ZipFile(buf,"w") as z:
        z.writestr(path,"<text:p>NativeMarker</text:p>")
        for n in ("one","two"):
            z.writestr(media+"/"+n+".jpg",jpg)
    return buf.getvalue()

with tempfile.TemporaryDirectory() as d:
    p=Path(d)
    exe=shutil.copy2(sys.argv[1],p)
    ocr="--ocr" in sys.argv
    with socket.socket() as sock:
        sock.bind(("127.0.0.1",0))
        port=sock.getsockname()[1]
    (p/"MailArchiver.ini").write_text(f"[generale]\nporta={port}\n[indicizzazione]\nocr=si\nlang_priority=en\nocr_max_immagini_office={100 if ocr else 0}\n")
    folder=p/"importa"
    folder.mkdir()
    for kind in ["html","plain","docs"]:
        msg=EmailMessage()
        msg["Subject"]=kind
        msg["From"]="demo@example.org"
        msg["Message-ID"]=f"<{kind}@example.org>"
        if kind=="html":
            msg.set_content('<html><body>Body<img src="cid:test"></body></html>',subtype="html")
            msg.add_related(pixels("PNG"),maintype="image",subtype="png",cid="<test>")
        else:
            msg.set_content("Body")
        if kind!="docs":
            msg.add_attachment(jpg,maintype="application",subtype="octet-stream",filename="picture.JPG")
            msg.add_attachment(pixels("WEBP"),maintype="image",subtype="webp",filename="picture.webp")
            msg.add_attachment(b'<svg xmlns="http://www.w3.org/2000/svg" width="100" height="100"><circle r="30"/></svg>',maintype="image",subtype="svg+xml",filename="circle.svg")
        else:
            for ext,path,media in [("docx","word/document.xml","word/media"),("xlsx","xl/worksheets/sheet1.xml","xl/media"),("pptx","ppt/slides/slide1.xml","ppt/media"),("odt","content.xml","Pictures")]:
                msg.add_attachment(office(path,media),maintype="application",subtype="octet-stream",filename="report."+ext)
        (folder/(kind+".eml")).write_bytes(msg.as_bytes())
    proc=subprocess.Popen([exe,"--no-browser"],cwd=p,stdout=subprocess.DEVNULL)
    base=f"http://127.0.0.1:{port}"
    def post(path,data):
        with urlopen(Request(base+"/api/"+path,json.dumps(data).encode(),{"Content-Type":"application/json"}),timeout=10) as r:
            return json.load(r)
    try:
        for i in range(100):
            try:
                post("import/path",dict(root="i",path=""))
                break
            except OSError:
                if i==99: raise
                time.sleep(.1)
        with sqlite3.connect(p/"dati"/"archivio.sqlite") as db:
            for i in range(600):
                rows=db.execute("SELECT filename,extract_status,text_content,ocr FROM parts WHERE filename LIKE 'report.%'").fetchall()
                if len(rows)==4 and all(s=="done" for _,s,_,_ in rows): break
                time.sleep(.1)
            assert len(rows)==4
            for name,status,text,used in rows:
                assert used==ocr and "NativeMarker" in text and text.upper().count("MOUNTAIN")==int(ocr),(name,status,text,used)
            if ocr: assert post("search",{"q":"MOUNTAIN"})["total"]>=1
            for id,subject in db.execute("SELECT id,subject FROM emails WHERE subject!='docs'"):
                html=urlopen(base+f"/api/emails/{id}/html").read().decode()
                links=re.findall(r"""<img[^>]+src=['"]([^'"]+)""",html)
                assert len(set(links))==len(links)==(4 if subject=="html" else 3),html
                types=[]
                for link in links:
                    with urlopen(base+link) as r:
                        types.append(r.headers.get_content_type())
                        if types[-1]=="image/jpeg": assert r.read()==jpg
                        if types[-1]=="image/svg+xml": assert "sandbox" in r.headers["Content-Security-Policy"]
                assert {"image/jpeg","image/webp","image/svg+xml"}<=set(types)
                if "--browser" in sys.argv and subject=="plain":
                    wrapper=p/"viewer.html"
                    wrapper.write_text(f'<iframe sandbox="allow-popups allow-popups-to-escape-sandbox" width="1000" height="950" src="{base}/api/emails/{id}/html"></iframe>')
                    snap=p/"screen.png"
                    subprocess.run(["chromium","--headless","--disable-gpu","--disable-background-networking","--no-first-run",
                                    "--user-data-dir="+str(p/"profile"),"--window-size=1100,1000","--virtual-time-budget=3000",
                                    "--screenshot="+str(snap),wrapper.as_uri()],capture_output=True,check=True,timeout=45)
                    rendered=Image.open(snap).convert("L")
                    for y in (95,440):
                        assert sum(rendered.crop((40,y,960,y+215)).histogram()[:100])>2000,"missing preview"
                print(subject,types)
            print("Office OCR, deduplication and native text OK",ocr)
    finally:
        proc.terminate()
        proc.wait(timeout=10)
