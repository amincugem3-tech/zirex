"""Measure a Zerix assembly in motion and save an offline Persian HTML report."""
import argparse
import base64
from hashlib import sha256
from html import escape
import json
import math
from pathlib import Path
import sys
import uuid

from zerix_ai import Zerix, ZerixError


STATES = {"Interference": "interferences", "Error": "errors", "Contact": "contacts", "Near": "near"}


def scalar(x):
    return type(x) in (float, int) and math.isfinite(x)


def count(x):
    return type(x) is int and x >= 0


def check_sweep(data, samples, clearance):
    """Check all counts and the retained intervals, even when details were capped."""
    def require(ok, message):
        if not ok:
            raise ZerixError(message)

    frames, events, parts = (data.get(key) for key in ("frames", "events", "parts"))
    duration = data.get("seconds")
    require(isinstance(frames, list) and len(frames) == data.get("samples") == samples
            and scalar(duration) and .1 <= duration <= 120
            and scalar(data.get("clearanceMm")) and math.isclose(data["clearanceMm"], clearance)
            and isinstance(events, list) and len(events) <= 2000
            and isinstance(parts, list) and 1 <= len(parts) <= 96
            and type(data.get("truncated")) is bool and type(data.get("complete")) is bool,
            "Sweep does not match the requested motion study.")
    for i, part in enumerate(parts, 1):
        require(isinstance(part, dict) and count(part.get("id")) and part["id"] == i
                and isinstance(part.get("name"), str), "Invalid component list.")
    pairs = len(parts) * (len(parts)-1) // 2
    checks = ("checked", "skipped", "reused")
    require(count(data.get("pairs")) and data["pairs"] == pairs
            and all(count(data.get(k)) for k in (*checks, *STATES.values()))
            and sum(data[k] for k in checks) == pairs * samples
            and (not data["errors"] or not data["complete"]), "Inconsistent coverage summary.")
    for i, row in enumerate(frames):
        require(isinstance(row, dict) and scalar(row.get("time"))
                and math.isclose(row["time"], duration*i/(samples-1), abs_tol=1e-10)
                and all(count(row.get(k)) for k in STATES.values())
                and sum(row[k] for k in STATES.values()) <= pairs, "Invalid frame measurements.")
    for key in STATES.values():
        require(sum(row[key] for row in frames) == data[key], "Inconsistent frame totals.")

    def index(t):
        require(scalar(t) and 0 <= t <= duration, "Event time outside the clip.")
        i = round((samples-1) * (t/duration))
        require(math.isclose(frames[i]["time"], t, abs_tol=1e-10), "Event time off the sample grid.")
        return i

    retained = [dict.fromkeys(STATES.values(), 0) for _ in frames]
    occupied = {}
    for e in events:
        require(isinstance(e, dict) and count(e.get("a")) and count(e.get("b"))
                and 1 <= e["a"] < e["b"] <= len(parts)
                and isinstance(e.get("state"), str) and e["state"] in STATES
                and count(e.get("hits")), "Invalid pair or event state.")
        start, stop, peak = (index(e.get(key)) for key in ("first", "last", "time"))
        require(start <= peak <= stop and e["hits"] == stop-start+1, "Invalid event interval.")
        if e["state"] == "Error":
            require(e.get("gapMm") is None and e.get("overlapMm3") is None
                    and isinstance(e.get("error", ""), str), "Error cannot have measured clearance.")
        else:
            require(all(scalar(e.get(k)) and e[k] >= 0 for k in ("gapMm", "overlapMm3")),
                    "Invalid event measurements.")
        pair = (e["a"], e["b"])
        mask = ((1 << e["hits"])-1) << start
        require(not occupied.get(pair, 0) & mask, "Overlapping states for one pair.")
        occupied[pair] = occupied.get(pair, 0) | mask
        for i in range(start, stop+1):
            retained[i][STATES[e["state"]]] += 1
    for i, frame in enumerate(frames):
        for k, n in retained[i].items():
            require(n <= frame[k] and (data["truncated"] or n == frame[k]),
                    "Event details disagree with frame counts.")
    if "eventCount" in data:
        require(count(data["eventCount"]) and (data["eventCount"] > len(events)
                if data["truncated"] else data["eventCount"] == len(events)), "Invalid event count.")


