#pragma once
#include "Annealing.h"
#include <utility>

class Qubo : public AnnealingObjective {
    const Graph& graph;
    Devices devices;
    struct Coefficient { double cost=0; long long violation=0; };
    std::vector<std::vector<Coefficient> > q;
    std::vector<int> slack,capacity;
    long long offset;
    double baseline;
    static const int maxBits=2048;
    int index(int i,int d) const { return i*int(devices.size())+d; }
    Coefficient& term(int i,int j);
    void constraint(const std::vector<std::pair<int,int> >& terms,int target);
public:
    double penalty;
    Qubo(const Graph&,const Devices&);
    double scale() const { return baseline; }
    int size() const { return int(q.size()); }
    std::vector<int> encode(const Assignment&) const;
    double energy(const std::vector<int>& bits) const;
    double score(const Assignment& allocation, long long) override {
        return energy(encode(allocation));
    }
    double objective(const Result& result) const;
};

class QuboScheduler:public Scheduler {
    static void enumerate(const Graph&,const Devices&,const Qubo&,SolverStats&);
public:
    std::string name() const override { return "QUBO"; }
    Plan schedule(const Graph&,const Devices&) const override;
};
