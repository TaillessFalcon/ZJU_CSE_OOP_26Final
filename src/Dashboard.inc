R"PAGE(
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>计算图调度实验室</title>
<style>
*{box-sizing:border-box}body{margin:0;font:15px/1.65 "Microsoft YaHei",sans-serif;background:#f4f6f9;color:#142b40;font-variant-numeric:tabular-nums}
nav{position:fixed;inset:0 auto 0 0;width:214px;background:#102b3c;padding:36px 18px;color:white;display:flex;flex-direction:column;gap:6px}
nav strong{font-size:19px;margin:0 10px 32px}nav small{overflow:auto;overflow-wrap:anywhere;margin:auto 10px 0;color:#b0c6d1;line-height:2}
button{font:inherit;cursor:pointer;border:0;border-radius:7px;padding:10px 16px;color:inherit;background:#e2e9ef}
nav button{display:block;text-align:left;background:none;color:#c7d9e5}nav button span{font:13px Consolas;margin-right:16px;color:#79bec1}
button:hover{filter:brightness(.94)}nav button:hover,nav button.active{background:#214656;color:white}
main{margin-left:214px;padding:4vh 5vw 60px;max-width:1460px}header,.flex{display:flex;justify-content:space-between;align-items:center;gap:10px;flex-wrap:wrap}
header{font-size:14px;color:#556b80;padding-bottom:16px;border-bottom:1px solid #d4dfe6}
em{color:#08766a;font-style:normal;font-weight:bold}h1{font-size:clamp(26px,3vw,46px);letter-spacing:-.04em;margin:30px 0 6px;line-height:1.35}h2{font-size:21px;margin:0 0 14px}
p{color:#526778;margin:5px 0 18px}article{padding:24px 28px;background:white;border:1px solid #dde6ec;border-radius:12px;margin:18px 0;overflow:auto}
.primary,.chosen{background:#08786f;color:white}.primary{padding:12px 22px;margin-top:8px}
.bar{display:grid;grid-template-columns:178px 1fr 105px;gap:16px;align-items:center;margin:26px 0;font-weight:bold}
.bar span{overflow-wrap:anywhere}.bar b{text-align:right;font-size:24px}.bar b small{font-size:14px}
.track{background:#edf2f6;border-radius:5px;overflow:hidden;height:33px}.track div{height:100%;border-radius:5px}
.insight{font-size:18px;line-height:1.8;margin:22px 0;color:#183d4e}small{font-size:13px;color:#526778}
table{border-collapse:collapse;width:100%;white-space:nowrap;font-size:14px}td,th{padding:10px 12px;text-align:left;border-bottom:1px solid #e3eaf0}th{color:#526778;font-size:13px;background:#edf3f6}td button{padding:4px 8px}
.lane{display:grid;grid-template-columns: minmax(56px,8%) 1fr;overflow-wrap:anywhere;align-items:center;font-size:13px;margin:5px 0}.rail{height:32px;position:relative;background:repeating-linear-gradient(90deg,#f1f5f8 0 calc(20% - 1px),#d9e3eb calc(20% - 1px) 20%)}
.block{position:absolute;overflow:hidden;white-space:nowrap;text-align:center;color:white;line-height:32px;height:32px;border-radius:4px;box-shadow:inset 0 0 0 1px white}
.wait{color:#735730;background:repeating-linear-gradient(135deg,#f7ebd6 0 4px,#fef6e9 4px 8px)}
.axis{display:flex;justify-content:space-between;color:#526778}
details{margin-top:12px}summary{cursor:pointer;color:#08766a}svg{display:block}section{margin:18px 0}
.compare-head{display:flex;flex-wrap:wrap;align-items:center;gap:8px 14px;margin:16px 0}
.compare-head button[aria-pressed=true]{background:#20485c;color:white}
.compare-lane{display:grid;grid-template-columns:105px 1fr 110px;align-items:center;gap:12px;padding:6px 0}
.compare-lane strong{text-align:right}.compare-lane .track{height:17px}
.compare-lane .track div{background:#42658e}.compare-lane:last-child .track div{background:#08786f}
.timings{overflow:auto}.timings table{margin:8px 0 14px}.timings td,.timings th{padding:8px}
.comparison h2{margin:0 0 5px}.comparison p{margin:4px 0 12px}.comparison .flex{margin-top:14px}
@media(max-width:520px){.compare-lane{grid-template-columns:85px 1fr 77px;font-size:13px;gap:6px}}
@media(max-width:820px){nav{position:static;width:100%;padding:10px;flex-direction:row;overflow:auto}nav strong,nav small,nav span{display:none}nav button{white-space:nowrap;padding:7px 10px}main{margin:0;padding:16px}article{padding:16px}.bar{grid-template-columns:1fr 90px;gap:5px}.bar b{font-size:20px;grid-area:1/2}.track{grid-area:2/1/3/3;height:20px}}
@media print{nav,button{display:none}main{margin:0}article{break-inside:avoid}*{print-color-adjust:exact}}
nav{overflow:auto}nav button{padding:8px 12px}nav strong{margin-bottom:16px}
.summary{display:grid;grid-template-columns:repeat(auto-fit,minmax(160px,1fr));gap:14px;margin:22px 0}
.summary div{border-left:3px solid #328f84;padding:5px 16px;background:#e6f2f0}
.summary b{display:block;font-size:25px;font-weight:600}
.heat{width:100%;min-width:70px;border:1px solid #c9dcda;font-weight:600}
.chart{max-width:100%;height:auto}.legend{display:flex;flex-wrap:wrap;gap:14px;font-size:13px}
@media(max-height:710px) and (min-width:821px){nav{padding:12px}nav button{padding:5px 12px}}
</style></head><body><nav><strong>计算图调度实验室</strong><div id="menu" style="display:contents"></div><small id="spec"></small></nav>
<main><header><b>面向算力调度的计算图构建与优化</b><em>✓ 各阶段输出一致</em></header><div id="view"></div></main>
<script>
'use strict';
const {stages:S,runs:R,variants:V,trials:T,winner,links,contention}=JSON.parse(document.querySelector('#data').textContent);
const view=document.querySelector('#view'),menu=document.querySelector('#menu');
S.sort((a,b)=>a.id-b.id);
const original=S[0],optimized=S[S.length-1];
const fmt=x=>Math.abs(x)>0&&Math.abs(x)<1e-5?x.toPrecision(4):Number(x.toFixed(5)).toString();
const ms=x=>fmt(x)+' ms',graph=r=>r.stage===original.id?'原图':'优化图';
const config=r=>r.devices.map(d=>d.name).join(' + ');
const {devices:all}=R.reduce((a,b)=>a.devices.length>b.devices.length?a:b);
const groups=new Set(R.map(r=>r.stage+'|'+config(r))).size;
const names=['实验首页','设备时间线','图优化过程',groups===4?'四组对照':'实验对照','QUBO 验证','退火对照','HEFT 调度','联合选择','内存与链路'];
const lookup=(stage,policy,devices)=>R.find(r=>r.stage===stage && r.policy===policy &&
 r.devices.length===devices.length && r.devices.every((d,i)=>d.name===devices[i].name));
const baseline=lookup(optimized.id,'最低负载',all.slice(0,1));
const load=lookup(optimized.id,'最低负载',all),eft=lookup(optimized.id,'EFT',all);
document.querySelector('#spec').innerHTML=all.map(d=>d.name+'　'+fmt(d.speed)+' 倍算力　'+d.capacity+' MB').join('<br>')+'<br>'+(eft.live?'动态内存':'静态预留')+' · '+(contention?'链路排队':'传输可并行');
const value=s=>s.outputs.map((x,i)=>x+' = '+s.values[i]).join('，');
function table(headers,rows){
 return '<table><thead><tr>'+headers.map(x=>'<th>'+x+'</th>').join('')+'</tr></thead><tbody>'+
 rows.map(row=>'<tr>'+row.map(x=>'<td>'+x+'</td>').join('')+'</tr>').join('')+'</tbody></table>';
}
function compare(a,b){
 if(a.error||b.error)return '缺少可行结果，无法比较';
 const delta=b.ms-a.ms;
 return Math.abs(delta)<1e-9?'时延持平':(delta>0?'慢了 ':'快了 ')+ms(Math.abs(delta));
}
function home(){
 const a=baseline,b=load,c=eft,solo=all.length===1;
 const shown=solo?[b,c]:[a,b,c],limit=Math.max(...shown.map(r=>r.ms))||1;
 const title=solo?'单设备上两种策略耗时相同吗？':a.error||b.error?'当前设备能完成这张图吗？':b.ms>a.ms+1e-9?'为什么增加算力，程序反而变慢？':'增加设备，程序能快多少？';
 const intro=solo?'固定优化图和输入，比较两种策略。':'固定优化图和输入，先增加设备，再更换调度策略。';
 return '<h1>'+title+'</h1><p>'+intro+'以下时间来自仿真。</p><article><div class="flex"><h2>从开始到最后一个算子完成</h2><small>总时延，越短越好</small></div>'+
 shown.map((r,i)=>'<div class="bar"><span>'+config(r)+'　'+(r===a&&!solo?'单独执行':r===c?'最早完成 EFT':r.policy)+'</span>'+
 (r.error?'<small>'+r.error+'</small>':'<div class="track"><div style="width:'+100*r.ms/limit+'%;background:'+['#476689','#cf6a37','#088579'][i]+'"></div></div><b>'+fmt(r.ms)+' <small>ms</small></b>')+'</div>').join('')+
 '<div class="insight">'+(solo?'':'按最低负载分配，加入 '+all.slice(1).map(d=>d.name).join('、')+' 后'+compare(a,b)+'。<br>')+'保持设备不变，改用最早完成时间优先后'+compare(b,c)+'。</div>'+
 '<button class="primary" onclick="show(7)">对比图改写组合　→</button> '+(solo?'':'<button onclick="show(6)">查看 HEFT 排程</button> ')+'<button onclick="show(8)">检查内存与链路</button></article>'+
 '<div class="flex"><small>运行算子　'+original.nodes.length+' → '+optimized.nodes.length+'　　输出　'+value(optimized)+'</small><button onclick="show(3)">完整实验数据</button></div>';
}
function block(start,end,max,color,label,wait=false){
 return '<div class="block '+(wait?'wait':'')+'" title="'+label+'　'+fmt(start)+' – '+ms(end)+'" style="left:'+start/max*100+'%;width:'+(end-start)/max*100+'%;'+(wait?'':'background:'+color)+'">'+((end-start)/max>.072?label:'')+'</div>';
}
function timeline(r,max,g=S.find(s=>s.id===r.stage),caption=graph(r)){
 const node=i=>g.nodes[i].name,device=d=>r.devices[d].name;
 if(r.error)return '<article>'+r.policy+'　'+r.error+'</article>';
 let html='<article><div class="flex"><h2>'+caption+'　'+config(r)+'　'+r.policy+'</h2><b>'+ms(r.ms)+'</b></div>';
 let waits=[];
 r.load.forEach((v,d)=>{
   let last=0;
   html+='<div class="lane">'+device(d)+'<div class="rail">';
   r.tasks.map(([k,a,b],i)=>[k,a,b,i]).sort((x,y)=>x[1]-y[1]).forEach(([k,a,b,i])=>{
    if(k!==d)return;
    if(a>last+1e-9){
     html+=block(last,a,max,'','等待 '+fmt(a-last),true);
     const deps=g.nodes[i].parents.map(p=>[p,r.transfers.find(([from,to])=>from===p&&to===i)?.[3]??r.tasks[p][2]]).sort((a,b)=>b[1]-a[1]);
     waits.push(device(d)+' 在 '+fmt(last)+' 至 '+ms(a)+' 等待 '+(deps.length?node(deps[0][0]):'输入')+'，随后执行 '+node(i)+'。');
    }
    html+=block(a,b,max,d?'#087e74':'#42658e',node(i));last=b;
   });
   html+='</div></div>';
 });
 const links=[];
 for(const [p,i,a,b] of [...r.transfers].sort((x,y)=>x[2]-y[2])){
   let j=links.findIndex(x=>x.end<=a);
   if(j<0){j=links.length;links.push({end:0,s:''})}
   links[j].end=b;links[j].s+=block(a,b,max,'#ce6630',node(p)+' → '+node(i));
 }
 html+=links.map(x=>'<div class="lane">传输<div class="rail">'+x.s+'</div></div>').join('');
 html+='<div class="lane">ms<div class="axis">'+Array.from({length:6},(_,i)=>'<span>'+fmt(i*max/5)+'</span>').join('')+'</div></div>';
 html+='<small>'+waits.join(' ')+'</small><details><summary>算子明细与跨设备传输</summary>'+
 table(['算子','设备','开始 / ms','结束 / ms','计算 / ms'],r.tasks.map(([d,a,b],i)=>[node(i),device(d),fmt(a),fmt(b),fmt(b-a)]));
 if(r.transfers.length)html+=table(['跨设备依赖','大小 / MB','出发 / ms','到达 / ms'],r.transfers.map(([p,i,a,b])=>[node(p)+' → '+node(i),fmt(g.nodes[p].mb),fmt(a),fmt(b)]));
 return html+'</details></article>';
}
function lines(i){
 const list=i<0?[load,eft]:[R[i]];
 const limit=Math.max(.00001,...list.map(r=>r.ms));
 return '<h1>设备何时能开始下一步？</h1><p>蓝色和绿色表示计算，橙色表示跨设备传输，斜纹表示等待输入。悬停可查看起止时刻。</p><div class="flex"><button onclick="show(1)">对比两种贪心策略</button><button onclick="show(3)">选择其他实验</button></div>'+list.map(r=>timeline(r,limit)).join('');
}
function diagram(s){
 const layers=[],pos=[],level=[];
 s.nodes.forEach((op,i)=>{
  const l=1+Math.max(-1,...op.parents.map(p=>level[p]));level[i]=l;
  (layers[l]||(layers[l]=[])).push(i);
 });
 if(!layers.length)return '<p>所有输出可直接读取。</p>';
 const height=Math.max(...layers.map(a=>a.length))*84;
 layers.forEach((group,l)=>group.forEach((i,k)=>pos[i]=[l*204+4,(k+.5)*height/group.length]));
 let paths='',nodes='';
 s.nodes.forEach((op,i)=>{
  const [x,y]=pos[i];
  for(const p of op.parents){
   const [a,b]=pos[p];
   paths+='<path d="M '+(a+150)+' '+b+' C '+(a+178)+' '+b+' '+(x-28)+' '+y+' '+(x-3)+' '+y+'" fill="none" stroke="#7691a3" stroke-width="2" marker-end="url(#arrow'+s.nodes.length+')"/>';
  }
  nodes+='<g transform="translate('+x+' '+y+')"><title>'+op.name+' = '+op.type+'('+op.inputs.join(', ')+')</title><rect y="-31" width="150" height="62" rx="9" fill="#e5f3ef" stroke="#77b9ac"/><text x="75" y="-6" text-anchor="middle" font-weight="bold" fill="#085c56">'+op.name.slice(0,14)+'</text><text x="75" y="16" font-size="12" text-anchor="middle" fill="#35566b">'+op.type+'　'+fmt(op.ms)+' ms</text></g>';
 });
 return '<svg width="'+(layers.length*204-42)+'" height="'+height+'"><defs><marker id="arrow'+s.nodes.length+'" markerWidth="6" markerHeight="6" refX="5" refY="3" orient="auto"><path d="M0 0L6 3L0 6Z" fill="#7691a3"/></marker></defs>'+paths+nodes+'</svg>';
}
function graphs(){
 return '<h1>哪些计算可以省去？</h1><p>按依赖从左向右读取。节点标出基准耗时，输入与常量由设备直接读取。</p><article>'+
 table(['阶段','算子数','变换记录','输出'],S.map((s,i)=>[s.title,s.nodes.length,(i===0&&s.changes.length?'清理无效节点 ':'')+(s.changes.join('，')||'无'),value(s)]))+'</article>'+
 [original,optimized].map((s,i)=>{return '<article><h2>'+(i?'优化图':'原图')+'　'+s.nodes.length+' 个算子</h2><small>'+s.sources.map(([x,v,c])=>(c?'常量 ':'输入 ')+x+' = '+v).join('　')+'</small>'+diagram(s)+'<details><summary>查看算子名称和张量</summary>'+table(['名称','类型','输入','数据量 / MB'],s.nodes.map(n=>[n.name,n.type,n.inputs.join('，'),fmt(n.mb)]))+'</details></article>'}).join('');
}
function experiments(){
 return '<h1>'+groups+' 组实验对照</h1><p>计算负载和传输耗时可以重叠。负载和内存按设备列的顺序排列，各列时间单位均为 ms。</p><article>'+
 table(['计算图','设备','策略','总时延','计算负载','内存 / MB','传输','排程'],R.map((r,i)=>[graph(r),config(r),r.policy,...(r.error?[r.error,'—','—','—','—']:['<b>'+fmt(r.ms)+'</b>',r.load.map(fmt).join(' / '),r.used.join(' / '),fmt(r.traffic),'<button onclick="show(1,'+i+')">详情</button>'])]))+'</article>';
}
function qubo(){
 return '<h1>得分最低的分配也最快吗？</h1><p>枚举只改变设备分配，固定原拓扑顺序。允许任务换序的 HEFT 可以突破这里的时延记录。</p>'+
 R.filter(r=>r.policy==='QUBO').sort((a,b)=>b.devices.length-a.devices.length||b.stage-a.stage).map(r=>{
 const i=R.indexOf(r),valid=!r.error&&r.feasible;
 let h='<article><h2>'+graph(r)+'　'+config(r)+'</h2><p>可行分配 '+(r.count?r.feasible+' / '+r.count:'未枚举')+'　　二进制变量 '+r.bits+'　　惩罚系数 '+fmt(r.penalty)+'　　求解用时 '+ms(r.elapsed)+'</p>';
 if(r.error)h+='<p>'+r.error+'</p>';
 h+=table(['指标','原版 QUBO','枚举最优','差距'],[['模型分数',r.error?'—':fmt(r.score),r.feasible?fmt(r.optimal):'—',valid?fmt(r.score-r.optimal):'—'],['仿真时延',r.error?'—':ms(r.ms),r.feasible?ms(r.fastest):'—',valid?ms(r.ms-r.fastest):'—']]);
 if(r.shortlist.length){
   const selected=lookup(r.stage,'QUBO 复选',r.devices);
   const ops=S.find(stage=>stage.id===r.stage).nodes.map(op=>op.name);
   h+='<section><h2>用仿真时延复选</h2><p>原版 '+ms(r.ms)+'，复选 '+ms(selected.ms)+'。设备顺序对应 '+ops.join(' → ')+'。</p>'+
      table(['下标 i','设备顺序','模型分数','仿真时延','选择'],r.shortlist.map((c,k)=>[
        k,c.allocation.map(d=>r.devices[d].name).join(' · '),fmt(c.score),ms(c.latency),
        (k===0?'原版 ':'')+(k===r.winner?'<b>复选采用</b>':'')
      ]))+'<small>候选来自同一次退火，时延相同保留靠前的方案。枚举仅用于验证。求解用时含复选，不含枚举。</small></section>';
   h+='<button class="primary" onclick="show(1,'+R.indexOf(selected)+')">查看复选排程</button> ';
 }
 if(r.trace.length&&r.load.length>1){
   h+='<section><b>退火过程中的最佳可行分数</b><p>种子 '+r.seed+'，温度从 '+fmt(r.startTemperature)+' 降到 '+fmt(r.endTemperature)+'，共 '+r.steps+' 步。仅列出更新最佳分数的时刻。</p>'+
   table(['迭代步','最低分数'],r.trace.map(([k,v])=>[k,fmt(v)]))+'</section>';
 }
 return h+'<button onclick="show(1,'+i+')">查看原版排程</button></article>';
 }).join('');
}
function compareTimelines(stage){
 const list=['QUBO','QUBO 复选','时延退火'].map(name=>lookup(stage,name,all)).filter(r=>r&&!r.error);
 const max=Math.max(0.00001,...list.map(r=>r.ms));
 view.innerHTML='<h1>退火方案的设备时间线</h1><p>各图使用相同的时间刻度，斜纹表示等待输入。</p><button onclick="show(5,'+stage+')">返回退火对照</button>'+list.map(r=>timeline(r,max)).join('');
 window.scrollTo(0,0);
}
function annealing(stage){
 if(all.length<2)return '<h1>退火对照</h1><p>当前只有一台设备，所有任务的去向已经确定。使用至少两台设备时可比较两种退火评分。</p>';
 const g=stage===original.id?original:optimized;
 const q=lookup(g.id,'QUBO',all),top=lookup(g.id,'QUBO 复选',all),direct=lookup(g.id,'时延退火',all);
 const choices=[q,top,direct].filter(Boolean);
 const ok=choices.filter(r=>!r.error);
 const limit=Math.max(...ok.map(r=>r.ms),0.00001);
 const controls=[optimized,original].map(s=>'<button aria-pressed="'+(g===s)+'" onclick="show(5,'+s.id+')">'+(s===optimized?'优化图':'原图')+' · '+s.nodes.length+' 个算子</button>').join('');
 const summary=q.steps&&direct.steps?'相同起点、随机种子 '+direct.seed+'、各 '+direct.steps+' 次提案。两种评分可能让搜索走向不同的方案。':'设备 '+config(direct)+'。';
 let html='<h1>直接用时延评分，排程会更快吗？</h1><div class="compare-head">'+controls+'</div><p>'+summary+'</p>';
 if(!g.nodes.length)return html+'<article>所有输出都已确定，时延为 0 ms，无需搜索。</article>';
 html+='<article class="comparison"><h2>排程的仿真时延</h2><p>从第一个算子启动到最后一个完成，越短越好。'+(q.feasible?'固定顺序下，枚举最短为 '+ms(q.fastest)+'。':'当前没有可用的枚举最短值。')+'</p><div>'+
 choices.map(r=>r.error?'<p>'+r.policy+'　'+r.error+'</p>':'<div class="compare-lane"><span>'+r.policy+'</span><div class="track"><div style="width:'+100*r.ms/limit+'%"></div></div><strong>'+ms(r.ms)+'</strong></div>').join('')+'</div>';
 if(ok.length){
   html+='<div class="flex"><small>按相同刻度查看设备等待和并行计算</small><button onclick="compareTimelines('+g.id+')">对齐时间线</button></div>';
 }
 html+='</article>';
 const active=[q,direct].filter(r=>r.steps);
 if(!active.length)return html;
 const replayCount=r=>r===q?r.shortlist.length:r.steps+1-r.overCapacity;
 html+='<article class="comparison"><h2>电脑为找方案花了多久？</h2><p>每次运行的用时会波动。评分次数含初始方案，回放次数排除验证和展示。</p>'+
 '<div class="timings">'+table(['评分方式','评分次数','超容量','仿真回放','搜索用时','求解总用时'],active.map(r=>[r===q?'QUBO + 复选':'时延退火',r.steps+1,r.overCapacity,replayCount(r),ms(r.searchMs),ms(r.elapsed)]))+'</div>'+
 '<small>QUBO 用矩阵打分，搜索后最多回放四份候选。时延退火对每份可行提案回放，超容量时只计算惩罚。总用时含建模和复选，不含穷举。</small></article>';
 if(direct.trace.length)html+='<article class="comparison"><h2>时延退火何时找到更快的排程？</h2><p>只记录历史最佳时延下降的时刻，步数 0 表示初始方案。</p>'+
 table(['提案步数','当时最短时延'],direct.trace.map(([step,time])=>[step,ms(time)]))+'</article>';
 return html;
}
function cards(items){
 return '<div class="summary">'+items.map(([k,v])=>'<div><small>'+k+'</small><b>'+v+'</b></div>').join('')+'</div>';
}
function heft(stage){
 if(all.length===1)return '<h1>HEFT 调度</h1><p>请使用多台设备比较调度顺序。</p>';
 const g=stage===original.id?original:optimized;
 const a=lookup(g.id,'EFT',all),b=lookup(g.id,'HEFT',all);
 const limit=Math.max(0.00001,a.ms,b.ms);
 const controls=[optimized,original].map(s=>'<button aria-pressed="'+(g===s)+'" onclick="show(6,'+s.id+')">'+(s===optimized?'优化图':'原图')+'</button>').join('');
 let html='<h1>先安排谁，何时开工？</h1><div class="compare-head">'+controls+'</div>'+
 '<p>从输出反推每条路径的剩余代价。在前驱已安排的算子中，优先安排分数高的，再寻找最早完成的设备空档。</p>'+
 cards([['按拓扑顺序 · EFT',a.error?'无排程':ms(a.ms)],['关键路径 · HEFT',b.error?'无排程':ms(b.ms)],['相对 EFT',compare(a,b)]]);
 if(!g.nodes.length)return html+'<p>全部输出已确定。</p>';
 if(!b.error)html+='<article><h2>安排顺序与实际执行</h2><p>先安排的任务可能还在等待输入。后安排的独立任务可以填进空档，提前开始。</p>'+
 table(['次序','EFT 考虑','HEFT 考虑','向上优先级','设备','开始 / ms','结束 / ms'],b.order.map((i,k)=>{
    const [d,start,end]=b.tasks[i];
    return [k+1,g.nodes[k].name,'<em>'+g.nodes[i].name+'</em>',fmt(b.rank[i]),all[d].name,fmt(start),fmt(end)];
 }))+'</article>';
 return html+timeline(a,limit)+timeline(b,limit);
}
function cost(selected){
 const policy=['最低负载','EFT','HEFT','QUBO'];
 const best=T[winner],chosen=T[selected]||best;
 const scale=Math.max(.00001,...T.filter(r=>!r.error).map(r=>r.ms));
 const rows=[0,1,3,7,2,4,5,6].map(mask=>{
    const s=V[mask];
    return [s.title,s.nodes.length,...policy.map(p=>{
        const i=T.findIndex(t=>t.stage===mask&&t.policy===p),r=T[i];
        if(!r)return '—';
        if(r.error)return '<small title="'+r.error+'">无排程</small>';
        const c=Math.round(94-19*(1-r.ms/scale));
        return '<button class="heat" style="background:hsl(171,43%,'+c+'%)" onclick="show(7,'+i+')" aria-label="'+s.title+' '+p+'">'+(i===winner?'★ ':'')+fmt(r.ms)+'</button>';
    })];
 });
 let html='<h1>改写越多，排程越快吗？</h1><p>枚举固定顺序下三项改写的全部开关组合。每种组合均核对当前输入的输出，按仿真时延选择图与贪心调度策略。单位为 ms。</p>';
 if(best)html+=cards([['选中组合',V[best.stage].title],['策略',best.policy],['仿真时延',ms(best.ms)]]);
 html+='<article><h2>点击时延查看对应排程</h2>'+table(['启用的改写','算子数',...policy],rows)+
 '<small>前四行按顺序逐步启用改写。颜色越深越快，★ 为首次达到最短值的候选。QUBO 仅作小图前缀参照。横线表示未运行。</small></article>';
 if(chosen)html+=timeline(chosen,scale,V[chosen.stage],V[chosen.stage].title);
 return html;
}
function memory(index){
 const list=R.filter(r=>r.devices.length===all.length&&!r.error&&['最低负载','EFT','HEFT'].includes(r.policy));
 const r=R[index]||list.find(x=>x.stage===optimized.id&&x.policy==='HEFT')||list[0];
 let html='<h1>内存何时可以释放？</h1>';
 if(!r)return html+'<p>未找到可行排程。请查看各策略的容量或算子限制。</p>';
 html+='<div class="compare-head">'+list.map(x=>'<button aria-pressed="'+(x===r)+'" onclick="show(8,'+R.indexOf(x)+')">'+graph(x)+' · '+x.policy+'</button>').join('')+'</div>';
 const g=S.find(s=>s.id===r.stage),colors=['#14518a','#078172','#bc5f20','#805595','#885137','#407052'];
 html+='<p>'+(r.live?'生产端保留到最后一次本地消费或发出完成。接收缓冲占用到消费完成，最终输出继续保留。':'静态模式下，每个算子的预留持续到整图结束。可用 --hardware examples/live.cfg 查看动态释放。')+'</p>';
 const yMax=Math.max(1,...r.used),xMax=r.ms||1;
 const X=t=>56+t/xMax*710,Y=v=>224-v/yMax*190;
 let svg='<svg class="chart" viewBox="0 0 800 272" width="900" role="img" aria-label="各设备内存随时间变化">';
 for(let k=0;k<=4;k++){
    const y=Y(yMax*k/4),x=X(xMax*k/4);
    svg+='<path d="M56 '+y+'H766" stroke="#dee6eb"/><text x="46" y="'+(y+5)+'" text-anchor="end">'+fmt(yMax*k/4)+'</text><text x="'+x+'" y="248" text-anchor="middle">'+fmt(xMax*k/4)+'</text>';
 }
 svg+='<text x="15" y="19">MB</text><text x="750" y="269">ms</text>';
 const rows=all.map((d,i)=>{
    let points=r.memory[i];
    if(!points){
        let v=0;
        points=r.tasks.map(([k,a],j)=>[k,a,j]).filter(x=>x[0]===i).sort((a,b)=>a[1]-b[1]).map(([,a,j])=>[a,v+=g.nodes[j].memory]);
    }
    const color=colors[i%colors.length];
    svg+='<path fill="none" stroke="'+color+'" stroke-width="3" d="M56 224'+points.map(([t,v])=>'H'+X(t)+'V'+Y(v)).join('')+'H766"/>';
    svg+=points.map(([t,v])=>'<circle cx="'+X(t)+'" cy="'+Y(v)+'" r="3" fill="'+color+'"><title>'+d.name+' · '+ms(t)+' · '+v+' MB</title></circle>').join('');
    return ['<b style="color:'+color+'">'+d.name+'</b>',r.used[i]+' / '+d.capacity,ms(d.launch),r.ms?fmt(100*r.load[i]/r.ms)+'%':'—'];
 });
 html+='<article><h2>设备内存曲线</h2>'+svg+'</svg>'+table(['设备','峰值 / 容量（MB）','启动开销','计算利用率'],rows)+'</article>';
 html+='<article><h2>有向带宽 · MB/ms</h2><p>'+(contention?'同方向传输按调度预约顺序排队，反向独立。':'不同传输可以重叠。')+'</p>'+table(['发送 ↓ 接收 →',...all.map(d=>d.name)],links.map((row,i)=>[all[i].name,...row.map(x=>x?fmt(x):'—')]))+'</article>';
 return html+timeline(r,xMax);
}
function show(page,index=-1){
 menu.innerHTML=names.map((name,i)=>'<button class="'+(page===i?'active':'')+'" onclick="show('+i+')"><span>0'+(i+1)+'</span>'+name+'</button>').join('');
 view.innerHTML=[home,lines,graphs,experiments,qubo,annealing,heft,cost,memory][page](index);
 if(page===7&&index>=0)view.lastElementChild.scrollIntoView({block:'nearest'});
 else window.scrollTo(0,0);
}
show(({heft:6,cost:7,memory:8})[location.hash.slice(1)]||0);
</script></body></html>
)PAGE"
