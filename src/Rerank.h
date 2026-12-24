#pragma once
#include "Simulator.h"

// 一种设备分配，两个不同的评价指标。
struct Candidate {
    Assignment allocation;  // 每个算子放在哪台设备上
    double score;           // 退火时已知的 QUBO 分数
    double latency;         // 回放后才知道的整图时延，单位 ms
};

// 回放所有候选并写回 latency，返回时延最短的候选下标。空列表抛出 std::invalid_argument。
std::size_t chooseFastest(std::vector<Candidate>& choices, Simulator& simulator);

// 按设备分配去重，保留分数最低的三份备选。调用者单独保存原版方案。
void keepAlternative(std::vector<Candidate>& alternatives,
                     const Assignment& allocation, double score);
