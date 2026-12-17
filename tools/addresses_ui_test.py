"""From the repository root, run python3 tools/addresses_ui_test.py with Chromium installed."""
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
  let searchBody;
  api=async(path,o)=>{
    if(path.startsWith('/api/addresses?')){
      const q=new URL(path,"http://localhost").searchParams;
      const role=q.get("role");
      return {items:[{address:q.get("group")==="domain"?"example.org":role+"@example.org",n:42}],more:q.get("page")==="1",index:{cursor:100,target:200,processed:100}};
    }
    if(path.startsWith("/api/search?")) searchBody=o.body;
    return {items:[],total:0};
  };
  showTab("addresses");
  await Promise.resolve();
  check($$(".address-link").length===1 && !$("#address-index").hidden,"contacts");
  const cards=$$(".address-card");
  cards[0].querySelector("input").value="sender";
  cards[0].querySelector('[data-step="1"]').click();
  await Promise.resolve();
  check(cards[0].querySelector("span").textContent==="2" && cards[1].querySelector("span").textContent==="1","independent pages");
  const params=card=>new URL(card.querySelector("a.address-export").href).searchParams;
  const sortBy=async name=>{
    cards[0].querySelector('[data-order="'+name+'"]').click();
    await Promise.resolve();
    const q=params(cards[0]);
    check(q.get("sort")===name && q.get("q")==="sender" && q.get("format")==="csv" && !q.has("page"),"CSV params");
    check(cards[0].querySelector("span").textContent==="1","reset page");
    return q.get("dir");
  };
  check(await sortBy("address")==="asc","alphabetical order");
  check(await sortBy("address")==="desc","reverse address order");
  check(await sortBy("count")==="desc","count order");
  check(await sortBy("count")==="asc","reverse count order");
  check(params(cards[1]).get("dir")==="desc" && params(cards[1]).get("role")==="sender","independent sort");
  for(const role of ["all","sender","recipient"]){
    showTab("addresses");
    document.querySelector('[data-view="'+role+'"]').click();
    await Promise.resolve();
    check($$(".address-card:not([hidden])").length===1,"view");
    $(".address-card:not([hidden]) .address-link").click();
    check(searchBody.adv.length===1 && searchBody.adv[0].field===role && searchBody.adv[0].value===role+"@example.org","click search");
    check($("#tab-search").classList.contains("active") && !$("#adv").classList.contains("hidden"),"search tab");
  }
  for(const card of cards){
    showTab("addresses");
    const role=card.dataset.role;
    document.querySelector('[data-view="'+role+'"]').click();
    const toggle=card.querySelector(".by-domain");
    const old=card.querySelector("input").value;
    toggle.click();
    await Promise.resolve();
    check(params(card).get("group")==="domain" && params(card).get("q")==="","domain parameters");
    check(card.querySelector(".address-link").textContent==="example.org","domain row");
    const arrow=card.querySelector(".domain-expand");
    arrow.click(); await Promise.resolve();
    check(arrow.getAttribute("aria-expanded")==="true" && card.querySelector(".domain-member .address-link").textContent===role+"@example.org","members");
    const csv=new URL(card.querySelector(".domain-export").href).searchParams;
    check(csv.get("role")===role && csv.get("format")==="csv" && csv.get("domain")==="example.org" && !csv.has("page"),"domain export");
    check(card.querySelector(".domain-member span").textContent==="42","member count");
    card.querySelector('[data-member-step="1"]').click(); await Promise.resolve();
    check(card.querySelector(".domain-pager span").textContent==="2","member pagination");
    arrow.click(); check(card.querySelector(".domain-panel").hidden,"collapse");
    arrow.click(); await Promise.resolve();
    card.querySelector(".domain-member .address-link").click();
    check(searchBody.adv[0].field===role && searchBody.adv[0].value===role+"@example.org","member search");
    card.querySelector(".address-link").click();
    check(searchBody.adv.length===1 && searchBody.adv[0].field===role+"_domain" && searchBody.adv[0].value==="example.org","domain search");
    toggle.click();
    await Promise.resolve();
    check(params(card).get("group")==="address" && params(card).get("q")===old,"restore address mode");
  }
  const metrics=tarSpeed({type:"import_path",status:"running",message:"TAR · abc",result:{mail_sec:300,bytes_sec:2000000,remaining_sec:43}});
  check(metrics.includes("2 MB/s") && metrics.includes("300 email/s") && metrics.includes("43 s"),"metrics");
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
        print(ext or ".it","address cards and rates OK")
