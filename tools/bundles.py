"""Pacchetti per la pagina Release di Gitea da una versione già presente in dist."""
from pathlib import Path
import hashlib
import shutil
import tarfile
import zipfile

version=Path("VERSION").read_text().strip()
folder=Path("dist")/("v"+version)
out=Path("build/bundles")/("v"+version)
out.mkdir(parents=True,exist_ok=True)
common=[]
for line in (folder/"SHA256SUMS").read_text().splitlines():
    digest,name=line.split("  ",1)
    path=folder/name
    if hashlib.sha256(path.read_bytes()).hexdigest()!=digest:
        raise SystemExit("Impronta errata: "+name)
    if path.suffix in (".deb",".rpm"):
        (out/name).write_bytes(path.read_bytes())
        continue
    if path.name.startswith("libpst_"): continue
    if path.parent==folder:
        common.append(path)
# Sorgenti corrispondenti al convertitore GPL distribuito con il pacchetto.
if any(out.glob("*.rpm")) and (folder/"libpst_0.6.76.orig.tar.gz").exists():
    shutil.copyfile(folder/"libpst_0.6.76.orig.tar.gz",out/"libpst_0.6.76.orig.tar.gz")
hashes=[hashlib.sha256(p.read_bytes()).hexdigest()+"  "+p.name+"\n" for p in sorted(out.iterdir()) if p.suffix in (".deb",".rpm") or p.name.startswith("libpst_")]
for target in sorted(folder.iterdir()):
    if not target.is_dir():
        continue
    base=f"MailArchiver-Light-{version}-{target.name}"
    files=common+[target/("MailArchiver.exe" if target.name.startswith("windows") else "MailArchiver")]
    if target.name.startswith("windows"):
        dest=out/(base+".zip")
        with zipfile.ZipFile(dest,"w",compression=zipfile.ZIP_DEFLATED) as z:
            for path in files:
                z.write(path,"MailArchiver/"+path.name)
    else:
        dest=out/(base+".tar.gz")
        with tarfile.open(dest,"w:gz") as t:
            for path in files:
                t.add(path,"MailArchiver/"+path.name)
    hashes.append(hashlib.sha256(dest.read_bytes()).hexdigest()+"  "+dest.name+"\n")
    print(dest)
(out/"SHA256SUMS").write_bytes("".join(hashes).encode())