STYLE = """
*{box-sizing:border-box}body{margin:0;color:#163448;background:#eff4f7;font:14px/1.8 Tahoma,Arial,sans-serif}
main{width:min(1280px,96%);margin:18px auto 28px}h1,h2,p{margin:0}h1{font-size:23px}h2{font-size:16px}
section,header,aside{border-radius:11px;padding:14px 18px;background:white;border:1px solid #d5e0e6}
header{background:#12354c;color:white;border:0;border-bottom:4px solid #20b6a3}header p{color:#c8dfea;overflow-wrap:anywhere}
.brand{font:bold 14px/1.7 Arial,sans-serif;letter-spacing:2px;color:#8ce4d8;text-align:left}
.row,.tools,.pager,.scrub,.legend{display:flex;align-items:center;gap:8px;flex-wrap:wrap}
.row,.pager{justify-content:space-between}.tools{margin:12px 0}.tools select{max-width:100%;min-width:0;flex:1}
aside{background:#fff7e2;color:#704215;padding:8px 16px;margin:10px 0;border-color:#f1dfaf}
.alert{background:#ffe5e2;border-color:#ffbdb8;color:#8a2633}.note,small,footer{color:#4a6779;font-size:12px}
button,input,select{font:inherit;color:inherit;cursor:pointer}button,select{border:1px solid #bacfd9;background:white;border-radius:6px;padding:3px 10px}
button:disabled{opacity:.5;cursor:default}button:hover:enabled,button.focus{background:#e8f7f5;border-color:#06837c}
button:focus-visible,select:focus-visible,input:focus-visible{outline:2px solid #d8780b;outline-offset:2px}
.primary{color:white;background:#066f73;border-color:#066f73}.primary:hover:enabled{color:#075458}
bdi,.num,output,td{font-variant-numeric:tabular-nums}bdi,.num,output{direction:ltr;unicode-bidi:isolate;font-family:Consolas,monospace}
.stats{display:grid;grid-template-columns:repeat(4,1fr);gap:10px;margin:12px 0}
.stats>div{background:white;border:1px solid #dae4e9;border-right:4px solid var(--ink);border-radius:8px;padding:8px 14px}
.stats bdi{font-size:24px;line-height:1.35;color:var(--ink);display:block;font-weight:bold}
.Interference{--ink:#c13447;--tint:#fff0f2}.Error{--ink:#8041a4;--tint:#f6eeff}
.Contact{--ink:#107a81;--tint:#e7f7f7}.Near{--ink:#ac6605;--tint:#fff6da}
output{color:#0a666f;font-size:16px;font-weight:bold}.scrub{direction:ltr;flex-wrap:nowrap;margin:5px 0 0 99px}
.scrub button{padding:1px 9px}input[type=range]{width:100%;margin:0;min-width:40px;accent-color:#066f73}
.lane{display:grid;grid-template-columns:93px minmax(0,1fr);align-items:center;gap:6px;margin-top:3px;direction:ltr}
.lane>span{display:flex;justify-content:space-between;padding-inline-start:5px;color:var(--ink);font-weight:bold;font-size:13px}
.rail{display:flex;height:25px;gap:1px}.bin{background:#edf3f6;flex:1;min-width:0;position:relative;cursor:pointer;border-radius:2px}
.fill{position:absolute;inset:auto 0 0;background:var(--ink);border-radius:2px}
.bin:hover,.bin.current{outline:2px solid #12354c;outline-offset:-1px;z-index:1}
.columns{display:grid;grid-template-columns:minmax(0,1.8fr) minmax(320px,1fr);gap:12px;margin:12px 0}
.scroll{overflow:auto;max-height:420px}.matrix{direction:ltr;display:grid;gap:2px;align-items:center;justify-items:stretch;min-width:min-content}
.matrix button,.cell,.axis{display:grid;place-items:center;aspect-ratio:1;min-width:0;padding:0;border:none;border-radius:3px;font:12px Arial}
.matrix button{background:var(--ink);color:white}.matrix button:hover:enabled{background:var(--ink);outline:2px solid #18384b}
.axis{color:#456175;position:sticky;z-index:1;background:white;border-radius:0;box-shadow:0 0 0 1px white}
.axis.top{top:0}.axis.left{left:0}.axis.left.top{z-index:2}
.cell{background:#ebf1f5}.diag{background:#ccdae3}.matrix .marked{outline:2px solid #19354a;outline-offset:-1px}
.matrix .picked{box-shadow:inset 0 0 0 2px #fff;outline:2px solid #132e44}
.legend{gap:12px;margin:9px 0}.legend span::before{content:"";display:inline-block;background:var(--ink);width:10px;height:10px;border-radius:2px;margin-left:4px}
#pair{min-height:28px;overflow-wrap:anywhere;font-weight:bold}table{width:100%;font-size:13px;border-spacing:0;text-align:center;white-space:nowrap}
th{padding:7px;background:#1a3e55;color:white;position:sticky;top:0;font-weight:normal}
td{border-bottom:1px solid #dce6eb;padding:6px 7px}tr td:first-child{text-align:right}
tr.active{background:#eaf5fa}tr.selected{background:#d7f0ed;box-shadow:inset -4px 0 #08736e}tbody tr{cursor:pointer}tbody tr:hover{background:#e3f0f3}
td button{border:0;padding:1px 6px;background:var(--tint);color:var(--ink);font-weight:bold}
#inspect{background:#eef6fa;margin:10px 0;padding:8px;border-radius:6px;overflow-wrap:anywhere;font-size:13px}
#empty{padding:25px 0;text-align:center;color:#476174}.pager{margin-top:8px}.pager button{font-size:13px}
footer{padding:0 4px;overflow-wrap:anywhere}details{margin-top:4px}summary{cursor:pointer}
@media(max-width:980px){.columns{grid-template-columns:minmax(0,1fr)}.matrix{max-width:520px}.tools select{flex-basis:40%}}
@media(max-width:620px){main{margin:8px auto}section,header{padding:10px}.stats{grid-template-columns:repeat(2,1fr);gap:6px}.stats>div{padding:6px 9px}
.stats bdi{font-size:20px}h1{font-size:20px}body{font-size:13px}.lane{grid-template-columns:80px minmax(0,1fr)}.scrub{margin:6px 0 0}
.rail{gap:0}.tools button{padding:3px 6px}.tools select{flex-basis:100%}.tools label{flex:1}.legend{gap:8px}.row{gap:4px}}
@media print{body{background:white}header,header p,.brand{background:white;color:#142f40}main{width:100%}.tools,.pager,.scrub,.jump{display:none}
.columns{display:block}.scroll{max-height:none;overflow:visible}.matrix{max-width:370px}section{break-inside:avoid}*{print-color-adjust:exact}}
"""

