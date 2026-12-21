"""Generate deterministic MBOX batches; synthetic reserved domains only."""
from pathlib import Path
from bench_queries import measure,actions
import time,json,sys,subprocess,shutil,socket
from urllib.request import urlopen,Request

def generate(path,start,end):
    with open(path,'xb') as f:
        for i in range(start,end):
            subject='invoice' if i%10==0 else 'status'
            f.write((f'From test Sat Jan 01 00:00:00 2022\nDate: Sat, 1 Jan 2022 00:00:00 +0000\nFrom: a{i:07}@d{i%100}.test\nTo: b@test.local\nSubject: {subject}\nMessage-ID: <{i}@bench.test>\n\nreport token{i:07}\n\n').encode())

if __name__=='__main__':
    root=Path(sys.argv[1]).absolute()
    root.mkdir()
    folder=root/'importa'
    folder.mkdir()
    with socket.socket() as sock:
        sock.bind(('127.0.0.1',0))
        port=sock.getsockname()[1]
    (root/'MailArchiver.ini').write_text(f'[generale]\nporta={port}\n')
    exe=shutil.copy2('build/linux/MailArchiver',root)
    proc=subprocess.Popen([exe,'--no-browser'],cwd=root,stdout=open(root/'log','w'),stderr=subprocess.STDOUT)
    (root/'pid').write_text(str(proc.pid))
    def api(path,body=None):
        data=None if body is None else json.dumps(body).encode()
        with urlopen(Request(f'http://127.0.0.1:{port}/api/'+path,data,{'Content-Type':'application/json'}),timeout=300) as r:return json.load(r)
    time.sleep(2)
    start=0
    try:
        for end in map(int,sys.argv[2:]):
            p=folder/f'{end}.mbox'
            generate(p,start,end)
            t=time.monotonic()
            j=api('import/path',dict(root='i',path=p.name))['job_id']
            while True:
                row=api(f'jobs/{j}')
                print(end,round(time.monotonic()-t,2),row['status'],(row['message'] or '')[:100],Path(f'/proc/{proc.pid}/status').read_text().split('VmHWM:')[1].splitlines()[0],flush=True)
                if row['status']=='done':break
                assert row['status'] in ('queued','running'),row
                time.sleep(5)
            assert row['result']['new']==end-start
            start=end
            measure(api,end)
        actions(api)
    finally:
        proc.terminate()
        proc.wait()
