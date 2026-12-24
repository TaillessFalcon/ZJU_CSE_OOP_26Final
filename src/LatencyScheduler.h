#pragma once
#include "Annealing.h"

class LatencyObjective : public AnnealingObjective {
    Simulator simulator;
    double upperBound;
public:
    LatencyObjective(const Graph&, const Devices&);
    // 可行分配直接返回仿真时延。超容量分配只参与搜索，不能成为结果。
    double score(const Assignment& allocation, long long excessMB) override;
};

class LatencyScheduler : public Scheduler {
public:
    std::string name() const override { return "时延退火"; }
    Plan schedule(const Graph&, const Devices&) const override;
};
