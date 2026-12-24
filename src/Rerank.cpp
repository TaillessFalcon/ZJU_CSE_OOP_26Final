#include "Rerank.h"
using namespace std;

// 原版方案排在首位，时延相同时保留先出现的方案。
size_t chooseFastest(vector<Candidate>& choices, Simulator& simulator) {
    if (choices.empty()) throw invalid_argument("复选至少需要一个可行方案");

    size_t best = 0;
    for (size_t i = 0; i < choices.size(); ++i) {
        Candidate& current = choices[i];
        Result result = simulator.replay(current.allocation);
        current.latency = result.latency;

        if (current.latency < choices[best].latency) {
            best = i;
        }
    }
    return best;
}

// 分数相同时按设备编号序列排序，便于复现实验。
void keepAlternative(vector<Candidate>& alternatives,
                     const Assignment& allocation, double score) {
    const size_t maxAlternatives = 3;
    for (const Candidate& saved : alternatives) {
        if (saved.allocation == allocation) return;
    }

    auto position = alternatives.begin();
    while (position != alternatives.end()) {
        if (score < position->score) break;
        if (score == position->score && allocation < position->allocation) break;
        ++position;
    }
    if (position == alternatives.end() && alternatives.size() == maxAlternatives) return;
    alternatives.insert(position, Candidate{allocation, score, 0});
    if (alternatives.size() > maxAlternatives) alternatives.pop_back();
}
