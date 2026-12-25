"""Rebuild the paper figures from the six captured runs and the benchmark CSV.

Run from any directory with Python, NumPy, Matplotlib and a Chinese font.
No GPU, model weights, scheduler binary or network access is needed.
"""
import csv
from collections import defaultdict
import io
import json
from pathlib import Path
import random
from statistics import median
from zipfile import ZipFile

import matplotlib
matplotlib.use("Agg")
from matplotlib import font_manager as fm, pyplot as plt
from matplotlib.lines import Line2D
from matplotlib.patches import Patch
import numpy as np

ROOT = Path(__file__).resolve().parents[1]
HERE = Path(__file__).resolve().parent
OUT = HERE / "figures"
DATA = HERE / "tables"
OUT.mkdir(exist_ok=True)
DATA.mkdir(exist_ok=True)
SEED = 2026
B = 10000
MODELS = {
    "fire_56": "Fire", "branch_56": "双分支", "wide_56": "加宽分支",
    "deep_56": "加深分支", "residual_56": "残差块", "resnet18_224": "ResNet-18",
}
FAMILIES = {
    "fork": "并行分支", "random": "随机 DAG", "network": "分层网络",
    "diamond": "菱形汇合", "residual": "残差连接", "chain": "长链",
}
RN = "resnet18_224"
INK, MUTED, GRID = "#102F43", "#426073", "#DDE4E6"
BLUE, TEAL, ORANGE, GREY = "#285D99", "#007B6E", "#B64B1E", "#D5DFE5"
FONT = next((x for x in ("Microsoft YaHei", "Noto Sans CJK SC", "Source Han Sans SC", "SimHei")
             if x in {f.name for f in fm.fontManager.ttflist}), None)
if not FONT:
    raise RuntimeError("Install a Simplified Chinese font, e.g. Noto Sans CJK SC.")
plt.rcParams.update({
    "font.family": FONT, "font.size": 9.0, "text.color": INK, "axes.labelcolor": INK,
    "xtick.color": MUTED, "ytick.color": INK, "axes.linewidth": .75,
    "axes.spines.top": False, "axes.spines.right": False, "axes.edgecolor": "#8095A0",
    "axes.axisbelow": True, "xtick.major.size": 3, "ytick.major.size": 0,
    "axes.unicode_minus": True, "legend.frameon": False, "legend.fontsize": 8.6,
    "pdf.fonttype": 42, "svg.fonttype": "path", "svg.hashsalt": "GraphLab",
    "savefig.facecolor": "white", "lines.solid_capstyle": "round",
})


def require(condition, message):
    if not condition:
        raise ValueError(message)


def write_table(name, records):
    with (DATA / (name + ".csv")).open("w", newline="", encoding="utf-8-sig") as f:
        w = csv.DictWriter(f, fieldnames=list(records[0]), lineterminator="\n")
        w.writeheader()
        w.writerows(records)


def paired_interval(deltas):
    # Match the original 2,000-resample order-statistic definition exactly.
    rng = random.Random(SEED)
    med = sorted(median(rng.choices(deltas, k=len(deltas))) for _ in range(2000))
    return med[49], med[1949]


