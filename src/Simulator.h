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
    std::vector<Task> tasks;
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
    Task predict(int d, std::vector<Transfer>* log) const;
public:
    Simulator(const Graph& g,const Devices& d):graph(g),devices(d),state_(int(d.size())) { validateDevices(d); }
    const Result& state() const { return state_; }
    static double bandwidth() { return 2.0; } // MB/ms
    static double delay(const Op& producer) { return producer.out.mb()/bandwidth(); } // 2 MB/ms
    bool fits(int d) const;
    Task preview(int d) const { return predict(d,nullptr); }
    void commit(int d);
    Result replay(const Assignment& allocation);
};
