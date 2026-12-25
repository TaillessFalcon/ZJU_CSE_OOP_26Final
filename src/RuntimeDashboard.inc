R"GL(<html lang="zh-CN"><meta name="viewport" content="width=device-width, initial-scale=1"><title>GraphLab · 真实异构执行</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#f4f5f1;color:#152939;font:15px/1.6 "Segoe UI","Microsoft Yahei",sans-serif}
header{background:#102d37;color:white;padding:36px max(5%,calc(50% - 580px)) 42px}
main{max-width:1200px;margin:auto;padding:0 20px 60px}
h1{font-size:clamp(25px,4vw,44px);line-height:1.3;letter-spacing:-.04em;margin:18px 0}
h2{font-size:23px;margin:36px 0 12px}h3{font-size:15px}
small,summary{color:#617280}header small{color:#79dfc6;letter-spacing:.12em}header p{font-size:18px;max-width:860px}
.metrics,.charts,.filters{display:flex;flex-wrap:wrap;gap:18px}.metrics article{flex:1;padding:18px 0;border-bottom:2px solid #179682;min-width:145px}
strong{display:block;font-size:26px;font-weight:600;font-variant-numeric:tabular-nums}
select,button{font:inherit;padding:6px;border:1px solid #ccd6d4;border-radius:4px;background:white;color:inherit;cursor:pointer}
.filters label{display:flex;gap:8px;align-items:center}section{overflow:auto;margin-top:14px}
table{width:100%;border-collapse:collapse;background:white;white-space:nowrap;font-variant-numeric:tabular-nums}
td,th{padding:9px 12px;text-align:right;border-bottom:1px solid #e5eae7}th{background:#dae8e4;font-weight:600}td:first-child,th:first-child{text-align:left}
tbody tr:hover,tr.selected{background:#d6f3eb}#results tbody tr{cursor:pointer}
.charts>div{flex:1;min-width:310px;padding:0 15px 18px;background:white}
.lane{display:flex;align-items:center;gap:9px;font-size:12px;margin:10px 0}
.track{position:relative;flex:1;background:repeating-linear-gradient(90deg,#eff2f3 0,#eff2f3 1px,transparent 1px,transparent 25%);height:24px}
.track i{position:absolute;top:1px;height:22px;min-width:1px;border-right:1px solid white}
.lane span{width:52px}details{margin:20px 0}summary{cursor:pointer}p{max-width:1000px}code{white-space:pre-wrap}
</style>
<header><small id="brand"></small><h1>为什么增加算力，程序反而变慢？</h1><p id="story"></p></header>
<main><div class="metrics" id="metrics"></div>
<h2>同一张图，不同排程</h2><div class="filters" id="filters"></div>
<section id="results"></section>
<small>时间单位为 ms。加速比以同一图版本上较快的单设备为基准。星号标记设备调用队列与已有方案相同的记录。单击任意一行查看时间线。</small>
<h2 id="title"></h2><div class="charts" id="charts"></div><p id="detail"></p>
<small>两图共用时间刻度。实测时间线来自独立采集的 CPU 时钟和 CUDA 事件，事件跨度可能包含等待。正式计时使用整图完成时的主机时钟。</small>
<div id="proof"></div>
<h2>模型对新规格的预测</h2><p id="audit"></p>
<details><summary>逐算子计时与误差</summary><section id="ops"></section></details>
<details open><summary>配对时差与 95% 置信区间</summary><section id="pairs"></section></details>
<details><summary>复现信息与传输校准</summary><code id="env"></code></details>
</main>
<script>
'use strict';
const $=id=>document.getElementById(id), D=JSON.parse($('data').textContent), M=D.measurements;
const fmt=(v,k=3)=>Number.isFinite(v)?v.toFixed(k):'—', pct=v=>fmt(v*100,1)+'%', esc=v=>String(v).replace(/[&<>"']/g,s=>'&#'+s.charCodeAt(0)+';');
const table=(head,rows)=>'<table><thead><tr>'+head.map(s=>'<th>'+esc(s)+'</th>').join('')+'</tr></thead><tbody>'+rows.map(c=>'<tr>'+c.map(s=>'<td>'+esc(s)+'</td>').join('')+'</tr>').join('')+'</tbody></table>';
const rows=M.rows.map(r=>({...r,p:D.plans.find(p=>p.id===r.id)})),good=rows.filter(r=>!r.error);
const label=r=>[r.p.variant==='raw'?'原图':'折叠',r.p.grouped?'分组':'逐算子',r.p.policy,r.mode==='sync'?'同步':'重叠'].join(' · ');
const best=list=>list.slice().sort((a,b)=>a.median-b.median)[0];
const alg=r=>['HEFT','EFT'].includes(r.p.policy);
const winner=best(good.filter(alg)),single=best(good.filter(r=>['CPU','GPU'].includes(r.p.policy)));
$('brand').textContent='GRAPHLAB    /    '+D.model+'    /    '+(M.environment.gpu||'CPU ONLY');
$('story').textContent=winner&&single?'最快的单设备记录为 '+single.p.policy+' '+fmt(single.median)+' ms。调度器中位时延最低的记录为 '+label(winner)+'，耗时 '+fmt(winner.median)+' ms。相对于同版本单设备基准，加速比为 '+fmt(winner.speedup,2)+'×。':'请检查失败记录。';
const focus=winner||good[0];
const calls=Object.keys(D.variants.raw.inputs).length,folds=D.variants.folded?Object.keys(D.variants.folded.folds).length:0;
$('metrics').innerHTML=[['原图调用',calls],['折叠 Conv-BN',folds],['通过数值检查',good.length+' / '+rows.length],['每组正式测量',M.repeat+' 次']].map(([k,v])=>'<article>'+k+'<strong>'+esc(v)+'</strong></article>').join('');
function chart(title,events,span,plan){
 let s='<div><h3>'+esc(title)+'</h3>';
 ['CPU','GPU','H → D','D → H'].forEach((lane,d)=>{
 s+='<div class="lane"><span>'+lane+'</span><div class="track">';
 for(const [i,p,k,a,b] of events){
 if((p<0?k:3-k)!==d||!i||i===plan.members.length-1&&p<0) continue;
 const info=(p<0?plan.members[i].join(' + '):p+' → '+i)+'  '+fmt(a)+' – '+fmt(b)+' ms';
 s+='<i title="'+esc(info)+'" style="left:'+a*100/span+'%;width:'+(b-a)*100/span+'%;background:'+['#4054a1','#008372','#d78a33','#a75171'][d]+'"></i>';
 }
 s+='</div></div>';
 });
 return s+'<small>0 — '+fmt(span)+' ms</small></div>';
}
function draw(r){
 $('title').textContent=label(r);
 $('charts').innerHTML='';$('detail').textContent=r.error||'';
 if(r.error)return;
 const pred=r.p[r.mode],span=Math.max(pred.ms,...r.events.map(e=>e[4]));
 $('charts').innerHTML=chart('模型预测',pred.events,span,r.p)+chart('真机回放',r.events,span,r.p);
 $('detail').textContent='跨设备传输 '+(r.p.traffic/1e6).toFixed(3)+' MB，求解 '+fmt(r.p.solve_ms)+' ms，最大数值误差 '+r.max_error.toExponential(2)+'。'+(r.equivalent!==r.id?'同队列记录为 '+r.equivalent+'。':'');
}
const filters=[['图版本',r=>r.p.variant],['粒度',r=>r.p.grouped?'分组':'逐算子'],['策略',r=>r.p.policy],['传输',r=>r.mode],['设备',r=>Array.from(new Set(r.p.allocation.slice(1,-1))).sort().map(d=>d?'GPU':'CPU').join('+')]];
const fields=filters.map(([name,value])=>{
 const label=document.createElement('label'),field=document.createElement('select');label.textContent=name;
 field.add(new Option('全部',''));new Set(rows.map(value)).forEach(x=>field.add(new Option(x,x)));
 field.onchange=()=>render();label.append(field);$('filters').append(label);return field;
});
function render(preferred){
 const view=rows.filter(r=>filters.every((f,i)=>!fields[i].value||fields[i].value===f[1](r)));
 $('results').innerHTML=table(['方案','任务','CPU 任务','预测','中位数','P95','相对误差','加速比'],view.map(r=>[label(r)+(r.equivalent&&r.equivalent!==r.id?' *':''),r.p.members.length-2,r.p.allocation.slice(1,-1).filter(x=>!x).length,fmt(r.predicted),r.error?'失败':fmt(r.median),fmt(r.p95),pct(r.relative),fmt(r.speedup,2)]));
 const trs=$('results').querySelectorAll('tbody tr');
 trs.forEach((tr,i)=>tr.onclick=()=>{trs.forEach(t=>t.classList.remove('selected'));tr.classList.add('selected');draw(view[i]);});
 if(view.length)trs[Math.max(0,view.indexOf(preferred))].click();
 else {$('title').textContent='无匹配记录';$('charts').innerHTML='';$('detail').textContent='';}
}
render(focus);
const points=M.operator_audit, fresh=points.filter(p=>!p.hit);
$('audit').textContent=points.length+' 项设备与算子规格中，'+fresh.length+' 项未命中查表。'+(fresh.length?'新规格平均绝对百分比误差为 '+pct(fresh.reduce((s,r)=>s+r.relative,0)/fresh.length)+'。':'')+'这些单算子验证在排程冻结后进行。';
$('ops').innerHTML=table(['调用','设备','来源','预测','实测','相对误差'],points.map(p=>[p.id,p.device,p.hit?'查表':'插值',fmt(p.predicted,5),fmt(p.actual,5),pct(p.relative)]));
const decisive=M.pairs.filter(p=>p.correct!==null);
$('pairs').innerHTML='<p>可区分的 '+decisive.length+' 个对照中，模型正确预测了 '+decisive.filter(p=>p.correct).length+' 个方向。区间包含零时，当前样本难以区分两组。</p>'+table(['方案','比较','配对中位差','95% 区间','预测方向'],M.pairs.map(p=>[p.id+' '+p.mode,p.kind==='policy'?'EFT − HEFT':'同步 − 重叠',fmt(p.delta),p.ci.map(x=>fmt(x)).join(' 至 '),p.correct===null?'难以区分':p.correct?'一致':'相反']));
if(M.cupti.sync)$('proof').textContent='固定跨设备对照的独立 GPU 活动采集结果（计算内核与拷贝交叠时长）  '+Object.entries(M.cupti).map(([k,v])=>k+' '+(v.error||fmt(v.overlap_ms,5)+' ms')).join('  /  ');
$('env').textContent=JSON.stringify({graph:D.graph_id,profile:D.profile_id,warmup:M.warmup,repeat:M.repeat,...M.environment},null,2);
</script></html>)GL"
