"""Run against the Linux binary using a disposable profile."""
import gzip
from pathlib import Path
exec(Path("tools/test_light_extensions.py").read_text().split('        for i,suffix')[0]+"""
        for i,ext in enumerate(['mbox.gz','mbx.gz']):
            p=folder/('letters.'+ext)
            p.write_bytes(gzip.compress(b'From a Fri Jan 01 00:00:00 2021\\n'+message(i).as_bytes()))
            jid=api('import/path',dict(root='i',path=p.name))['job_id']
            wait(lambda:api(f'jobs/{jid}')['status']=='done')
            assert api(f'jobs/{jid}')['result']['new']==1
        db=sqlite3.connect(root/'dati/archivio.sqlite')
        with db:
            db.execute("INSERT INTO jobs(type,status,params,created_at) VALUES ('imap_delete','held','{}',1)")
            db.execute("INSERT INTO filters(name,position,enabled,criteria,actions,created_at) VALUES('keep',1,1,'{}','[]',1)")
        db.close()
        for keep,password in [(False,''),(True,''),(True,'test-only-portable')]:
            j=api('export',dict(format='sqlite',include_credentials=bool(password),password=password,pending=keep,keep_filters=keep))['job_id']
            wait(lambda:api(f'jobs/{j}')['status'] in ('done','error'))
            row=api(f'jobs/{j}')
            assert row['status']=='done',row
            tmpdb=root/'check.sqlite'
            tmpdb.write_bytes(api('exports/'+row['result']['file'],raw=True))
            check=sqlite3.connect(tmpdb)
            assert check.execute("SELECT enabled FROM filters WHERE name='keep'").fetchone()[0]==keep
            assert check.execute("SELECT count(*) FROM jobs WHERE status='held'").fetchone()[0]==keep
            check.close()
        print('gzip mailboxes and backup modes OK')
    finally:
        proc.terminate()
        proc.wait()
""")
