"""Integration test using an isolated Light profile."""
import gzip
from pathlib import Path
exec(Path("tools/test_light_extensions.py").read_text().split('        for i,suffix')[0]+"""
        p=dict(backup=1,verify=1,reserve=1,limit=1,keep=1)
        assert api("protection",p)==p
        db=sqlite3.connect(root/'dati/archivio.sqlite')
        def completed(kind):
            return db.execute("SELECT count(*) FROM jobs WHERE type=? AND status='done'",(kind,)).fetchone()[0]
        wait(lambda:completed("export") and completed("integrity"))
        with db:db.execute("DELETE FROM meta WHERE key='last_backup'")
        wait(lambda:completed("export")==2)
        assert len(list(root.rglob("mailarchive-auto-*.sqlite")))==1
        data=gzip.compress(b'From a Fri Jan 01 00:00:00 2021'+bytes([10])+message(5).as_bytes())
        for i,buf in enumerate([data[:-3],data[:-8]+bytes(8)]):
            f=folder/f"bad{i}.mbox.gz"
            f.write_bytes(buf)
            j=api('import/path',dict(root='i',path=f.name))['job_id']
            wait(lambda:api(f'jobs/{j}')['status'] in ('done','error'))
            assert api(f'jobs/{j}')['status']=='error',api(f'jobs/{j}')
        assert api("protection")["alerts"]
        api("protection",dict(p,reserve=1000000))
        assert api("protection")["low"]
        api("protection",dict(p,reserve=1,backup=0,verify=0))
        proc.kill()
        proc.wait()
        with db:
            jid=db.execute("INSERT INTO jobs(type,status,params,created_at) VALUES('imap_sync','running',?,1)",
                           (json.dumps(dict(sync_filters=[],automatic=True)),)).lastrowid
        proc=subprocess.Popen(cmd,cwd=root)
        wait(lambda:db.execute("SELECT status FROM jobs WHERE id=?",(jid,)).fetchone()[0]=="held")
        print("Protection and interrupted filter recovery OK")
    finally:
        proc.terminate()
        proc.wait()
""")