# The sample data is inert JSON stored as escaped text. All dynamic text uses
# textContent. No input data becomes script, a URL, a CSS rule or an HTML node.
SCRIPT = r"""
'use strict';
const $=id=>document.getElementById(id);
const d=JSON.parse($('data').content.textContent);
const states=['Interference','Error','Contact','Near'];
const fields=['interferences','errors','contacts','near'];
const labels=['تداخل','خطا','تماس','نزدیکی'];
const events=d.events, frames=d.frames, n=d.parts.length;
const ltr=s=>'\u2066'+s+'\u2069';
const name=i=>ltr(i+' · '+d.parts[i-1].name);
const pairName=e=>ltr(name(e.a)+' ↔ '+name(e.b));
const fmt=x=>x==null?'—':Number(x.toPrecision(7)).toString();
const text=(tag,content,cls='')=>{
  const el=document.createElement(tag);el.className=cls;el.textContent=content;return el;
};
const pair=e=>e.a+' / '+e.b;
const rank=e=>states.indexOf(e.state);
const idx=t=>Math.round(t*(d.samples-1)/d.seconds);
let frame=0,selected=null,picked='',offset=0;
const pageSize=10;
const covers=e=>idx(e.first)<=frame&&idx(e.last)>=frame;
const match=e=>(!$('state').value||$('state').value===e.state)&&
  (!$('part').value||[e.a,e.b].includes(Number($('part').value)));
const laneCells=[],tags=[];
for(const [i,state] of states.entries()){
  $('state').append(new Option(labels[i],state));
  const lane=text('div','','lane '+state),cap=text('span',''),tag=text('bdi','');
  cap.append(tag,text('span',labels[i]));tags.push(tag);
  const rail=text('div','','rail'),cells=[];
  const max=Math.max(1,...frames.map(f=>f[fields[i]]));
  frames.forEach((f,j)=>{
    const value=f[fields[i]],bin=text('div','','bin');
    bin.title=fmt(f.time)+' s · '+labels[i]+' '+value;
    const fill=text('div','','fill');
    fill.style.height=(value?Math.max(14,100*value/max):0)+'%';
    bin.append(fill);bin.onclick=()=>seek(j);rail.append(bin);cells.push(bin);
  });
  laneCells.push(cells);lane.append(cap,rail);$('timeline').append(lane);
}
d.parts.forEach(p=>$('part').append(new Option(name(p.id),p.id)));
const cells=new Map(), matrix=$('matrix');
matrix.style.gridTemplateColumns='repeat('+(n+1)+',minmax(17px,1fr))';
matrix.style.maxWidth=40*(n+1)+"px";
for(let i=0;i<=n;i++)for(let j=0;j<=n;j++){
  const id=i&&j?Math.min(i,j)+' / '+Math.max(i,j):'';
  if(!id||i===j){
    const c=text('span',id?'':(i||j||''),id?'cell diag':'axis'+(i?'':' top')+(j?'':' left'));
    if(i||j)c.title=name(i||j);
    matrix.append(c);
  }else{
    const c=text('span','','cell');matrix.append(c);
    if(!cells.has(id))cells.set(id,[]);
    cells.get(id).push(c);
  }
}
function choosePair(id){
  picked=picked===id?'':id;selected=null;offset=0;
  if(picked){
    const e=events.find(e=>match(e)&&pair(e)===picked);
    if(e){selected=e;frame=idx(e.time);}
  }
  refresh();
}
function updateMatrix(){
  const worst=new Map(),active=new Set();
  for(const e of events)if(match(e)){
    const id=pair(e),old=worst.get(id);
    if(!old||rank(e)<rank(old))worst.set(id,e);
    if(covers(e))active.add(id);
  }
  for(const [id,nodes] of cells){
    const e=worst.get(id);
    nodes.forEach((node,i)=>{
      if(!e){
        if(node.tagName==='BUTTON'){
          const empty=text('span','','cell');node.replaceWith(empty);nodes[i]=empty;
        }
        return;
      }
      if(node.tagName!=='BUTTON'){
        const button=text('button','');node.replaceWith(button);nodes[i]=button;node=button;
        node.onclick=()=>choosePair(id);if(i)node.tabIndex=-1;
      }
      node.className=e.state+(active.has(id)?' marked':'')+(picked===id?' picked':'');
      node.title=pairName(e)+' · '+labels[rank(e)];
      node.setAttribute('aria-label',node.title);node.setAttribute('aria-pressed',String(picked===id));
      node.textContent=['×','!','●','•'][rank(e)];
    });
  }
}
function jump(e){
  if(!e)return;
  selected=e;frame=idx(e.time);offset=0;refresh(true);
}
function seek(i){
  if(i<0||i>=d.samples)return;
  frame=i;offset=0;selected=null;refresh();
}
function refresh(show=false){
  const row=frames[frame];
  $('time').textContent=fmt(row.time)+' s';
  $('sample').textContent=(frame+1)+' / '+d.samples;
  $('position').value=frame;$('position').setAttribute('aria-valuetext',fmt(row.time)+' s');
  $('prev').disabled=frame===0;$('next').disabled=frame===d.samples-1;
  fields.forEach((key,i)=>{
    tags[i].textContent=row[key];
    laneCells[i].forEach((el,j)=>el.classList.toggle('current',j===frame));
  });
  const visible=events.filter(e=>match(e)&&(!picked||pair(e)===picked));
  const overlap=visible.filter(e=>e.state==='Interference');
  $('peak').disabled=!overlap.length;
  $('peak').onclick=()=>jump(overlap.reduce((a,b)=>a.overlapMm3>=b.overlapMm3?a:b));
  const list=$('current').checked?visible.filter(covers):visible;
  if(!list.includes(selected))selected=null;
  if(show&&selected)offset=Math.floor(list.indexOf(selected)/pageSize)*pageSize;
  $('count').textContent=list.length+' رویداد';
  $('pair').textContent=picked?'جفت انتخابی  '+ltr(picked):'برای انتخاب جفت روی خانهٔ رنگی بزنید.';
  $('clearPair').disabled=!picked;
  $('before').disabled=offset===0;$('after').disabled=offset+pageSize>=list.length;
  $('page').textContent=list.length?(offset+1)+' – '+Math.min(list.length,offset+pageSize)+' / '+list.length:'—';
  $('empty').hidden=!!list.length;
  $('events').replaceChildren();
  for(const e of list.slice(offset,offset+pageSize)){
    const tr=text('tr','',''+(e===selected?'selected':covers(e)?'active':''));
    const status=text('button',labels[rank(e)],e.state);
    const cell=text('td','');cell.append(status);tr.append(cell);
    for(const val of [pair(e),fmt(e.first)+' – '+fmt(e.last),e.hits,fmt(e.time),fmt(e.gapMm),fmt(e.overlapMm3)])
      tr.append(text('td',val,'num'));
    tr.title=pairName(e);tr.onclick=()=>jump(e);
    $('events').append(tr);
  }
  const e=selected||list.find(covers);
  $('inspect').textContent=e?pairName(e)+' · '+labels[rank(e)]+' · '+
    (e.state==='Error'?(e.error||'اندازه‌گیری انجام نشد.'):'نمونهٔ بحرانی در '+fmt(e.time)+' ثانیه') :
    'برای رفتن به نمونهٔ بحرانی، یک ردیف را انتخاب کنید.';
  updateMatrix();
}
function filter(){
  picked='';selected=null;offset=0;refresh();
}
$('state').onchange=filter;$('part').onchange=filter;
$('current').onchange=()=>{offset=0;selected=null;refresh()};
$('clearPair').onclick=filter;
$('all').onclick=()=>{$('state').value='';$('part').value='';$('current').checked=false;filter()};
$('prev').onclick=()=>seek(frame-1);$('next').onclick=()=>seek(frame+1);
$('position').oninput=e=>seek(Number(e.target.value));
$('before').onclick=()=>{offset-=pageSize;refresh()};
$('after').onclick=()=>{offset+=pageSize;refresh()};
const worst=events.filter(e=>e.state==='Interference').sort((a,b)=>b.overlapMm3-a.overlapMm3)[0];
if(worst)jump(worst);else refresh();
"""


