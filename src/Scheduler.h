#pragma once
#include "Simulator.h"
#include <utility>

struct SolverStats {
    double score=0, elapsed=0, optimum=0, fastest=0, penalty=0;
    double startTemperature=0, endTemperature=0;
    int candidates=0, feasible=0, bits=0, steps=0;
    unsigned seed=0;
    std::vector<std::pair<int,double> > trace;
};

struct Plan {
    Assignment allocation;
    std::string error;
    SolverStats stats;
};

class Scheduler {
public:
    virtual std::string name() const=0;
    virtual Plan schedule(const Graph&,const Devices&) const=0;
    virtual ~Scheduler() {}
};

class GreedyScheduler:public Scheduler {
protected:
    virtual int selectDevice(const Simulator&,const std::vector<int>& candidates) const=0;
public:
    Plan schedule(const Graph&,const Devices&) const override;
};

class MinLoadScheduler:public GreedyScheduler {
    int selectDevice(const Simulator&,const std::vector<int>&) const override;
public:
    std::string name() const override { return "最低负载"; }
};

class EFTScheduler:public GreedyScheduler {
    int selectDevice(const Simulator&,const std::vector<int>&) const override;
public:
    std::string name() const override { return "EFT"; }
};
