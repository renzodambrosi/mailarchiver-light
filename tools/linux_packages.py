"""Pacchetti per APT e DNF. Non esegue script sul sistema di destinazione."""
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

NAME = "mailarchiver-light"
LANGS = ("ita","eng","fra","deu")

def build(stage,version):
    subprocess.run(["bash","build-env/rocky.sh",str(stage.resolve())],check=True)
    build_deb(stage,version)


def build_deb(stage,version):
    binary=stage/"linux-x86_64/MailArchiver"
    symbols=subprocess.check_output(["objdump","-T",binary],text=True)
    needed=subprocess.check_output(["objdump","-p",binary],text=True)
    glibc=max(tuple(map(int,v.split("."))) for v in re.findall(r"GLIBC_([0-9.]+)",symbols))
    minimum=".".join(map(str,glibc))
    deb=[f"libc6 (>= {minimum})","libgcc-s1","libcurl4t64 | libcurl4","ca-certificates",
         "libssl3 | libssl3t64","libbz2-1.0","liblzma5","imagemagick","xdg-utils","x-terminal-emulator","poppler-utils","ghostscript","pst-utils","tesseract-ocr"]
    deb.extend("tesseract-ocr-"+lang for lang in LANGS)
    if "libsodium.so." in needed:
        soname=re.search(r"libsodium\.so\.(\d+)",needed).group(1)
        deb.append("libsodium"+soname)
    if "libstdc++.so" in needed:
        deb.append("libstdc++6")
    with tempfile.TemporaryDirectory() as tmp:
        top=Path(tmp)
        payload=top/"payload"
        def install(src,dest,mode=0o644):
            target=payload/dest
            target.parent.mkdir(parents=True,exist_ok=True)
            shutil.copyfile(src,target)
            target.chmod(mode)
        install(binary,"usr/bin/"+NAME,0o755)
        install("packaging/"+NAME+".desktop","usr/share/applications/"+NAME+".desktop")
        install("packaging/"+NAME+".svg","usr/share/icons/hicolor/scalable/apps/"+NAME+".svg")
        install("third_party/re2/LICENSE","usr/share/doc/"+NAME+"/RE2-LICENSE.txt")
        for doc in ["LICENSE","THIRD-PARTY.txt","README.en.md","MailArchiver.example.ini","MailArchiver Manual.rtf","README.md","Manuale MailArchiver.rtf","MailArchiver.esempio.ini","LIBSODIUM-LICENSE.txt"]:
            install(stage/doc,"usr/share/doc/"+NAME+"/"+doc)
        metadata=payload/"DEBIAN"
        metadata.mkdir()
        (metadata/"control").write_text(f"""Package: {NAME}
Version: {version}-1
Section: mail
Priority: optional
Architecture: amd64
Maintainer: Mail Archiver Light <noreply@localhost>
Depends: {', '.join(deb)}
Description: Archivio locale di posta con ricerca e OCR
 Applicazione monoutente con interfaccia web locale, SQLite e IMAP.
""")
        for directory in payload.rglob("*"):
            if directory.is_dir():
                directory.chmod(0o755)
        subprocess.run(["dpkg-deb","-Zxz","--root-owner-group","--build",str(payload),
                        str(stage/f"{NAME}_{version}-1_amd64.deb")],check=True)
