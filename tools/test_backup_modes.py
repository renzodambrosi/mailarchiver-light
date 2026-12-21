"""Run against the Linux binary using a disposable profile."""
import gzip
from pathlib import Path
exec(Path("tools/test_light_extensions.py").read_text().split('        for i,suffix')[0]+"""
        for i,ext in enumerate(['mbox.gz','mbx.gz']):
            p=folder/('letters.'+ext)
            p.write_bytes(gzip.compress(b'From a Fri Jan 01 00:00:00 2021\\n'+message(i).as_bytes()))
            jid=api('import/path',dict(root='i',path=p.name,cache_stream=True))['job_id']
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
        import hashlib
        src=folder/'resume.mbox'
        first=b'Subject: one'+bytes([10,10])+b'body'+bytes([10])
        sep=b'From a Fri Jan 01 00:00:00 2021'+bytes([10])
        prefix=sep+first+bytes([10])
        src.write_bytes(prefix+sep+message(333).as_bytes())
        params=dict(resume=dict(offset=len(prefix),count=1,chain=hashlib.sha256(hashlib.sha256(first).hexdigest().encode()).hexdigest(),stamp=f"{src.stat().st_size}:server"))
        db=sqlite3.connect(root/'dati/archivio.sqlite')
        with db:
            jid=db.execute("INSERT INTO jobs(type,status,params,created_at) VALUES ('import_path','held',?,1)",(json.dumps(params),)).lastrowid
            closed=db.execute("INSERT INTO jobs(type,status,params,created_at) VALUES ('imap_delete','held','{}',1)").lastrowid
        db.close()
        api(f'jobs/{closed}/recover',dict(action='close',confirm=True))
        assert api(f'jobs/{closed}')['status']=='cancelled'
        api(f'jobs/{jid}/recover',dict(action='restart',confirm=True,root='i',path=src.name))
        wait(lambda:api(f'jobs/{jid}')['status'] in ('done','error','waiting'))
        row=api(f'jobs/{jid}')
        assert row['result']['new']==1 and 'Resume MBOX' in row['log'],row
        print('Portable offset and held jobs OK')
        print('gzip mailboxes and backup modes OK')
    finally:
        proc.terminate()
        proc.wait()
""")