def report_html(data, source, clip):
    # Only embed fields needed by the viewer.
    snapshot = {k: data[k] for k in ("parts", "events", "frames", "samples", "seconds")}
    payload = escape(json.dumps(snapshot, ensure_ascii=False, allow_nan=False, separators=(",", ":")), quote=False)
    digest = base64.b64encode(sha256(SCRIPT.encode()).digest()).decode()
    stats = "".join(f'<div class="{state}">{label}<bdi>{data[field]}</bdi></div>'
                    for (state, field), label in zip(STATES.items(), ("تداخل", "خطای سنجش", "تماس", "نزدیکی")))
    warnings = ""
    if not data["complete"]:
        warnings += '<aside class="alert"><b>بررسی ناقص است.</b> اندازه‌گیری ناموفق، فاصلهٔ صفر یا نبود برخورد محسوب نمی‌شود.</aside>'
    if data["truncated"]:
        warnings += ('<aside class="alert"><b>فهرست رویدادها کوتاه شده است.</b> '
                     f'جدول، نقشه و جست‌وجوی بیشترین تداخل فقط {len(data["events"])} رویداد ذخیره‌شده را پوشش می‌دهند. '
                     'شمارش کلی و خط زمان مربوط به کل بررسی است.</aside>')
    refs = " · ".join(f'{label} <bdi>{escape(data[key])}</bdi>' for key, label in
                      (("inputSha256", "مونتاژ"), ("clipSha256", "حرکت")) if isinstance(data.get(key), str))
    return f"""<!doctype html>
<html lang="fa" dir="rtl"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; script-src 'sha256-{digest}'; style-src 'unsafe-inline'; base-uri 'none'; form-action 'none'">
<title>زریکس | بررسی برخورد در مونتاژ متحرک</title><style>{STYLE}</style></head>
<body><main>
<header><div class="row"><h1>بررسی برخورد در مونتاژ متحرک</h1><bdi class="brand">ZERIX / MOTION</bdi></div>
<p><bdi>{escape(source)}</bdi> · <bdi>{escape(clip) if clip else 'حرکت پیش‌فرض'}</bdi> · {len(data["parts"])} قطعه ·
{data["pairs"]} جفت در هر نمونه · {data["samples"]} نمونه در <bdi>{data["seconds"]:.7g} s</bdi> · آستانهٔ نزدیکی <bdi>{data["clearanceMm"]:.7g} mm</bdi></p></header>
<aside>برخورد بین دو نمونه ممکن است دیده نشود. اعداد زیر تعداد مشاهدهٔ هر وضعیت در کل نمونه‌ها هستند. تماس یک جفت در پنج نمونه، پنج بار شمرده می‌شود.</aside>
{warnings}
<div class="stats">{stats}</div>
<noscript><aside>برای نمایش خط زمان و جزئیات رویدادها جاوااسکریپت مرورگر را فعال کنید.</aside></noscript>
<section><div class="row"><h2>خط زمان همهٔ جفت‌ها</h2><div class="row">نمونه <output id="sample"></output> · زمان <output id="time"></output></div>
<button class="primary jump" id="peak">بیشترین تداخل در فهرست</button></div>
<div id="timeline"></div><div class="scrub"><button id="prev" aria-label="نمونهٔ قبلی">◀</button>
<input id="position" type="range" min="0" max="{data["samples"]-1}" step="1" value="0" aria-label="نمونهٔ زمانی">
<button id="next" aria-label="نمونهٔ بعدی">▶</button></div>
<p class="note">ستون‌ها تعداد جفت‌ها را در هر لحظه نشان می‌دهند. مقیاس هر ردیف جداست. روی یک ستون بزنید یا لغزنده را جابه‌جا کنید.</p></section>
<div class="columns"><section>
<div class="row"><h2>رویدادهای حرکت</h2><b id="count"></b></div>
<div class="tools"><select id="state" aria-label="وضعیت"><option value="">همهٔ وضعیت‌ها</option></select>
<select id="part" aria-label="قطعه"><option value="">همهٔ قطعات</option></select>
<label><input type="checkbox" id="current"> فقط این نمونه</label><button id="all">حذف فیلترها</button></div>
<div id="inspect" aria-live="polite"></div>
<div class="scroll"><table><thead><tr><th>وضعیت</th><th>جفت</th><th>بازه (s)</th><th>نمونه‌ها</th><th>بحرانی (s)</th><th>فاصله (mm)</th><th>تداخل (mm³)</th></tr></thead>
<tbody id="events"></tbody></table><p id="empty" hidden>رویدادی با این مشخصات در فهرست نیست.</p></div>
<div class="pager"><button id="before">صفحهٔ قبل</button><bdi id="page"></bdi><button id="after">صفحهٔ بعد</button></div>
<p class="note">هر ردیف یک وضعیت پیوسته در نمونه‌های متوالی همان جفت است. فاصله و حجم، مربوط به نمونهٔ بحرانی آن ردیف‌اند. ردیف‌های رنگی در لحظهٔ انتخابی فعال‌اند.</p></section>
<section><div class="row"><h2>نقشهٔ جفت قطعات</h2><button id="clearPair">همهٔ جفت‌ها</button></div>
<div class="legend"><span class="Interference">تداخل</span><span class="Error">خطا</span><span class="Contact">تماس</span><span class="Near">نزدیکی</span></div>
<div class="scroll" dir="ltr"><div class="matrix" id="matrix"></div></div>
<div id="pair"></div><p class="note">هر خانه مهم‌ترین وضعیت ثبت‌شدهٔ دو قطعه را در کل مسیر با فیلتر وضعیت و قطعه نشان می‌دهد. کادر تیره یعنی در این لحظه رویدادی ثبت شده است. خانهٔ خالی ایمنی را تضمین نمی‌کند.</p></section></div>
<footer>سنجش مستقیم <bdi>{data["checked"]}</bdi> · حذف با حدود هندسی <bdi>{data["skipped"]}</bdi> · استفاده از نتیجهٔ قبلی <bdi>{data["reused"]}</bdi>
<details><summary>شناسهٔ فایل‌ها (SHA-256)</summary>{refs}</details></footer>
</main><template id="data">{payload}</template><script>{SCRIPT}</script></body></html>"""


