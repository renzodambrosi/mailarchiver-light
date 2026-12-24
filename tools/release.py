"""Una release coordinata per Linux e Windows, con indice e impronte SHA-256."""
import argparse
import hashlib
import platform
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

def run(*cmd):
    subprocess.run(cmd, check=True)

def package(version, targets):
    dist=Path("dist")
    dist.mkdir(exist_ok=True)
    dest=dist/("v"+version)
    if dest.exists():
        raise SystemExit(f"{dest} esiste già, nessun file sovrascritto")
    with tempfile.TemporaryDirectory(dir=dist) as temp:
        stage=Path(temp)
        for target in targets:
            exe="MailArchiver.exe" if target=="windows" else "MailArchiver"
            source=Path("build")/target/exe
            if ("Mail Archiver Light "+version+" avviato").encode() not in source.read_bytes():
                raise SystemExit(f"Versione errata in {source}")
            arch="native" if target=="macos" else "x86_64"
            folder=stage/(target+"-"+arch)
            folder.mkdir()
            shutil.copy2(source,folder/exe)
        for item in ["MailArchiver.esempio.ini","MailArchiver.example.ini","README.md","LICENSE","THIRD-PARTY.txt","README.en.md","CHANGELOG.md","VERSION","LIBSODIUM-LICENSE.txt"]:
            shutil.copy2(item,stage/item)
        run(sys.executable,"tools/manuale.py",str(stage/"Manuale MailArchiver.rtf"))
        run(sys.executable,"tools/manuale.py",str(stage/"MailArchiver Manual.rtf"),"--en")
        run(sys.executable,"tools/check_docs.py",str(stage))
        if "linux" in targets:
            from linux_packages import build
            build(stage,version)
        shutil.copy2("third_party/re2/LICENSE",stage/"RE2-LICENSE.txt")
        for filename in ("update.py","release-key.asc"):
            shutil.copy2(Path("tools")/filename,stage/filename)
        hashes=[]
        for path in sorted(stage.rglob("*")):
            if path.is_file():
                digest=hashlib.sha256(path.read_bytes()).hexdigest()
                hashes.append(digest+"  "+path.relative_to(stage).as_posix()+"\n")
        (stage/"SHA256SUMS").write_bytes("".join(hashes).encode())
        shutil.copy2(stage/"Manuale MailArchiver.rtf","Manuale MailArchiver.rtf")
        shutil.copy2(stage/"MailArchiver Manual.rtf","MailArchiver Manual.rtf")
        stage.rename(dest)
    print("Release pronta:",dest)

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--initial",action="store_true",help="Solo per la prima pubblicazione di binari già compilati")
    parser.add_argument("--mac",action="store_true",help="Includi una build macOS già compilata con la nuova versione")
    args=parser.parse_args()
    version_file=Path("VERSION")
    previous=version_file.read_text().strip()
    targets=["linux","windows"]
    if args.mac:
        targets.append("macos")
    if args.initial:
        if list(Path("dist").glob("v*")):
            parser.error("Esiste già uno storico")
        return package(previous,targets)
    if platform.system()!="Linux" or platform.machine()!="x86_64":
        parser.error("Per la release coordinata usa Linux x86_64 con MinGW-w64")
    major,minor,patch=map(int,previous.split("."))
    version=f"{major}.{minor}.{patch+1}"
    if Path("dist","v"+version).exists():
        parser.error("Release già esistente")
    try:
        version_file.write_text(version+"\n")
        for target in ("linux","windows"):
            run("make","-j4","PLATFORM="+target)
        run(sys.executable,"tools/smoke.py","build/linux/MailArchiver")
        if shutil.which("wine"):
            run(sys.executable,"tools/smoke.py","build/windows/MailArchiver.exe")
        package(version,targets)
    except BaseException:
        version_file.write_text(previous+"\n")
        raise

if __name__=="__main__":
    main()
