#pragma once
#include "Graph.h"

struct Device {
    std::string name;
    double speed;
    int capacity;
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
struct Result {
    std::vector<Task> tasks; // 按图的节点下标索引，设备上的执行顺序可能不同
    std::vector<Transfer> transfers;
    std::vector<double> freeAt, load;
    std::vector<int> used;
    double latency, traffic;
    explicit Result(int devices):freeAt(devices),load(devices),used(devices),latency(0),traffic(0){}
};

void validateDevices(const Devices& devices);

class Simulator {
private:
    const Graph& graph;
    Devices devices;
    Result state_;
    std::vector<int> order;
    bool insertGaps;
    std::size_t step=0;
    std::vector<std::vector<Task> > calendars; // 各设备上按开始时间排序的已占用区间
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
