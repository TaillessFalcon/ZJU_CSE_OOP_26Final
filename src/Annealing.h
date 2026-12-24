#pragma once
#include "Scheduler.h"

// 同一个搜索循环可以使用不同的评分规则。超容量的分配只能作为过渡状态。
class AnnealingObjective {
public:
    virtual ~AnnealingObjective() {}
    virtual double score(const Assignment& allocation, long long excessMB) = 0;
};

long long capacityExcess(const Graph&, const Devices&, const Assignment&);

// 传入非空图和已校验的设备。仅 QUBO 路径需要额外收集复选方案。
void anneal(const Graph&, const Devices&, AnnealingObjective&, Plan&,
            bool collectAlternatives);
