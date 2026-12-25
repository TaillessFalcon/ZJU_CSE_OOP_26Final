# GraphLab 实验图表

[实验数据汇总 PDF](实验数据汇总.pdf) 包含三页实验结果、测量条件和图注。[网页版](summary.html) 可以离线打开，请保留相邻的 figures 目录。

## 四幅图

论文排版可使用矢量 PDF，网页可使用文字转曲的 SVG，插入幻灯片可使用 600 dpi PNG。图 1、2 适合并排，图 3、4 适合跨双栏。

| 图号 | 内容 | 下载 |
| --- | --- | --- |
| 1 | ResNet-18 在同步传输下的折叠前后时延。点为 30 轮的中位数，横线为 95% 置信区间。 | [PDF](figures/01_latency.pdf) · [SVG](figures/01_latency.svg) · [PNG](figures/01_latency.png) |
| 2 | 同一折叠图的预测时延与实测中位数。模型预测分组 HEFT 快 0.43 ms，实测纯 GPU 快 4.00 ms。 | [PDF](figures/02_reversal.pdf) · [SVG](figures/02_reversal.svg) · [PNG](figures/02_reversal.png) |
| 3 | 每次推理的传输量和拷贝次数，以及固定排程后同步传输与独立流的配对时差。正值表示独立流更快。 | [PDF](figures/03_transfer.pdf) · [SVG](figures/03_transfer.svg) · [PNG](figures/03_transfer.png) |
| 4 | 左图在 2,016 组仿真配置下比较 HEFT 与 EFT。右图在六张原图上比较同步分组 HEFT 和最快单设备，超过 1 表示分组更快。 | [PDF](figures/04_scope.pdf) · [SVG](figures/04_scope.svg) · [PNG](figures/04_scope.png) |

## 数据与统计方法

- [真机明细](tables/hardware.csv) 含 76 组配置的中位数、P95、预测误差、传输量和任务分配。中位数置信区间用 10,000 次有放回重采样的 2.5% 和 97.5% 分位数计算。P95 取排序后第 29 个样本。所有差值均先计算再舍入。
- [配对比较](tables/paired.csv) 在同一轮内计算第一种方案减第二种方案的时差，对 30 个时差取中位数。沿用原始实验的 2,000 次重采样，取排序后第 50 和第 1,950 个值作为区间端点。两种重采样均使用种子 2026。同一调用队列的重复计时差异不能解释为策略优势。
- [算子验证](tables/operator_audit.csv) 中 hit 为 False 表示需插值。relative 是相对误差的小数值。算子误差与整图误差分开报告。
- [GPU 活动](tables/gpu_activity.csv) 统计固定设备分配下内核与拷贝区间的交叠。三张双分支图各有两份轨迹，无法由此推断 ResNet-18 的交叠时间。
- [跨模型对照](tables/cross_model.csv) 给出原图同步模式下较快单设备的时延与分组 HEFT 时延之比。残差块的分组排程也只使用 CPU。
- [仿真汇总](tables/simulation.csv) 按结构统计常规配置。重复计时先按配置和算法合并。另有 18 组五节点精确验证，单独核对最优解命中次数。

## 从完整项目复算

在完整项目根目录运行以下命令。脚本读取 evidence 下的六组存档和 experiments/reference 中的 measurements.zip、summary.csv，无需 GPU 或网络。单独的图表包只含分析材料，原始实验存档在完整项目中。

```powershell
$ErrorActionPreference = 'Stop'
python -B -X utf8 analysis/summarize.py
```

本次使用 NumPy 2.4.3、Matplotlib 3.10.8 和微软雅黑。也可用 Noto Sans CJK SC 或思源黑体。脚本重建图和 CSV。汇总正文、幻灯片及讲稿对应本次存档，换用新数据后应重新核对文字和表格。将 summary.html 按 A4、100% 比例、无边距、打印背景且关闭浏览器页眉页脚，可导出三页 PDF。
