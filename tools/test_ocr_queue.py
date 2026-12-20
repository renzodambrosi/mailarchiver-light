"""Portable Light integration test with real Tesseract or a deliberately stalled helper."""
import io, json, struct, shutil, socket, sqlite3, subprocess, sys, tempfile, time
from pathlib import Path
from email.message import EmailMessage
from urllib.request import Request, urlopen


def run(binary, simulated):
    with tempfile.TemporaryDirectory() as tmp:
        root=Path(tmp)
        exe=shutil.copy2(binary,root)
        with socket.socket() as sock:
            sock.bind(("127.0.0.1",0))
            port=sock.getsockname()[1]
        helper=""
        if simulated:
            helper="\n[strumenti]\ntesseract = "+str(Path(simulated).resolve())+"\n"
            # A big-endian TIFF directory with tile data beyond EOF.
            broken = b"MM" + struct.pack(">HIH",42,8,2)
            broken += struct.pack(">HHII",324,4,1,38)
            broken += struct.pack(">HHIII",325,4,1,512,0)
            parts=[b"hang",b"bad",broken,b"valid"]
        else:
            from PIL import Image,ImageDraw,ImageFont
            im=Image.new("RGB",(900,400),"white")
            ImageDraw.Draw(im).text((40,150),"ARCHIVE TEST 1234",fill="black",font=ImageFont.load_default(size=60))
            out=io.BytesIO()
            im.save(out,format="TIFF")
            data=out.getvalue()
            parts=[data[:-12],data[:50000],data]
        (root/"MailArchiver.ini").write_text(f"[generale]\nporta={port}\n[indicizzazione]\nprocessi=1\nlingue=en\nocr_min_byte=0\nocr_timeout_immagine=2\n"+helper)
        folder=root/"importa"
        folder.mkdir()
        msg=EmailMessage()
        msg["From"]="sample@example.test"
        msg["Subject"]="Queue"
        msg.set_content("Test")
        for i,raw in enumerate(parts):
            msg.add_attachment(raw,maintype="image",subtype="tiff",filename=f"{i}.tif")
        (folder/"test.eml").write_bytes(msg.as_bytes())
        proc=subprocess.Popen([exe,"--no-browser"],cwd=root)
        try:
            url=f"http://127.0.0.1:{port}/api/"
            for _ in range(150):
                try:
                    with urlopen(url+"accounts",timeout=3):break
                except OSError:time.sleep(.2)
            payload=json.dumps(dict(root="i",path="test.eml")).encode()
            with urlopen(Request(url+"import/path",payload,{"Content-Type":"application/json"}),timeout=10) as r:
                assert json.load(r)["job_id"]
            with sqlite3.connect(root/"dati/archivio.sqlite") as db:
                for _ in range(150):
                    rows=db.execute("SELECT extract_status,extract_error,text_content FROM parts WHERE filename LIKE '%.tif' ORDER BY filename").fetchall()
                    if len(rows)==len(parts) and all(r[0] in ("done","error","skipped") for r in rows):break
                    time.sleep(.2)
                print(rows,flush=True)
                assert [r[0] for r in rows]==["error"]*(len(parts)-1)+["done"]
                assert "1234" in rows[-1][2]
                if simulated:
                    assert "timeout" in rows[0][1]
                    assert "TIFF" in rows[2][1]
                    assert "diagnostic" not in rows[-1][2]
        finally:
            proc.terminate()
            proc.wait(timeout=10)


if __name__=="__main__":
    run(sys.argv[1],sys.argv[2] if len(sys.argv)>2 else None)