def hardware():
    rows, pairs, audits, traces, series = {}, [], [], [], {}
    for model in MODELS:
        path = ROOT / "evidence" / model
        m, p, g = [json.loads((path / (s + ".json")).read_text("utf8"))
                   for s in ("measurements", "plan", "graph")]
        require(m["graph_id"] == p["graph_id"] == g["graph_id"] and
                m["profile_id"] == p["profile_id"], model)
        plans = {t["id"]: t for t in p["plans"]}
        for r in m["rows"]:
            pid, mode = r["id"], r["mode"]
            plan = plans[pid]
            key = model, pid, mode
            require(key not in rows and r["queues"] == plan["queues"] and
                    r["members"] == plan["members"] and "error" not in r, key)
            x = np.asarray(r["samples"], dtype=float)
            n = len(x)
            require(n == m["repeat"] == 30 and np.all(np.isfinite(x) & (x > 0)), key)
            mid, tail = float(np.median(x)), float(np.quantile(x, .95, method="inverted_cdf"))
            require(abs(mid-r["median"]) < 1e-8 and abs(tail-r["p95"]) < 1e-8, key)
            indices = np.random.default_rng(SEED).integers(n, size=(B,n))
            low, high = np.quantile(np.median(x[indices],axis=1), [.025,.975])
            predicted = plan[mode]["ms"]
            require(abs(predicted - r["predicted"]) < 1e-8, key)
            copies = [e for e in plan[mode]["events"] if e[1] >= 0]
            series[key] = x
            rows[key] = dict(model=model, plan=pid, mode=mode, graph=plan["variant"],
                policy=plan["policy"], grouped=plan["grouped"], calls=sum(map(len,plan["members"])),
                tasks=len(plan["members"])-2, cpu_tasks=plan["allocation"][1:-1].count(0),
                gpu_tasks=plan["allocation"][1:-1].count(1), rounds=n, median_ms=mid,
                ci_low_ms=low, ci_high_ms=high, p95_ms=tail, predicted_ms=predicted,
                absolute_error_ms=abs(predicted-mid), ape_pct=100*abs(predicted/mid-1),
                copies=len(copies), transfer_bytes=plan["traffic"],
                predicted_copy_sum_ms=sum(e[4]-e[3] for e in copies),
                solve_ms=plan["solve_ms"], max_abs_error=r["max_error"],
                same_queue_as=r["equivalent"], speedup=r["speedup"])
        for r in m["pairs"]:
            a = model,r["id"],r["mode"]
            b = ((model,r["id"],"overlap") if r["kind"]=="transfer"
                 else (model,r["id"].replace("-EFT","-HEFT"),r["mode"]))
            diff = (series[a]-series[b]).tolist()
            lo,hi = paired_interval(diff)
            require(np.allclose([median(diff),lo,hi],[r["delta"],*r["ci"]],atol=1e-9),a)
            pairs.append(dict(model=model, comparison=r["kind"], first=a[1], mode_a=a[2],
                second=b[1],mode_b=b[2],paired_median_ms=median(diff),
                ci_low_ms=lo,ci_high_ms=hi,includes_zero=lo<=0<=hi,
                identical_call_queues=rows[a]["same_queue_as"]==rows[b]["same_queue_as"]))
        for r in m["operator_audit"]:
            audits.append(dict(model=model,**r))
        for mode,trace in m["cupti"].items():
            shared = sum(max(0,min(b,d)-max(a,c)) for a,b in trace["kernels"] for c,d in trace["copies"])
            require(abs(shared-trace["overlap_ms"]) < 1e-6,model)
            traces.append(dict(model=model,mode=mode,kernels=len(trace["kernels"]),
                               copies=len(trace["copies"]),observed_overlap_ms=shared))
    require(len(rows)==76 and sum(row["rounds"] for row in rows.values()) == 2280,"run count")
    write_table("hardware",list(rows.values()))
    write_table("paired",pairs)
    write_table("operator_audit",audits)
    write_table("gpu_activity",traces)
    selected=[]
    for model in MODELS:
        row = rows[model,"raw-group-HEFT","sync"]
        base = min((rows[model,"raw-op-"+d,"sync"] for d in ("CPU","GPU")),key=lambda x:x["median_ms"])
        ratio = base["median_ms"] / row["median_ms"]
        require(abs(ratio-row["speedup"])<1e-9,model)
        selected.append(dict(model=model,baseline=base["policy"],single_ms=base["median_ms"],
            heft_ms=row["median_ms"],speedup=ratio,cpu_tasks=row["cpu_tasks"],gpu_tasks=row["gpu_tasks"]))
    write_table("cross_model",selected)
    return rows,pairs,selected


