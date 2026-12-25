#include "Simulator.h"
using namespace std;

bool customized(const Devices& devices) {
    for (const Device& d:devices) if (d.custom()) return true;
    return false;
}

void validateDevices(const Devices& devices) {
    if (devices.empty()) throw invalid_argument("至少需要一台设备");
    set<string> names;
    for (const Device& d:devices) {
        if (d.name.empty() || d.name.size()>24 ||
            d.name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_")!=string::npos ||
            !names.insert(d.name).second || !isfinite(d.speed) || d.speed<=0 ||
            d.capacity<=0 || d.capacity>1000000 || !isfinite(d.launch) || d.launch<0 ||
            d.live!=devices.front().live || d.contended!=devices.front().contended)
            throw invalid_argument("设备名称、相对算力或容量无效");
        for (const auto& entry:d.times)
            if (!isfinite(entry.second) || entry.second<=0 || d.blocked.count(entry.first))
                throw invalid_argument("算子耗时或支持设置无效");
        for (const auto& link:d.links)
            if (!isfinite(link.second) || link.second<=0 || link.first==d.name)
                throw invalid_argument("链路配置无效");
    }
}

Simulator::Simulator(const Graph& g,const Devices& d,const vector<int>& priority,bool gaps)
    : graph(g),devices(d),state_(int(d.size())),order(priority),insertGaps(gaps) {
    validateDevices(d);
    if (d.front().live) {
        remaining.resize(g.nodes().size());
        for (const Op& op:g.nodes()) for (int p:op.parents) ++remaining[p];
    }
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
    linkFree.clear();
    if (!order.empty()) {
        state_.tasks.resize(order.size());
        calendars.assign(devices.size(),{});
    }
}

bool Simulator::fits(int d) const {
    const Op& op=graph.nodes().at(nextNode());
    if (!devices.at(d).supports(op)) return false;
    if (!devices[d].live) return state_.used[d]+op.memory<=devices[d].capacity;
    vector<Transfer> transfers;
    Task candidate=predict(d,&transfers);
    return livePreview(candidate,transfers,nullptr);
}

// 插入可能改变较早的峰值。用新旧任务的完整区间重算，预览不修改已提交状态。
bool Simulator::livePreview(const Task& candidate,const vector<Transfer>& pending,Result* result) const {
    const auto& ops=graph.nodes();
    const int next=nextNode();
    vector<int> left=remaining;
    vector<double> until(ops.size());
    vector<map<double,long long> > events(devices.size());
    auto task=[&](int i)->const Task& { return i==next ? candidate : state_.tasks.at(i); };
    auto node=[&](size_t k){ return order.empty() ? int(k) : order[k]; };
    for (size_t k=0;k<=step;++k) {
        int i=node(k);
        const Task& t=task(i);
        events[t.device][t.start]+=ops[i].memory;
        until[i]=t.end;
        for (int p:ops[i].parents) {
            --left[p];
            if (task(p).device==t.device) until[p]=max(until[p],t.end);
        }
    }
    // 发送方保留到传输结束。接收方从传输开始到消费结束单独占用缓冲。
    auto receive=[&](const Transfer& tr) {
        until[tr.from]=max(until[tr.from],tr.end);
        const Task& consumer=task(tr.to);
        long long mb=static_cast<long long>(ceil(ops[tr.from].out.mb()));
        events[consumer.device][tr.start]+=mb;
        events[consumer.device][consumer.end]-=mb;
    };
    for (const Transfer& t:state_.transfers) receive(t);
    for (const Transfer& t:pending) receive(t);
    for (size_t k=0;k<=step;++k) {
        int i=node(k);
        if (!left[i] && !graph.isOutput(ops[i].out.name))
            events[task(i).device][until[i]]-=ops[i].memory;
    }
    vector<int> peaks(devices.size());
    MemoryTrace trace(devices.size());
    for (size_t d=0;d<devices.size();++d) {
        long long used=0;
        for (const auto& change:events[d]) {
            used+=change.second;
            if (used>devices[d].capacity) return false;
            peaks[d]=max(peaks[d],int(used));
            if (result) trace[d].push_back({change.first,used});
        }
    }
    if (result) {
        result->used.swap(peaks);
        result->memory.swap(trace);
    }
    return true;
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
    double duration=devices.at(d).duration(op);
    if (!devices[d].supports(op)) throw invalid_argument("设备不支持该算子");
    map<int,double> pending;
    for (int p:op.parents) {
        const Task& previous=state_.tasks.at(p);
        double arrival=previous.end;
        if (previous.device!=d) {
            int src=previous.device;
            double start=arrival;
            if (devices[d].contended) {
                auto link=linkFree.find({src,d});
                if (link!=linkFree.end()) start=max(start,link->second);
                start=max(start,pending[src]);
            }
            arrival=start+devices[src].transferSetup+graph.nodes()[p].out.mb()/devices[src].bandwidthTo(devices[d]);
            if (devices[d].contended) pending[src]=arrival;
            if (log) log->push_back(Transfer{p,i,start,arrival});
        }
        ready=max(ready,arrival);
    }
    double start=insertGaps ? firstGap(d,ready,duration) : max(ready,state_.freeAt[d]);
    return Task{d,start,start+duration};
}

void Simulator::commit(int d) {
    if (!devices.at(d).live && !fits(d)) throw runtime_error("设备不支持该算子或静态内存超限");
    size_t first=state_.transfers.size();
    Task task;
    if (devices[d].live) {
        vector<Transfer> pending;
        task=predict(d,&pending);
        if (!livePreview(task,pending,&state_)) throw runtime_error("动态内存超限");
        state_.transfers.insert(state_.transfers.end(),pending.begin(),pending.end());
    } else task=predict(d,&state_.transfers);
    for (size_t j=first;j<state_.transfers.size();++j) {
        const Transfer& t=state_.transfers[j];
        if (devices[d].contended) linkFree[{state_.tasks[t.from].device,d}]=t.end;
        state_.traffic+=state_.transfers[j].end-state_.transfers[j].start;
    }
    int i=nextNode();
    if (!devices[d].live) state_.used[d]+=graph.nodes()[i].memory;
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
