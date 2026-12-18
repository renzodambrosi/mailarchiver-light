"""From the repository root, run python3 tools/index_ui_test.py with Chromium installed."""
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
  let url;
  api=async path=>{
    url=path;
    if(path.endsWith("progress")) return {empty:102,errors:1,ocr:203,current:[],percent:100};
    if(path.startsWith("/api/index/ocr?")) return {
      items:[{filename:"demo.docx",email_id:5,subject:"Demo",content_type:"application/msword",extract_method:"office+ocr",extracted_at:"2026-01-02T03:04:05Z",size:500}],
      types:[{content_type:"application/msword",n:102}],more:!path.includes("page=2")
    };
    return {items:[{filename:"demo.pdf",email_id:5,subject:"Demo",content_type:"application/pdf",category:"Failed",size:500}],types:[{content_type:"application/pdf",n:102}],more:!path.includes("page=2")};
  };
  await loadIndexProgress();
  $("#idx-empty-link").click(); await Promise.resolve();
  check($("#idx-empty-link b").textContent==="102" && $("#idx-type").options.length===2,"empty link");
  check($("#idx-err-table tbody").textContent.includes("demo.pdf") && $("#idx-page").textContent==="1 / 2","empty listing");
  check($("#reindex-type").hidden,"all types must not show scoped retry");
  $("#idx-type").selectedIndex=1; await $("#idx-type").onchange({target:$("#idx-type")});
  $("#idx-next").click(); await Promise.resolve();
  check(url.includes("type=application%2Fpdf") && url.includes("page=2") && $("#idx-next").disabled,"filter and page");
  const retry=$("#reindex-type");
  check(!retry.hidden,"missing MIME retry");
  let question;
  window.confirm=q=>{question=q;return false;};
  retry.click();
  check(question.includes("102") && question.includes("application/pdf") && !url.includes("reindex"),"cancel");
  window.confirm=()=>true;
  retry.click();await Promise.resolve();
  check(url==="/api/reindex?only_empty=true&type=application%2Fpdf","selective retry");
  $("#idx-err-link").click(); await Promise.resolve();
  check(url.includes("/errors?page=1") && retry.hidden && $("#idx-type").value==="","errors reset");
  $("#idx-type").selectedIndex=1; await $("#idx-type").onchange({target:$("#idx-type")});
  $("#idx-next").click(); await Promise.resolve();
  check(url.includes("/errors?page=2&type=application%2Fpdf") && !retry.hidden,"errors filter and page");
  window.confirm=q=>{question=q;return false;};
  retry.click();
  check(question.includes("102") && question.includes("application/pdf") && !url.includes("reindex"),"cancel error retry");
  window.confirm=()=>true;
  retry.click();await Promise.resolve();
  check(url==="/api/reindex?only_errors=true&type=application%2Fpdf","selective error retry");
  $("#idx-ocr-link").click(); await Promise.resolve();
  check($("#idx-ocr-link b").textContent==="203" && !$("#idx-office-filter").classList.contains("hidden"),"OCR link");
  check($("#idx-err-table tbody").textContent.includes("office+ocr") && $("#idx-err-table tbody").textContent.includes("demo.docx"),"OCR details");
  $("#idx-office-only").click(); await Promise.resolve();
  check(url.includes("office=true"),"OCR office checkbox");
  $("#idx-type").selectedIndex=1; await $("#idx-type").onchange({target:$("#idx-type")});
  $("#idx-next").click(); await Promise.resolve();
  check(url.includes("/ocr?page=2&type=application%2Fmsword&office=true") && retry.hidden && $("#idx-next").disabled,"OCR filters and paging");
  $("#idx-err-link").click(); await Promise.resolve();
  check($("#idx-office-filter").classList.contains("hidden") && !url.includes("office="),"OCR reset");
  const office=$("#reindex-office"), calls=[];
  api=async(path,options)=>{calls.push([path,options.method]);return {parts:47,ocr:true,libreoffice:true};};
  window.confirm=q=>{question=q;return false;};
  await office.onclick({currentTarget:office});
  check(question.includes("47") && calls.length===1 && !office.disabled,"office cancel");
  window.confirm=()=>true;
  await office.onclick({currentTarget:office});
  check(calls.length===3 && calls[2][0]==="/api/reindex/office" && calls[2][1]==="POST","office only");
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
        print(ext or ".it","index pagination and scoped retries OK")
