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

bool Simulator::fits(int d) const {
    return state_.used.at(d)+graph.nodes().at(state_.tasks.size()).memory<=devices.at(d).capacity;
}

Task Simulator::predict(int d, vector<Transfer>* log) const {
    int i=int(state_.tasks.size());
    const Op& op=graph.nodes().at(i);
    double start=state_.freeAt.at(d);
    for (int p:op.parents) {
        const Task& previous=state_.tasks.at(p);
        double arrival=previous.end;
        if (previous.device!=d) {
            arrival+=delay(graph.nodes()[p]);
            if (log) log->push_back(Transfer{p,i,previous.end,arrival});
        }
        start=max(start,arrival);
    }
    return Task{d,start,start+op.ms/devices.at(d).speed};
}

void Simulator::commit(int d) {
    if (!fits(d)) throw runtime_error("静态内存超限");
    size_t first=state_.transfers.size();
    Task task=predict(d,&state_.transfers);
    for (size_t j=first;j<state_.transfers.size();++j)
        state_.traffic+=state_.transfers[j].end-state_.transfers[j].start;
    state_.used[d]+=graph.nodes()[state_.tasks.size()].memory;
    state_.freeAt[d]=task.end;
    state_.load[d]+=task.end-task.start;
    state_.latency=max(state_.latency,task.end);
    state_.tasks.push_back(task);
}

Result Simulator::replay(const Assignment& allocation) {
    if (allocation.size()!=graph.nodes().size()) throw runtime_error("分配表不完整");
    state_=Result(int(devices.size()));
    for (int d:allocation) commit(d);
    return state_;
}