def simulated():
    path=ROOT/"experiments"/"reference"
    cases=defaultdict(dict)
    with ZipFile(path/"measurements.zip") as z, z.open("raw.csv") as f:
        data=csv.DictReader(io.TextIOWrapper(f,encoding="utf-8-sig",newline=""))
        for r in data:
            k = r["case"],r["family"],int(r["n"])
            cases[k].setdefault(r["policy"],[]).append((float(r["latency_ms"]),r["optimum_ms"]))
    require(len(cases)==2034,"simulation count")
    counts={k:[0,0,0] for k in FAMILIES}
    exact={k:0 for k in ("EFT","HEFT")}
    for (_,family,n),policies in cases.items():
        require(len(policies)==8 and all(len(v)==3 and len(set(v))==1 for v in policies.values()),family)
        if n==5:
            for name in exact:
                cost,best=policies[name][0]
                exact[name]+=int(abs(cost-float(best))<=1e-8)
        else:
            delta=policies["EFT"][0][0]-policies["HEFT"][0][0]
            counts[family][0 if delta>1e-8 else 2 if delta< -1e-8 else 1]+=1
    require(exact=={"EFT":12,"HEFT":13},exact)
    with (path/"summary.csv").open(encoding="utf-8-sig") as f:
        for r in csv.DictReader(f):
            if r["cohort"]=="sweep" and r["policy"]=="HEFT" and r["family"] in counts:
                require(counts[r["family"]]==[int(r[s+"_vs_EFT"]) for s in ("wins","ties","losses")],r)
    require(all(sum(c)==336 for c in counts.values()),counts)
    write_table("simulation",[dict(family=k,heft_faster=a,tie=b,heft_slower=c,configs=a+b+c)
                              for k,(a,b,c) in counts.items()])
    return counts


def save(fig,stem):
    # Fixed physical width. No tight cropping, so the two half-width figures align.
    for fmt in ("pdf","svg","png"):
        params = dict(dpi=600) if fmt=="png" else dict(metadata={"Date":None} if fmt=="svg" else {"CreationDate":None})
        path = OUT / (stem + "." + fmt)
        fig.savefig(path, **params)
        if fmt == "svg":
            # Matplotlib pads each path segment before a newline.
            lines = path.read_text(encoding="utf-8").splitlines()
            path.write_text("".join(line.rstrip() + "\n" for line in lines),
                            encoding="utf-8", newline="\n")
    fig.savefig(OUT/(stem+".preview.png"),dpi=144)
    plt.close(fig)


def clean(ax,axis="x"):
    ax.grid(axis=axis,color=GRID,linewidth=.6)
    ax.spines["left" if axis=="x" else "bottom"].set_visible(False)
    ax.tick_params(labelsize=8.7)


def heading(fig,x,s):
    fig.text(x,.966,s,fontsize=10.4,fontweight="bold",va="top",ha="left")


def key(ax,entries,at=(0,1.035)):
    ax.legend(handles=[Line2D([],[],color=c,marker=mk,linestyle="none",markersize=5,label=t)
                       for t,c,mk in entries],ncol=len(entries),loc="lower left",
              bbox_to_anchor=at,borderaxespad=0,handlelength=.9,handletextpad=.45,columnspacing=1.15)


def latency(rows):
    fig=plt.figure(figsize=(4.08,2.80))
    heading(fig,.016,"ResNet-18 折叠前后的时延")
    ax=fig.add_axes([.235,.19,.50,.61])
    clean(ax)
    policies=["op-GPU","op-EFT","op-HEFT","group-EFT","group-HEFT"]
    ax.set_yticks(range(5),["纯 GPU","逐算子 EFT","逐算子 HEFT","分组 EFT","分组 HEFT"])
    ax.set_ylim(4.58,-.70)
    ax.set_xlim(6,21)
    ax.set_xticks([6,9,12,15,18,21])
    ax.set_xlabel("同步传输时延（ms）",labelpad=4)
    ax.set_axisbelow(True)
    for j,(variant,color,mk,label) in enumerate([("raw",BLUE,"o","原图"),("folded",ORANGE,"D","折叠")]):
        ax.text(1.24+j*.245,1.045,label,transform=ax.transAxes,ha="right",color=color,fontsize=8.7,fontweight="bold")
        for i,p in enumerate(policies):
            r=rows[RN,variant+"-"+p,"sync"]
            v=r["median_ms"]
            ax.errorbar(v,i+(j-.5)*.32,xerr=[[v-r["ci_low_ms"]],[r["ci_high_ms"]-v]],
                        color=color,fmt=mk,ms=4.6,capsize=2,capthick=.9,elinewidth=1.1)
            ax.text(1.24+j*.245,i,f"{v:.2f}",ha="right",va="center",color=color,
                    transform=ax.get_yaxis_transform(),fontsize=8.7)
    key(ax,[("原图",BLUE,"o"),("折叠",ORANGE,"D")],(-.47,1.01))
    save(fig,"01_latency")


