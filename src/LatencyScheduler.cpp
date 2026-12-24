#include "LatencyScheduler.h"
#include <chrono>
using namespace std;

double LatencyObjective::score(const Assignment& allocation, long long excessMB) {
    if (excessMB > 0) return upperBound * (1.0 + excessMB);
    return simulator.replay(allocation).latency;
}

LatencyObjective::LatencyObjective(const Graph& g, const Devices& ds)
    : simulator(g, ds), upperBound(0) {
    // 最慢设备串行完成所有计算，再累加每条边的传输，得到可行时延上界。
    double slowest = ds.front().speed;
    for (const Device& device : ds) slowest = min(slowest, device.speed);
    for (const Op& op : g.nodes()) {
        upperBound += op.ms / slowest;
        for (int p : op.parents) upperBound += Simulator::delay(g.nodes()[p]);
    }
}

Plan LatencyScheduler::schedule(const Graph& g, const Devices& ds) const {
    validateDevices(ds);
    Plan plan;
    if (customized(ds)) { plan.error="扩展设备模式停用静态约束退火"; return plan; }
    if (g.nodes().empty()) return plan;
    long long available = 0;
    for (const Device& d : ds) available += d.capacity;
    for (const Op& op : g.nodes()) available -= op.memory;
    if (available < 0) {
        plan.error = "预留总量超过设备总容量";
        return plan;
    }

    auto start = chrono::steady_clock::now();
    LatencyObjective objective(g, ds);
    auto searchStart = chrono::steady_clock::now();
    anneal(g, ds, objective, plan, false);
    auto end = chrono::steady_clock::now();
    plan.stats.searchMs = chrono::duration<double, milli>(end - searchStart).count();
    plan.stats.elapsed = chrono::duration<double, milli>(end - start).count();
    return plan;
}
