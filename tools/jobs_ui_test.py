"""From the repository root, run python3 tools/jobs_ui_test.py with Chromium installed."""
from pathlib import Path
import runpy
import subprocess
import sys
import tempfile

TEST = """
<script>
window.confirm=()=>true;
(async()=>{
  const check=(ok,name)=>{if(!ok) throw new Error(name)};
  const ids=()=>Array.from(document.querySelectorAll('#jobs-table tbody tr'),r=>r.cells[0].textContent).join(',');
  const history=[
    {id:5,type:'import_path',params:{path:'takeout.tar'},status:'running',pausable:true,progress:15,total:100},
    {id:4,type:'imap_sync',status:'waiting',result:{new:1}},
    {id:3,type:'import_path',status:'error'},
    {id:2,type:'import_path',status:'done'},
    {id:1,type:'import_path',status:'cancelled'}
  ];
  let rows=history, reply, stale, delay=false;
  api=(url,options)=>{
    if(url.endsWith('/clean')) return new Promise((resolve,reject)=>{reply={resolve,reject}});
    if(delay) return new Promise(resolve=>{stale=resolve});
    return Promise.resolve(rows);
  };
  await loadJobs();
  check(ids()==='5,4,3,2,1','initial history');
  delay=true;
  const pending=loadJobs();
  delay=false;
  document.querySelector('#jobs-clean-done').click();
  check(ids()==='5,4,3','immediate removal');
  check(document.querySelector('#jobs-clean-done').disabled,'duplicate click');
  rows=[{...history[0],progress:43},...history.slice(1)];
  await loadJobs();
  check(ids()==='5,4,3' && document.querySelector('#jobs-table').textContent.includes('43%'),'progress while cleaning');
  rows=rows.slice(0,3);
  reply.resolve({deleted:2});
  await Promise.resolve();
  await Promise.resolve();
  stale(history);
  await pending;
  check(ids()==='5,4,3','late response');
  const failed=cleanJobs('error');
  check(ids()==='5,4','remove errors');
  reply.reject(new Error('simulated failure'));
  await failed;
  check(ids()==='5,4,3','rollback');
  const retry=cleanJobs('error');
  rows=rows.slice(0,2);
  reply.resolve({deleted:1});
  await retry;
  check(ids()==='5,4' && document.querySelector('#jobs-badge').textContent==='2','active jobs');
  document.body.dataset.tested='pass';
})().catch(err=>document.body.dataset.tested=err.message);
</script>
"""
with tempfile.TemporaryDirectory() as work:
    sys.argv=["tools/embed.py","ui",str(Path(work)/"test.h")]
    assets=runpy.run_path("tools/embed.py")["assets"]
    for ext in ["",".en"]:
        page=assets["index"+ext+".html"].decode()
        js=assets["app"+ext+".js"].decode()
        html=page.replace('src="/static/app'+ext+'.js"', 'src="local.js"')
        path=Path(work)/"test.html"
        path.write_text(html.replace("</body>",TEST+"</body>"))
        (path.parent/"local.js").write_text(js.replace("refreshStats(); refreshBadge(); loadFolders(); doSearch();",""))
        result=subprocess.run(["chromium","--headless","--disable-gpu","--disable-background-networking",
                               "--no-first-run","--user-data-dir="+work+"/profile","--dump-dom",path.as_uri()],
                              capture_output=True,timeout=60,check=True)
        assert b'data-tested="pass"' in result.stdout, result.stdout.split(b'<body',1)[-1][:140]
        print(ext or ".it","history cleanup OK")