def reversal(rows):
    fig=plt.figure(figsize=(3.68,2.80))
    heading(fig,.022,"折叠图的预测与实测排名")
    ax=fig.add_axes([.145,.19,.83,.61])
    clean(ax,"y")
    ax.tick_params(axis="x",length=0,pad=6)
    ax.set_xlim(-.53,1.53)
    ax.set_ylim(0,16)
    ax.set_yticks([0,4,8,12,16])
    ax.set_ylabel("时延（ms）")
    ax.set_xticks([0,1],["模型预测","实测中位数"])
    for j,(p,c) in enumerate([("op-GPU",TEAL),("group-HEFT",BLUE)]):
        row=rows[RN,"folded-"+p,"sync"]
        xs=np.arange(2)+(j-.5)*.385
        ys=[row["predicted_ms"],row["median_ms"]]
        ax.bar(xs,ys,width=.34,color=c,hatch="///" if j else "",edgecolor="white",linewidth=.4)
        for x,y in zip(xs,ys):
            ax.text(x,y+.32,f"{y:.2f}",ha="center",va="bottom",color=c,fontsize=9.3,fontweight="bold")
    ax.legend(handles=[Patch(facecolor=TEAL,label="纯 GPU"),Patch(facecolor=BLUE,edgecolor="white",hatch="///",label="分组 HEFT")],
              loc="lower left",bbox_to_anchor=(-.08,1.01),borderaxespad=0,ncol=2,handlelength=1.4)
    save(fig,"02_reversal")


def mechanism(rows,pairs):
    fig=plt.figure(figsize=(7.8,2.8))
    heading(fig,.008,"(a)  折叠图的跨设备传输量与拷贝次数")
    ax=fig.add_axes([.123,.198,.285,.63])
    clean(ax)
    ax.set_yticks([0,1,2],["纯 GPU","逐算子 HEFT","分组 HEFT"])
    ax.set_xlim(0,8)
    ax.set_xticks(range(0,9,2))
    ax.set_xlabel("每次推理的传输量（MB）",labelpad=5)
    ax.set_ylim(2.53,-.6)
    ax.text(1.13,1.02,"次数",ha="center",transform=ax.transAxes,color=MUTED,fontsize=8.8)
    for i,p in enumerate(["op-GPU","op-HEFT","group-HEFT"]):
        r=rows[RN,"folded-"+p,"sync"]
        v=r["transfer_bytes"]/1e6
        c=[TEAL,BLUE,BLUE][i]
        ax.barh(i,v,height=.52,color=c)
        ax.text(v-.19 if i else v+.2,i,f"{v:.2f}",va="center",ha="right" if i else "left",
                color="white" if i else c,fontweight="bold")
        ax.text(1.13,i,str(r["copies"]),transform=ax.get_yaxis_transform(),ha="center",va="center",fontsize=9.5)
    heading(fig,.518,"(b)  固定排程后，独立传输流节省的时间")
    ax=fig.add_axes([.68,.198,.305,.63])
    clean(ax)
    ax.axvline(0,color=INK,linestyle="--",lw=.9)
    ax.axhline(3.5,lw=.7,color=GRID)
    sub=[r for r in pairs if r["model"]==RN and r["comparison"]=="transfer"]
    require(len(sub)==8,"8 paired contrasts expected")
    labels=[]
    for i,r in enumerate(sub):
        stage,grain,policy=r["first"].split("-")
        labels.append(("原图" if stage=="raw" else "折叠")+" "+("逐算子" if grain=="op" else "分组")+" "+policy)
        v=r["paired_median_ms"]
        ax.errorbar(v,i,xerr=[[v-r["ci_low_ms"]],[r["ci_high_ms"]-v]],fmt="o" if i<4 else "D",
                    color=BLUE if i<4 else ORANGE,ms=4.4,elinewidth=1.05,capsize=2.2,capthick=.9)
    ax.set_yticks(range(8),labels,fontsize=8)
    ax.set_ylim(7.60,-.65)
    ax.set_xlim(-1.62,1.62)
    ax.set_xticks([-1.5,-.75,0,.75,1.5],["−1.5","−0.75","0","0.75","1.5"])
    ax.set_xlabel("同步时延 − 独立流时延（ms）",labelpad=5)
    save(fig,"03_transfer")


