#include "Annealing.h"
#include <random>
using namespace std;

long long capacityExcess(const Graph& g, const Devices& ds, const Assignment& a) {
    vector<long long> used(ds.size());
    for (size_t i = 0; i < a.size(); ++i)
        used[a[i]] += g.nodes()[i].memory;
    long long excess = 0;
    for (size_t d = 0; d < ds.size(); ++d)
        excess += max(0LL, used[d] - ds[d].capacity);
    return excess;
}

void anneal(const Graph& g, const Devices& ds, AnnealingObjective& objective,
            Plan& plan, bool collectAlternatives) {
    SolverStats& stats = plan.stats;
    int n = int(g.nodes().size()), m = int(ds.size());
    stats.seed = 2026;
    stats.steps = m > 1 ? 6000 : 0;
    for (const Op& op : g.nodes()) stats.startTemperature += op.ms / ds[0].speed;
    stats.endTemperature = stats.startTemperature * 0.001;
    mt19937 rng(stats.seed);
    uniform_real_distribution<double> unit(0, 1);
    uniform_int_distribution<int> node(0, n - 1);
    uniform_int_distribution<int> alternate(0, max(0, m - 2));

    Assignment current(n, 0);
    long long excess = capacityExcess(g, ds, current);
    double value = objective.score(current, excess);
    if (excess > 0) ++stats.overCapacity;

    for (int t = 0; t <= stats.steps; ++t) {
        if (t > 0) {
            Assignment next = current;
            int i = node(rng);
            if (rng() % 4 == 0) {
                int j = node(rng);
                swap(next[i], next[j]);
            } else {
                int other = alternate(rng);
                next[i] = other + (other >= current[i]);
            }

            long long nextExcess = capacityExcess(g, ds, next);
            double candidate = objective.score(next, nextExcess);
            if (nextExcess > 0) ++stats.overCapacity;
            double temperature = stats.startTemperature *
                pow(stats.endTemperature / stats.startTemperature, double(t) / stats.steps);
            if (candidate <= value || unit(rng) < exp((value - candidate) / temperature)) {
                current.swap(next);
                value = candidate;
                excess = nextExcess;
            }
        }

        // 当前状态可能变差，历史最佳只保存可行且更好的方案。
        if (excess > 0) continue;
        double tolerance = collectAlternatives ? 1e-10 * stats.startTemperature : 0;
        if (plan.allocation.empty() || value < stats.score - tolerance) {
            if (collectAlternatives && !plan.allocation.empty())
                keepAlternative(stats.shortlist, plan.allocation, stats.score);
            stats.score = value;
            plan.allocation = current;
            stats.trace.push_back({t, value});
        } else if (collectAlternatives && current != plan.allocation) {
            keepAlternative(stats.shortlist, current, value);
        }
    }
    if (plan.allocation.empty()) plan.error = "退火未找到满足容量限制的分配";
}
