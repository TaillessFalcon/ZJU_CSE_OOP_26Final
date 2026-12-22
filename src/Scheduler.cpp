#include "Scheduler.h"
using namespace std;

Plan GreedyScheduler::schedule(const Graph& graph,const Devices& devices) const {
    Simulator sim(graph,devices);
    Plan plan;
    for (const Op& op:graph.nodes()) {
        vector<int> candidates;
        for (size_t d=0;d<devices.size();++d)
            if (sim.fits(int(d))) candidates.push_back(int(d));
        if (candidates.empty()) return Plan{{},op.out.name+" 没有足够的剩余内存",SolverStats()};
        int selected=selectDevice(sim,candidates);
        sim.commit(selected);
        plan.allocation.push_back(selected);
    }
    return plan;
}
int MinLoadScheduler::selectDevice(const Simulator& s,const vector<int>& choices) const {
    int best=choices.front();
    for (int d:choices) if (s.state().load[d]<s.state().load[best]) best=d;
    return best;
}
int EFTScheduler::selectDevice(const Simulator& s,const vector<int>& choices) const {
    int best=choices.front();
    for (int d:choices) if (s.preview(d).end<s.preview(best).end) best=d;
    return best;
}
