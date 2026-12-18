"""Loopback integration test. Exercise LIST before EXAMINE including modified UTF-7."""
import json, shutil, socket, socketserver, subprocess, sys, tempfile, threading, time
from pathlib import Path
from urllib.request import Request, urlopen

class Mailbox(socketserver.StreamRequestHandler):
    def handle(self):
        self.wfile.write(b"* OK IMAP4rev1\r\n")
        for line in self.rfile:
            tag, cmd = line.decode().strip().split(" ", 1)
            data = ""
            if cmd.startswith("CAPABILITY"):
                data = "* CAPABILITY IMAP4rev1\r\n"
            elif cmd.startswith("LIST"):
                for name in ("Calendario","Calendario/NTSR - ferie","Calendar","Calendrier","Kalender",
                             "Calend&AOE-rio","Custom/Ferie","INBOX","INBOX/Calendario","Calendar notes"):
                    data += f'* LIST () "/" "{name}"\r\n'
                data += '* LIST () "." "Calendar.Work"\r\n* LIST (\\Calendar) "/" "Other"\r\n'
            elif cmd.startswith(("EXAMINE","SELECT")):
                self.server.opened.add(cmd.split(" ",1)[1].strip('"'))
                data="* OK [UIDVALIDITY 123] valid\r\n"
            elif cmd.startswith("UID SEARCH"):
                data="* SEARCH\r\n"
            self.wfile.write((data+tag+" OK done\r\n").encode())
            if cmd.startswith("LOGOUT"):
                return

def test_calendar(binary):
    with tempfile.TemporaryDirectory() as td, socketserver.TCPServer(("127.0.0.1",0),Mailbox) as server:
        server.opened=set()
        threading.Thread(target=server.serve_forever,daemon=True).start()
        with socket.socket() as sock:
            sock.bind(("127.0.0.1",0))
            port=sock.getsockname()[1]
        Path(td,"MailArchiver.ini").write_text(f"[generale]\nporta={port}\n")
        proc=subprocess.Popen([shutil.copy2(binary,td),"--no-browser"],cwd=td,stdout=subprocess.DEVNULL)
        def api(path,body=None):
            data=json.dumps(body).encode() if body is not None else None
            return json.load(urlopen(Request(f"http://127.0.0.1:{port}/api/"+path,data,
                {"Content-Type":"application/json"}),timeout=10))
        try:
            for _ in range(100):
                try:
                    api("accounts")
                    break
                except OSError:
                    time.sleep(.1)
            for name,provider,exc in [("MS","office365","Custom/*"),("IMAP","generic",""),("override","office365","+Calendar")]:
                server.opened.clear()
                acc=api("accounts",dict(name=name,username="test",password="test",provider=provider,
                    folders_exclude=exc,host="127.0.0.1",port=server.server_address[1],use_ssl=False))["id"]
                job=api(f"accounts/{acc}/sync",{})["job_id"]
                for _ in range(150):
                    j=api(f"jobs/{job}")
                    if j["status"] in ("done","error"): break
                    time.sleep(.1)
                assert j["status"]=="done",j
                if name=="MS":
                    assert server.opened=={"INBOX","INBOX/Calendario","Calendar notes"},server.opened
                else:
                    assert "Calendario/NTSR - ferie" in server.opened,server.opened
                print(name,"OK",len(server.opened))
        finally:
            proc.terminate()
            proc.wait(timeout=10)
            server.shutdown()

if __name__=="__main__":
    test_calendar(sys.argv[1])
