#include "../src/Scheduler.h"
#include <cassert>
#include <iostream>
#include <sstream>
using namespace std;

static Graph parse(const string& s) {
    vector<string> removed;
    return Graph::parse(s,removed);
}

template<class F> void reject(F run) {
    bool rejected=false;
    try { run(); } catch (const exception&) { rejected=true; }
    assert(rejected);
}

int main() {
    const Graph g=parse("INPUT X 1\nOP a RELU X 2 1000000 4 1\n"
        "OP b MUL X X 1 1000000 4 1\nOP c ADD a b 2 250000 4 1\nOUTPUT c\n");
    Devices ds=parseHardware("DEVICE A 1 2 0\nDEVICE B 1 9 0\nLINK A B 1\n"
                             "LINK B A 3\nCONTENTION on\nMEMORY live\n");
    const Assignment placement={0,0,1};
    Simulator sim(g,ds);
    Result r=sim.replay(placement);
    assert(r.transfers.size()==2 && r.transfers[0].start==2 && r.transfers[1].start==6);
    assert(r.latency==12 && r.traffic==8 && r.used[0]==2 && r.used[1]==9);
    assert(r.memory[0].back().second==0 && r.memory[1].back().second==1);
    assert(sim.replay(placement).memory==r.memory);
    ds[1].capacity=8;
    reject([&]{Simulator(g,ds).replay(placement);});
    ds[1].capacity=9;
    ds[0].contended=ds[1].contended=false;
    assert(Simulator(g,ds).replay(placement).latency==9);
    reject([&]{Simulator bad(g,ds,{1,0,0},true);});
    reject([&]{Simulator bad(g,ds,{1,2,0},true);});
    reject([&]{Simulator bad(g,ds,{1,0},true);});
    reject([&]{parseHardware("DEVICE A 1 1 0\nLINK A B 2");});
    reject([&]{parseHardware("DEVICE A 1 1 0\nTIME A MUL 5\nBLOCK A MUL");});
    reject([&]{parseHardware("DEVICE A 1 1 0\nDEVICE B 1 1 0\nLINK A B 0");});
    cout<<"PASS link contention, receiver buffers, peak memory, replay and validation\n";

    ostringstream input;
    input<<"INPUT x0 1\n";
    for (int i=1;i<=100;++i) input<<"OP x"<<i<<" RELU x"<<i-1<<" 1 250000 4 1\n";
    input<<"OUTPUT x100\n";
    Graph chain=parse(input.str());
    Devices one={{"A",1,2}};
    assert(!EFTScheduler().schedule(chain,one).error.empty());
    one[0].live=true;
    Plan p=HEFTScheduler().schedule(chain,one);
    Result live=p.replay(chain,one);
    assert(live.used[0]==2 && live.latency==100 && live.memory[0].back().second==1);
    Graph fork=parse("INPUT X 1\nOP a RELU X 1 1 1 1\nOP b ADD a X 1 1 1 1\n"
                     "OP c MUL a X 1 1 1 1\nOUTPUT b\nOUTPUT c");
    assert(!EFTScheduler().schedule(fork,one).error.empty());
    one[0].capacity=3;
    auto fan=EFTScheduler().schedule(fork,one).replay(fork,one);
    assert(fan.used[0]==3 && fan.memory[0].back().second==2);
    cout<<"PASS last consumer, retained outputs and 100-node chain on 2 MB\n";
    Devices mixed=parseHardware("DEVICE CPU 2 8 0.5\nDEVICE GPU 1 8 0\n"
                                "TIME CPU RELU 2\nBLOCK GPU RELU\n");
    Plan chosen=HEFTScheduler().schedule(fork,mixed);
    assert(chosen.allocation[0]==0 && chosen.replay(fork,mixed).tasks[0].end==2.5);
    mixed[0].blocked.insert("ADD");
    mixed[1].blocked.insert("ADD");
    assert(!HEFTScheduler().schedule(fork,mixed).error.empty());
    cout<<"PASS type cost, launch and unsupported operators\n";
}
