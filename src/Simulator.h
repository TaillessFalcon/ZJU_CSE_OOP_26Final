#pragma once
#include "Graph.h"

struct Device {
    std::string name;
    double speed;
    int capacity;
    double launch;
    std::map<std::string,double> times,links;
    std::set<std::string> blocked;
    bool live=false,contended=false;
    double transferSetup=0;
    Device(std::string n="",double s=1,int cap=1,double start=0)
        : name(n),speed(s),capacity(cap),launch(start) {}
    bool supports(const Op& op) const { return !blocked.count(op.type); }
    double duration(const Op& op) const {
        auto it=times.find(op.type);
        return launch+(it==times.end() ? op.ms/speed : it->second);
    }
    double bandwidthTo(const Device& dst) const {
        auto it=links.find(dst.name);
        return it==links.end() ? 2.0 : it->second;
    }
    bool custom() const {
        return launch || live || contended || !times.empty() || !blocked.empty() || !links.empty();
    }
};
typedef std::vector<Device> Devices;
typedef std::vector<int> Assignment;
struct Task {
    int device;
    double start, end;
};
struct Transfer {
    int from, to;
    double start, end;
};
typedef std::vector<std::vector<std::pair<double,long long> > > MemoryTrace;
struct Result {
    std::vector<Task> tasks; // 按图的节点下标索引，设备上的执行顺序可能不同
    std::vector<Transfer> transfers;
    std::vector<double> freeAt, load;
    std::vector<int> used;
    MemoryTrace memory; // 每台设备的 (时刻, 在用 MB)，同一时刻的变化合并
    double latency, traffic;
    explicit Result(int devices):freeAt(devices),load(devices),used(devices),latency(0),traffic(0){}
};

void validateDevices(const Devices& devices);
Devices parseHardware(const std::string& text);
bool customized(const Devices& devices);

class Simulator {
private:
    const Graph& graph;
    Devices devices;
    Result state_;
    std::vector<int> order;
    bool insertGaps;
    std::size_t step=0;
    std::vector<std::vector<Task> > calendars; // 各设备上按开始时间排序的已占用区间
    std::map<std::pair<int,int>,double> linkFree;
    std::vector<int> remaining;
    bool livePreview(const Task&,const std::vector<Transfer>&,Result* result) const;
    void reset();
    double firstGap(int device,double ready,double duration) const;
    Task predict(int d, std::vector<Transfer>* log) const;
public:
    // 空顺序沿用原有拓扑顺序。指定顺序必须覆盖所有节点并满足依赖。
    Simulator(const Graph& g,const Devices& d,const std::vector<int>& priority={},bool gaps=false);
    int nextNode() const { return order.empty() ? int(step) : order.at(step); }
    const Result& state() const { return state_; }
    static double bandwidth() { return 2.0; } // MB/ms
    static double delay(const Op& producer) { return producer.out.mb()/bandwidth(); } // 2 MB/ms
    bool fits(int d) const;
    Task preview(int d) const { return predict(d,nullptr); }
    void commit(int d);
    Result replay(const Assignment& allocation);
};
