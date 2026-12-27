# 面向算力调度的计算图构建与优化

**评审快速导览**　[设计文档 PDF](设计文档.pdf)（第 6 页为 C++ 核心类图）<br>
课堂展示　[五页汇报与讲稿](课堂汇报.pptx)<br>
离线报告　[ResNet-18 真机对照](evidence/resnet18_224/report.html) · [七节点仿真](output/report.html)

## 真机版快速入口

查阅 [三页实验汇总](analysis/实验数据汇总.pdf) 可对照 ResNet-18 的 20 组时延、传输开销和跨模型结果。[论文插图与数据表](analysis/README.md) 提供四幅图、六份 CSV 和复算步骤。

打开 [ResNet-18 离线仪表盘](evidence/resnet18_224/report.html) 查看 16 组调度对照和 4 组基准。选择任意一行，比较预测和真机时间线。也可以查看 [Fire](evidence/fire_56/report.html)、[双分支](evidence/branch_56/report.html)、[宽分支](evidence/wide_56/report.html)、[深分支](evidence/deep_56/report.html) 和 [额外残差图](evidence/residual_56/report.html)。下载后用浏览器打开，GitHub 的源码预览不执行网页脚本。

架构和测量方法详见 [真机版设计与结果](docs/runtime.md)。双击 Scheduler.exe 可演示七节点 TXT 项目。C++11 核心已在 Windows 重新构建，使用随仓库提供的 nlohmann/json 3.11.2（[MIT](vendor/LICENSE.nlohmann-json)）。

### 离线重排与复核

