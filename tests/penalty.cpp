#include "../src/Qubo.h"
#include <cassert>
#include <iostream>
using namespace std;

int main() {
    vector<string> removed;
    Graph graph=Graph::parse(
        "INPUT x 1\n"
        "OP a ADD x x 2 250000 4 1\n"
        "OP b MUL a x 4 250000 4 1\n"
        "OUTPUT b\n", removed);
    Devices devices={{"A",2,8},{"B",1,1}};
    Qubo model(graph,devices);
    Assignment valid={0,1};
    vector<int> x=model.encode(valid);
    const double expected=(1.0+16.0)/3.0+0.5;
    assert(fabs(model.energy(x)-expected)<1e-9);
    vector<int> missing=x,duplicate=x;
    missing[0]=0;
    duplicate[1]=1;
    assert(model.energy(missing)>=model.penalty-1e-9);
    assert(model.energy(duplicate)>=model.penalty-1e-9);
    assert(model.energy(model.encode({1,1}))>=model.penalty-1e-9);
    bool rejected=false;
    try { Simulator(graph,devices).replay({1,1}); }
    catch (const runtime_error&) { rejected=true; }
    assert(rejected);
    cout << "PASS valid, missing, duplicate, overflow and replay checks\n";
}
