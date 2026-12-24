# 调度与计算图联合实验

## 从结果开始

打开 [批量实验报告](../experiments/reference/index.html)，先选择「只看 HEFT 更慢」，再切换到「小图精确验证」。下载项目后可离线操作。标有 ms 的排程时延均为仿真值。求解用时由本机计时，单位为 μs。

![批量实验的筛选条件、胜负统计和策略对照](experiments.png)

### 先看五个算子

输入 [heft-gap.txt](../examples/heft-gap.txt)，使用 A、B 两台默认设备。A 的相对算力为 2，B 为 1。每条跨设备依赖传输 1 MB，耗时 0.5 ms。比较 [EFT 与 HEFT 时间线](../output/heft-gap.html#heft)。

| 安排次序 | EFT 先考虑 | HEFT 先考虑 | HEFT 向上优先级 | HEFT 设备 | 开始至结束 / ms |
|---:|---|---|---:|---|---|
| 1 | root | root | 13 | A | 0–2 |
| 2 | short | long | 9.5 | A | 2–7 |
| 3 | long | short | 5 | B | 2.5–6.5 |
| 4 | join | side | 1.875 | B | 0–2.5 |
| 5 | side | join | 1.5 | A | 7–8 |

先算出口 join。它在两台设备上分别需要 1、2 ms，平均耗时为 1.5 ms。long 的平均耗时为 7.5 ms，加上传输估计 0.5 和下游优先级 1.5，得到 9.5。short 同理得到 5。root 后的两条路径可以重叠，所以取较长的一条，得到 3 + 0.5 + 9.5 = 13。

HEFT 先给 long 安排 A，再给 short 安排 B。独立的 side 最后发现 B 上有一个刚好能装下它的空档。安排在第四个，实际在 0 ms 开始。整图从 EFT 的 10 ms 缩短到 8 ms。把输入文件中 long 和 short 的声明互换，EFT 结果随之变化。这个例子的 HEFT 结果保持不变。分数相同时本实现仍按原拓扑下标决定顺序。

### 一次调用里有两次策略选择

在 [GreedyScheduler::schedule](../src/Scheduler.cpp#L61-L84) 中先找到两行。

```cpp
plan.stats.priority = priority->scores(graph, devices);
int selected = selection->choose(sim, candidates);
```

第一行放在循环外，第二行在循环里。前者为整图计算优先级，后者每次只为当前算子选一台设备。两个基类的虚函数各自决定要调用的具体实现。用 [HEFTScheduler 构造函数](../src/Scheduler.h#L98) 检查传入的是哪两个对象。

| 策略 | 实际的任务优先级对象 | 实际的设备选择对象 | 允许插入空档 |
|---|---|---|---|
| Load | DeclarationOrder | MinLoad | 否 |
| EFT | DeclarationOrder | EarliestFinish | 否 |
| LTF-Load | LongestTaskFirst | MinLoad | 否 |
| LTF-EFT | LongestTaskFirst | EarliestFinish | 否 |
| CP-Load | CriticalPathFirst | MinLoad | 否 |
| CP-EFT | CriticalPathFirst | EarliestFinish | 否 |
| EFT-gap | DeclarationOrder | EarliestFinish | 是 |
| HEFT | CriticalPathFirst | EarliestFinish | 是 |

优先级策略和设备策略采用独立接口。调度器持有指向只读策略的 shared_ptr，多个调度器能安全共享同一个无状态对象。基类提供虚析构函数，override 让编译器检查签名。把 HEFT 与 CP-EFT 比较可以单独考察空档插入。把 CP-EFT 与 EFT 比较可以单独考察任务排序。

排序采用就绪队列，只处理所有前驱都已经安排的任务。分数相同时先取原图下标较小者，设备完成时间相同时保留设备表中的第一台。设备分配、任务结果和传输端点都用原节点下标，order 独立记录安排次序。用 `plan.replay(graph, devices)` 同时恢复顺序和插空规则。只用 allocation 回放会丢失这两项信息。

### 图改写为什么可能减速

[联合选择](../src/main.cpp#L83) 对常量折叠、公共子表达式消除和融合各设一个开关，权重依次是 1、2、4。每步在副本上改写，依次核对原始输出名和当前输入下的标量值。程序保留全部八种组合，固定三步相对次序，不搜索步骤排列或单个节点的任意改写。某一步无匹配时，多个开关组合可能得到相同的图。这里只做给定样例的数值校验，不能替代对所有输入的等价性证明。

每种组合使用最低负载、EFT、HEFT 三种策略，选择可行方案中时延最短的一项。相等时保留先遍历的组合及策略，顺序是掩码从 0 到 7，策略按上述次序。没有可行方案时明确报告。QUBO 参照只在基础设备模型、至多 16 个节点且至多 8 台设备的前缀组合运行，独立于最终决策。原始四阶段数据仍可查阅。

| 默认双设备样例 | 节点数 | 最低负载 / ms | EFT / ms | HEFT / ms | QUBO / ms |
|---|---:|---:|---:|---:|---:|
| 原图 | 7 | 10 | 9 | 8.5 | 8.5 |
| 常量折叠 | 6 | 8.5 | 9 | 8.5 | 9 |
| 再消除公共子表达式 | 5 | 12 | 8 | 8 | 10.5 |
| 再融合 | 4 | 11.5 | 7.5 | 7.5 | 10.5 |

[重复计算反例](../output/cse-cost.html#cost) 让两次相同的加法各自产生 16 MB 输出。保留重复计算时，最低负载策略在两台设备上分别执行加法，两条分支于 7 和 8 ms 完成。消除重复计算后，按最低负载会多花 8 ms 传输，整图需要 21 ms。EFT 和 HEFT 都把剩余三个算子放到 A，10 ms 完成。联合选择保留 8 ms 的原图。该例展示了本模型对通信的敏感性。

## 设备、传输和内存模型

使用 [异构配置样例](../examples/heterogeneous.cfg) 和 [动态内存样例](../examples/live.cfg)。数值为教学设定，可按照 [硬件配置解析器](../src/Hardware.cpp) 的格式替换。先声明设备，再写算子与链路规则。

| 配置行 | 含义 |
|---|---|
| `DEVICE CPU 2 8 0.05` | 相对速度 2，容量 8 MB，每次启动 0.05 ms |
| `TIME CPU ADD 1` | ADD 的核耗时直接指定为 1 ms，再加启动时间。未指定类型按算子基准时间除以速度 |
| `BLOCK NPU ADD_RELU` | 禁用指定算子。支持 ADD、MUL、RELU 与融合后的 ADD_RELU，分别声明 |
| `LINK CPU GPU 1.5` | 从 CPU 到 GPU 的有向带宽为 1.5 MB/ms。反向独立设置，缺省 2 MB/ms |
| `CONTENTION on` | 同一有向链路按预约顺序串行，其他链路与计算可以重叠。缺省 off |
| `MEMORY live` | 动态生命周期模式。缺省 static，按设备累加全部预留 |

- 计算优先级时取支持该算子的设备平均耗时，通信采用所有异设备有向链路每 MB 传输时间的均值。实际落位按选中设备、数据量、具体链路排队情况和输入到达时间计算。链路不做多跳路由或空档重排。启动成本计入设备忙碌时间。
- 动态模式按区间统计。生产端从算子开始占用其声明的 memory，直到最后一次本地消费完成或最后一次远程发送结束。尚有未安排的消费者时继续保留。输出保留到整图结束。跨设备每条依赖单独预留接收缓冲，从传输开始到消费结束，按张量 MB 向上取整。输入和常量视作预置，不额外计费。生产端预留和张量传输大小是两个独立的模型参数。
- [事件扫描](../src/Simulator.cpp#L71) 合并同一时刻的释放与分配，按半开区间计算峰值。每次尝试插入任务后重新核对整个已知时间线。若当前安排超容量，尝试其他设备。没有主动延迟、回溯、溢写和重计算，因此贪心失败不能证明不存在可行排程。
- 原 QUBO 和直接时延退火依赖静态容量及基础速度模型。自定义核耗时、禁用类型、非零启动开销、自定义链路、链路竞争或动态内存会使对应实验停用并给出说明。原模型仍可用 `--devices` 运行。
- [边界测试](../tests/resources.cpp) 验证 100 节点串行链可在单设备 2 MB 下运行。双输入接收实例的 9 MB 可行，8 MB 失败。打开同向链路竞争后，该例时延从 9 ms 增至 12 ms。

## 参考与实现范围

1. [Topcuoglu、Hariri 与 Wu，HEFT，2002](https://disco.ethz.ch/courses/fs14/seminar/paper/Jochen/4.pdf#page=5) 给出向上优先级和插入式最早完成规则。这里增加静态或动态容量检查、异构算子支持和稳定的并列规则。
2. [Jia 等，TASO，SOSP 2019](https://www.cs.cmu.edu/~zhihaoj2/papers/sosp19.pdf) 与 [Unger 等，Unity，OSDI 2022](https://www.usenix.org/conference/osdi22/presentation/unger) 启发了按代价比较等价图，并把图改写与调度一起评估。这里搜索手写变换的有限组合，使用项目仿真时延，未实现论文中的自动规则生成、形式证明和分布式搜索。
3. [Sinnen 与 Sousa，考虑竞争的列表调度，2004](https://researchportal.ulisboa.pt/en/publications/list-scheduling-extension-for-contention-awareness-and-evaluation/) 将传输映射到链路资源。这里采用可配置的单跳有向链路和简单预约队列。
4. [OLLA，张量生命周期与内存位置优化](https://arxiv.org/abs/2210.12924) 讨论张量生存期和存储空间。这里按已排任务的使用事件估计峰值，不求解整数规划，不模拟物理地址碎片。

报告中的输入、实验参数、数字和反例均来自本项目。文献提供算法思路，论文中的硬件性能数据未用作本项目的结果。