def sweep(client, root, source, samples=21, clearance=.2, clip=None):
    if not count(samples) or not 2 <= samples <= 121:
        raise ValueError("Choose 2 to 121 samples.")
    if not scalar(clearance) or not 0 <= clearance <= 1000:
        raise ValueError("Choose a clearance between 0 and 1000 mm.")
    request = {"input": source, "samples": samples, "clearanceMm": clearance}
    if clip is not None:
        request["clip"] = clip
    data = client.call("zerix_sweep", request)
    check_sweep(data, samples, clearance)
    content = report_html(data, source, clip)
    path = root / ("sweep-" + uuid.uuid4().hex[:12] + ".html")
    with path.open("x", encoding="utf-8", newline="\n") as file:
        file.write(content)
    summary = {k: data[k] for k in ("seconds", "complete", "truncated", "eventCount", "pairs", "checked",
               "skipped", "reused", *STATES.values(), "inputSha256", "clipSha256") if k in data}
    return {**request, **summary, "ok": True, "sampledOnly": True, "html": str(path)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("workspace", type=Path, help="Existing workspace")
    parser.add_argument("--agent", type=Path, help="Absolute or relative path to zerix-agent")
    parser.add_argument("--input", required=True, help="Existing .zasm basename")
    parser.add_argument("--clip", help="Existing .zmotion basename, defaults to the model's preset")
    parser.add_argument("--samples", type=int, default=21, help="2–121 evenly spaced samples (default 21)")
    parser.add_argument("--clearance", type=float, default=.2, help="Near clearance in mm (default 0.2)")
    args = parser.parse_args()
    try:
        root = args.workspace.resolve(strict=True)
        client = Zerix(root, agent=args.agent, read_only=True, only=["zerix_sweep"])
        result = sweep(client, root, args.input, args.samples, args.clearance, args.clip)
        print(json.dumps(result, indent=2, allow_nan=False))
    except (OSError, ValueError, ZerixError) as exc:
        print(json.dumps({"ok": False, "error": str(exc)}), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
