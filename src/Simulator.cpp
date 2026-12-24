#include "Simulator.h"
using namespace std;

void validateDevices(const Devices& devices) {
    if (devices.empty()) throw invalid_argument("至少需要一台设备");
    set<string> names;
    for (const Device& d:devices) {
        if (d.name.empty() || d.name.size()>24 ||
            d.name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_")!=string::npos ||
            !names.insert(d.name).second || !isfinite(d.speed) || d.speed<=0 ||
            d.capacity<=0 || d.capacity>1000000)
            throw invalid_argument("设备名称、相对算力或容量无效");
    }
}

Simulator::Simulator(const Graph& g,const Devices& d,const vector<int>& priority,bool gaps)
    : graph(g),devices(d),state_(int(d.size())),order(priority),insertGaps(gaps) {
    validateDevices(d);
    if (insertGaps && order.empty()) {
        for (int i=0;i<int(g.nodes().size());++i) order.push_back(i);
    }
    if (order.empty()) return;
    if (order.size()!=g.nodes().size()) throw invalid_argument("任务顺序不完整");
    vector<bool> seen(order.size());
    for (int i:order) {
        if (i<0 || size_t(i)>=order.size() || seen[i])
            throw invalid_argument("任务下标越界或重复");
        for (int p:g.nodes()[i].parents)
            if (!seen[p]) throw invalid_argument("任务顺序违反依赖");
        seen[i]=true;
    }
    reset();
}

void Simulator::reset() {
    state_=Result(int(devices.size()));
    step=0;
    if (!order.empty()) {
        state_.tasks.resize(order.size());
        calendars.assign(devices.size(),{});
    }
}

bool Simulator::fits(int d) const {
    return state_.used.at(d)+graph.nodes().at(nextNode()).memory<=devices.at(d).capacity;
}

double Simulator::firstGap(int device,double ready,double duration) const {
    if (ready>=state_.freeAt[device]) return ready;
    for (const Task& busy:calendars[device]) {
        if (ready+duration<=busy.start) break;
        ready=max(ready,busy.end);
    }
    return ready;
}

Task Simulator::predict(int d, vector<Transfer>* log) const {
    int i=nextNode();
    const Op& op=graph.nodes().at(i);
    double ready=0;
    double duration=op.ms/devices.at(d).speed;
    for (int p:op.parents) {
        const Task& previous=state_.tasks.at(p);
        double arrival=previous.end;
        if (previous.device!=d) {
            arrival+=delay(graph.nodes()[p]);
            if (log) log->push_back(Transfer{p,i,previous.end,arrival});
        }
        ready=max(ready,arrival);
    }
    double start=insertGaps ? firstGap(d,ready,duration) : max(ready,state_.freeAt[d]);
    return Task{d,start,start+duration};
}

void Simulator::commit(int d) {
    if (!fits(d)) throw runtime_error("静态内存超限");
    size_t first=state_.transfers.size();
    Task task=predict(d,&state_.transfers);
    for (size_t j=first;j<state_.transfers.size();++j)
        state_.traffic+=state_.transfers[j].end-state_.transfers[j].start;
    int i=nextNode();
    state_.used[d]+=graph.nodes()[i].memory;
    state_.freeAt[d]=max(state_.freeAt[d],task.end);
    state_.load[d]+=task.end-task.start;
    state_.latency=max(state_.latency,task.end);
    if (order.empty()) {
        state_.tasks.push_back(task);
    } else {
        state_.tasks[i]=task;
        vector<Task>& busy=calendars[d];
        auto slot=lower_bound(busy.begin(),busy.end(),task.start,
            [](const Task& t,double start){ return t.start<start; });
        busy.insert(slot,task);
    }
    ++step;
}

Result Simulator::replay(const Assignment& allocation) {
    if (allocation.size()!=graph.nodes().size()) throw runtime_error("分配表不完整");
    if (step) reset();
    while (step<allocation.size()) commit(allocation[nextNode()]);
    return state_;
}