在项目根目录使用 PowerShell 7。以下命令复制存档到独立目录并重算，原始测量保留在 evidence。报告校验排程与实测是否对应，改动图或硬件后应重新实测。

    $ErrorActionPreference = 'Stop'
    $run = Join-Path 'runs' ('verify-' + [guid]::NewGuid())
    New-Item -ItemType Directory -Path $run -Force | Out-Null
    Copy-Item -Path evidence/resnet18_224/*.json -Destination $run
    ./Scheduler.exe plan --graph "$run/graph.json" --profile "$run/profile.json" --out $run
    if ($LASTEXITCODE) { throw '排程失败' }
    ./Scheduler.exe report --run $run

### 重新测量

Python 使用已配对的 torch 2.11.0+cu130 和 torchvision 0.26.0+cu130。完整测量需要 CUDA 和已缓存的 resnet18-f37072fd.pth，程序不联网下载权重。Fire、双分支及残差样例使用固定种子初始化。可在 CPU 环境先用第一条命令验证。默认写入 runs 下的模型目录，重复命令覆盖同名运行，保留多轮数据请指定不同的 --out。

    python -B runtime/run.py --models fire --cpu-only --out runs/cpu
    python -B runtime/run.py --models fire branch wide deep residual resnet18 --out runs/new
    python -B tests/runtime_test.py -v

--prepare 仅导出图及校准表。--reuse 读取同一输出目录下已有的校准表再排程、实测。默认 batch 为 1，4 个 CPU 线程，预热 10 次，交错测量 30 轮。--size 传入正方形输入边长。扩展模型可在 runtime/models.py 的 model_for 增加构造函数及输入通道数，或直接调用 capture(model, x, label)。C++ 按算子与依赖结构导入。

## 实验入口

以下为基础仿真与协作者的实验存档。

| 想观察的问题 | 报告与说明 |
|---|---|
| 改变任务顺序如何影响时间线 | [五算子空档插入](output/heft-gap.html#heft) |
| 减少算子为什么可能更慢 | [公共子表达式反例](output/cse-cost.html#cost) |
| 异构设备何时释放内存 | [内存与有向链路](output/hardware.html#memory) |
| HEFT 在什么条件下更快或更慢 | [交互实验报告](experiments/reference/index.html) · [原始数据与输入](experiments/reference/measurements.zip) |
| 如何读代码和复现实验 | [设计、模型边界与论文引用](docs/methods.md) · [指标与数据核验](experiments/README.md) |

## Windows 快速演示

在支持 JavaScript 的浏览器中打开 `output/report.html` 即可离线查看默认实验。双击 `Scheduler.exe` 会读取 `examples/demo.txt`，输出四组实验，生成并打开报告。

先比较「HEFT 调度」中的两条时间线，再点「联合选择」中的时延查看每个候选的排程。「QUBO 验证」保留固定拓扑顺序的枚举参照。「内存与链路」可按策略切换曲线。

## PowerShell 7 命令

编译后在项目根目录执行以下命令。命令行指定文件时不自动打开浏览器。成功运行会更新 output/report.html，并在 output/run-UTC时间戳-进程号 下独立保存 graph.txt、hardware.cfg、result.json 和 report.html。重放时把该目录中的设备文件传给 --hardware，再指定保存的图文件。

    .\Scheduler.exe --no-open
    .\Scheduler.exe .\examples\complex.txt
    .\Scheduler.exe .\examples\rerank-miss.txt
    .\Scheduler.exe .\examples\heft-gap.txt
    .\Scheduler.exe .\examples\cse-cost.txt
    .\Scheduler.exe --hardware .\examples\heterogeneous.cfg .\examples\demo.txt
    .\Scheduler.exe --hardware .\examples\live.cfg .\examples\demo.txt
    .\Scheduler.exe "D:\实验 输入\graph.txt"

## 更换设备

基础模式使用 --devices。扩展模式使用 --hardware，支持算子类型耗时、启动成本、算子限制、定向带宽、链路竞争与动态释放。两种参数互斥。启用扩展特性后，依赖基础静态模型的 QUBO 和时延退火会标明停用。

    .\Scheduler.exe --devices 'Core:2:8,Aux:1:3,Fast:4:5' .\examples\demo.txt
    .\Scheduler.exe --devices 'Solo:3:10'

逗号分隔的每一项依次填写名称、相对算力和容量（MB），字段间用半角冒号。设备名使用 1 到 24 个英文字母、数字或下划线，名称不能重复。相对算力范围为 0.000001 到 1000000，容量为 1 到 1000000 的整数。首台设备提供单机基准，全部设备提供对照。仅给一台设备时只运行原图和优化图两组。未指定时沿用课堂示例 A 和 B。

模拟退火直接改派整项任务，或交换两项任务。与单独翻转一个分配位相比，这样始终满足唯一分配，避免因漏分配或多分配产生额外惩罚。每步重算剩余容量，搜索过程允许暂时超容量。温度从首台设备的理论串行时延降到其千分之一。对未找到可行解的情况，保留错误提示和单独的枚举验证结果。

m 台设备、n 个算子共有 m 的 n 次方种分配。超过 65536 种时跳过枚举，仍可运行退火。稠密 Q 矩阵最多支持 2048 位，含剩余容量辅助位。超过限制时 QUBO 一栏提示原因，贪心策略和时延退火照常运行。退火结果不保证达到全局最优。

## QUBO 候选复选

多设备调度时，程序保留原 QUBO 方案，另从同一次退火访问过的可行分配中按模型分数保留至多三份不同的备选。[复选函数](src/Rerank.cpp)依次回放这些分配，选出仿真时延最短的一份。时延相同时保留靠前的方案，原方案排在首位。枚举只在复选结束后验证结果。

在报告的「QUBO 验证」中可对照候选分数和时间线。默认优化图上，原方案把两次乘法都放在 A，整图耗时 10.5 ms。复选方案把较短的乘法交给 B 并行计算，整图耗时 7.5 ms。复选增加了搜索和回放开销，候选之外仍可能有更快的分配。

## 时延退火对照

报告的「退火对照」可对齐两种排程的时间线。多设备时，两种评分方式共用[退火循环](src/Annealing.cpp)，使用相同的初始分配、种子 2026 和降温规则。初始评分一次，再尝试 6000 次改派或交换。评分结果会改变接受决定，因此两次搜索可能访问不同的分配。

- QUBO 按矩阵能量搜索，最后按仿真时延复选。
- [时延退火](src/LatencyScheduler.cpp)对每份可行分配直接回放，按整图完成时间评分。超容量的候选按超出量加罚，可作为搜索的中间状态，不能成为最终答案。

用 `examples/rerank-miss.txt` 观察有限候选的影响。本机测试中，优化图的复选时延为 7.5 ms，时延退火与枚举均为 6.5 ms。候选截断处有多份理论同分的分配，浮点舍入可能改变入选顺序。

## 从源码编译

使用带 Windows 头文件及标准库的 64 位 MinGW-w64 g++，本包按 C++11 编写。使用前先关闭正在运行的 Scheduler.exe。编译时需要 PowerShell 7 和编译器，演示时均无需安装。

    .\build.ps1
    .\build.ps1 -Compiler 'D:\mingw64\bin\g++.exe'
    .\tests\check.ps1

上面前两条任选一条。第一条从 PATH 查找，第二条请使用本机编译器实际路径。测试脚本在临时目录创建独立副本并打印其位置，保留当前报告。若旧版 MinGW 无法处理中文编译路径，可先复制到英文路径编译。运行程序本身支持中文路径。

## 单独验证 QUBO 约束

可选测试需要将 g++ 加到 PATH。在项目目录运行下面两条命令，检查正确分配的能量以及漏分配、重复分配、容量超限和仿真器拒绝非法排程的情况。

    g++ -std=c++11 -static tests/penalty.cpp src/Annealing.cpp src/Qubo.cpp src/Rerank.cpp src/Simulator.cpp src/Graph.cpp -o penalty.exe
    .\penalty.exe

## 资源模型与批量实验

    g++ -std=c++11 -O2 -static tests/resources.cpp src/Graph.cpp src/Simulator.cpp src/Scheduler.cpp src/Hardware.cpp -o resources.exe
    .\resources.exe
    python experiments/run.py --verify experiments/reference
    python experiments/run.py

前两条验证链路竞争、内存峰值、输出保留与算子支持。后两条分别校验已提交的数据和重新运行整套实验，需要 Python 3.9 或以上版本。全量复跑使用新的输出目录，保留原始数据。

## 复现实验

在项目根目录运行 `.\tests\compare.ps1`。脚本编译并运行实验程序，生成以下 CSV，保留现有网页报告。

- `output/annealing-125.csv` 固定默认优化图，两次乘法的基准耗时各取 2、4、6、8、10 ms，张量大小统一取 1 至 5 MB。
- `output/annealing-scale.csv` 串接多级分支与汇合，覆盖 4 至 193 个节点的六种规模。每台设备均能容纳全部节点。每种规模重复五次，报告本机求解用时的中位数。

时延和求解用时的单位均为 ms。列名含 `host` 的两列表示本机求解耗时，包含建模、搜索和适用的复选，排除枚举和报告输出。其余时延列表示模拟设备完成整张图所需的时间。`enumerated_ms` 留空表示超过枚举预算。

## 自定义图

使用 UTF-8 文本，每行一条声明，# 后是注释。名称为 1 到 40 个英文字母、数字或下划线，区分大小写，允许前向引用。至少声明一个 OUTPUT，可声明多个。

    INPUT X 2
    CONST K 4
    OP y MUL X K 8 250000 4 1
    OP z RELU y 2 250000 4 1
    OUTPUT z

INPUT 和 CONST 后跟名称和有限数值。OP 后依次是输出名、类型、输入名、基准耗时（ms）、输出元素数、每元素字节数、静态预留（MB）。ADD 和 MUL 各需两个输入，RELU 需要一个。后三项是正整数，基准耗时为正数。最大基准耗时为 1000000 ms，每元素最多 1024 字节，预留最多 1000000 MB。张量大小用于通信，标量用于校验，不分配相应大小的真实张量。

默认设备 A 的相对速度为 2、容量为 8 MB，B 的相对速度为 1、容量为 3 MB，传输带宽为 2 MB/ms。同一设备串行，跨设备可并行。输入和常量预置在所有设备。图中每个活动算子至少预留 1 MB，默认双设备最多容纳 11 个活动算子。无法分配时报告会说明原因。此模型用于课堂仿真，运行时延与真实 CPU、GPU 耗时无关。

## 文件

- src 存放完整源码。Dashboard.inc 是编译进程序的离线页面模板。
- examples 包含七节点主例、多输出和前向引用示例。
- output/report.html 是上次成功运行生成的独立网页。
- 设计文档.pdf 解释数据结构、算法、验证方法和结果。设计文档.html 可在浏览器查看或用文本编辑器修改。
- 课堂汇报.pptx 共五页，带讲者备注。
