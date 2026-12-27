#pragma once
#include "Rerank.h"
#include <utility>
#include <memory>

struct SolverStats {
    double score=0, elapsed=0, optimum=0, fastest=0, penalty=0;
    double startTemperature=0, endTemperature=0;
    int candidates=0, feasible=0, bits=0, steps=0;
    int overCapacity=0; // 初始分配和提案中超出静态容量的次数
    double searchMs=0;  // 不含建模、复选、枚举及展示的搜索用时
    unsigned seed=0;
    std::vector<std::pair<int,double> > trace;
    std::vector<Candidate> shortlist; // 最终按原方案、备选方案的顺序保存
    std::size_t winner = 0;
    std::vector<double> priority; // 按原节点下标索引
};

struct Plan {
    Assignment allocation; // allocation[i] 始终表示原图第 i 个算子的设备
    std::string error;
    SolverStats stats;
    std::vector<int> order;
    bool insertGaps=false;

    Result replay(const Graph& graph,const Devices& devices) const {
        if (!error.empty()) throw std::runtime_error(error);
        return Simulator(graph,devices,order,insertGaps).replay(allocation);
    }
};

class Scheduler {
public:
    virtual std::string name() const=0;
    virtual Plan schedule(const Graph&,const Devices&) const=0;
    virtual ~Scheduler() {}
};

class TaskPriorityPolicy {
public:
    virtual ~TaskPriorityPolicy() = default;
    // 分数越高越先安排。空数组表示沿用图的拓扑顺序。
    virtual std::vector<double> scores(const Graph&,const Devices&) const=0;
};

class DeclarationOrder : public TaskPriorityPolicy {
public:
    std::vector<double> scores(const Graph&,const Devices&) const override { return {}; }
};
class LongestTaskFirst : public TaskPriorityPolicy {
public:
    std::vector<double> scores(const Graph&,const Devices&) const override;
};
class CriticalPathFirst : public TaskPriorityPolicy {
public:
    std::vector<double> scores(const Graph&,const Devices&) const override;
};

class DeviceSelectionPolicy {
public:
    virtual ~DeviceSelectionPolicy() = default;
    virtual int choose(const Simulator&,const std::vector<int>& candidates) const=0;
};
class MinLoad : public DeviceSelectionPolicy {
public:
    int choose(const Simulator&,const std::vector<int>&) const override;
};
class EarliestFinish : public DeviceSelectionPolicy {
public:
    int choose(const Simulator&,const std::vector<int>&) const override;
};

class GreedyScheduler : public Scheduler {
    std::string label;
    std::shared_ptr<const TaskPriorityPolicy> priority;
    std::shared_ptr<const DeviceSelectionPolicy> selection;
    bool insertGaps;
public:
    GreedyScheduler(std::string name,std::shared_ptr<const TaskPriorityPolicy> p,
                    std::shared_ptr<const DeviceSelectionPolicy> s,bool gaps=false)
        : label(std::move(name)),priority(std::move(p)),selection(std::move(s)),insertGaps(gaps) {
        if (!priority || !selection) throw std::invalid_argument("缺少调度策略");
    }
    std::string name() const override { return label; }
    Plan schedule(const Graph&,const Devices&) const override;
};

class MinLoadScheduler : public GreedyScheduler {
public:
    MinLoadScheduler() : GreedyScheduler("最低负载",std::make_shared<DeclarationOrder>(),
                                         std::make_shared<MinLoad>()) {}
};
class EFTScheduler : public GreedyScheduler {
public:
    EFTScheduler() : GreedyScheduler("EFT",std::make_shared<DeclarationOrder>(),
                                     std::make_shared<EarliestFinish>()) {}
};
class HEFTScheduler : public GreedyScheduler {
public:
    HEFTScheduler() : GreedyScheduler("HEFT",std::make_shared<CriticalPathFirst>(),
                                      std::make_shared<EarliestFinish>(),true) {}
};