def generalization(counts,selected):
    fig=plt.figure(figsize=(7.8,2.82))
    heading(fig,.009,"(a)  仿真中 HEFT 与 EFT 的时延比较")
    ax=fig.add_axes([.100,.18,.365,.605])
    ax.set_ylim(5.55,-.52)
    ax.set_yticks(range(6),list(FAMILIES.values()))
    ax.set_xlim(0,336)
    ax.set_xticks([0,84,168,252,336])
    ax.set_xlabel("每类计算图的配置数",labelpad=4)
    ax.spines["left"].set_visible(False)
    for i,nums in enumerate(counts.values()):
        start=0
        for j,(v,c) in enumerate(zip(nums,[TEAL,GREY,ORANGE])):
            ax.barh(i,v,left=start,height=.64,color=c)
            if v>=32:
                ax.text(start+v/2,i,str(v),ha="center",va="center",color=INK if j==1 else "white",fontsize=8.2,fontweight="bold")
            start+=v
    ax.legend(handles=[Patch(facecolor=c,label=t) for c,t in zip([TEAL,GREY,ORANGE],["更快","持平","更慢"])],
              loc="lower left",bbox_to_anchor=(-.17,1.02),borderaxespad=0,ncol=3,handlelength=1,handletextpad=.5,columnspacing=1)
    heading(fig,.52,"(b)  真机上分组 HEFT 与最快单设备的比较")
    ax=fig.add_axes([.648,.18,.33,.605])
    clean(ax)
    ax.set_yticks(range(6),[MODELS[r["model"]] for r in selected])
    ax.set_ylim(5.55,-.52)
    ax.set_xlim(.63,1.065)
    ax.set_xticks([.7,.8,.9,1.0],["0.7","0.8","0.9","1.0"])
    ax.set_xlabel("单设备时延 / 分组 HEFT 时延",labelpad=4)
    ax.axvline(1,lw=1,linestyle="--",color=INK)
    ax.text(1,-.92,"等速",ha="center",fontsize=8.3,color=MUTED)
    for i,r in enumerate(selected):
        v=r["speedup"]
        ax.plot([v,1],[i,i],color="#B8CAD4",lw=1.65)
        ax.plot(v,i,"o" if r["baseline"]=="GPU" else "s",ms=5.7,color=BLUE)
        ax.text(v-.012,i,f"{v:.2f}",ha="right",va="center",fontsize=8.7,color=BLUE)
    key(ax,[("GPU 基准",BLUE,"o"),("CPU 基准",BLUE,"s")],(-.28,1.02))
    save(fig,"04_scope")


if __name__=="__main__":
    rows,pairs,selected=hardware()
    counts=simulated()
    latency(rows)
    reversal(rows)
    mechanism(rows,pairs)
    generalization(counts,selected)
    print(len(rows),"hardware records,",len(pairs),"paired contrasts,",sum(map(sum,counts.values())),"synthetic configs")
