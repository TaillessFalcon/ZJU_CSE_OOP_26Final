#include "Scheduler.h"
#include <queue>
#include <numeric>
using namespace std;

vector<double> LongestTaskFirst::scores(const Graph& graph,const Devices& devices) const {
    vector<double> cost;
    for (const Op& op:graph.nodes()) {
        double sum=0;
        int count=0;
        for (const Device& d:devices) if (d.supports(op)) {
            sum+=d.duration(op);
            ++count;
        }
        cost.push_back(count ? sum/count : 0);
    }
    return cost;
}

vector<double> CriticalPathFirst::scores(const Graph& graph,const Devices& devices) const {
    const vector<Op>& ops=graph.nodes();
    const vector<double> cost=LongestTaskFirst().scores(graph,devices);
    vector<double> rank(ops.size());
    double perMB=0,setup=0;
    for (const Device& a:devices) for (const Device& b:devices)
        if (a.name!=b.name) {
            perMB+=1/a.bandwidthTo(b);
            setup+=a.transferSetup;
        }
    if (devices.size()>1) perMB/=double(devices.size())*(devices.size()-1);
    // 逆拓扑传播。每个父节点只记录最长的后续路径。
    for (int i=int(ops.size())-1;i>=0;--i) {
        rank[i]+=cost[i];
        for (int p:ops[i].parents) {
            double delay=ops[p].out.mb()*perMB;
            if (devices.size()>1) delay+=setup/(devices.size()*(devices.size()-1));
            rank[p]=max(rank[p],delay+rank[i]);
        }
    }
    return rank;
}

// 仅在所有前驱已安排的节点中选最高分。同分时原拓扑下标较小者优先。
static vector<int> readyOrder(const Graph& graph,const vector<double>& score) {
    const auto& ops=graph.nodes();
    if (ops.size()!=score.size()) throw invalid_argument("优先级数量不匹配");
    vector<vector<int> > children(ops.size());
    vector<int> pending(ops.size()),order;
    priority_queue<pair<double,int> > ready;
    for (int i=0;i<int(ops.size());++i) {
        for (int p:ops[i].parents) children[p].push_back(i);
        pending[i]=int(ops[i].parents.size());
        if (!pending[i]) ready.push({score[i],-i});
    }
    while (!ready.empty()) {
        int i=-ready.top().second;
        ready.pop();
        order.push_back(i);
        for (int child:children[i])
            if (--pending[child]==0) ready.push({score[child],-child});
    }
    return order;
}

Plan GreedyScheduler::schedule(const Graph& graph,const Devices& devices) const {
    validateDevices(devices);
    Plan plan;
    plan.stats.priority=priority->scores(graph,devices);
    if (!plan.stats.priority.empty()) plan.order=readyOrder(graph,plan.stats.priority);
    plan.insertGaps=insertGaps;
    Simulator sim(graph,devices,plan.order,insertGaps);
    plan.allocation.resize(graph.nodes().size());
    for (size_t step=0;step<graph.nodes().size();++step) {
        int i=sim.nextNode();
        vector<int> candidates;
        for (size_t d=0;d<devices.size();++d)
            if (sim.fits(int(d))) candidates.push_back(int(d));
        if (candidates.empty()) {
            plan.error=graph.nodes()[i].out.name+" 当前排程无可用设备（容量或算子支持）";
            plan.allocation.clear();
            return plan;
        }
        int selected=selection->choose(sim,candidates);
        sim.commit(selected);
        plan.allocation[i]=selected;
    }
    return plan;
}
int MinLoad::choose(const Simulator& s,const vector<int>& choices) const {
    int best=choices.front();
    for (int d:choices) if (s.state().load[d]<s.state().load[best]) best=d;
    return best;
}
int EarliestFinish::choose(const Simulator& s,const vector<int>& choices) const {
    int best=choices.front();
    double finish=s.preview(best).end;
    for (size_t i=1;i<choices.size();++i) {
        double end=s.preview(choices[i]).end;
        if (end<finish) {
            finish=end;
            best=choices[i];
        }
    }
    return best;
}
