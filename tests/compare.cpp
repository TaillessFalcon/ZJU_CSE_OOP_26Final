#include "../src/LatencyScheduler.h"
#include "../src/Qubo.h"
#include "../src/Optimizer.h"
#include <fstream>
#include <iostream>
#include <sstream>
using namespace std;

// 每级在同一个输入上执行长、短两次乘法，再用加法汇合。
static Graph forkJoin(int levels) {
    ostringstream input;
    input << "INPUT x 0\nINPUT y 1\nOP z0 ADD x y 2 250000 4 1\n";
    for (int i = 1; i <= levels; ++i) {
        input << "OP a" << i << " MUL z" << i-1 << " x 8 250000 4 1\n"
              << "OP b" << i << " MUL z" << i-1 << " y 4 250000 4 1\n"
              << "OP z" << i << " ADD a" << i << " b" << i << " 2 250000 4 1\n";
    }
    input << "OUTPUT z" << levels << "\n";
    vector<string> removed;
    return Graph::parse(input.str(), removed);
}

static double median(vector<double> samples) {
    sort(samples.begin(), samples.end());
    return samples[samples.size()/2];
}

static void measure(ostream& out, const Graph& g, const Devices& ds, int repeats) {
    QuboScheduler qubo;
    LatencyScheduler direct;
    Plan q, d;
    vector<double> qTime, dTime;
    for (int i = 0; i < repeats; ++i) {
        // 交替运行顺序，枚举和展示时间都不计入 elapsed。
        if (i % 2 == 0) {
            q = qubo.schedule(g, ds);
            d = direct.schedule(g, ds);
        } else {
            d = direct.schedule(g, ds);
            q = qubo.schedule(g, ds);
        }
        if (!q.error.empty() || !d.error.empty()) throw runtime_error("search failed");
        qTime.push_back(q.stats.elapsed);
        dTime.push_back(d.stats.elapsed);
    }
    Simulator simulator(g, ds);
    Plan greedy = EFTScheduler().schedule(g, ds);
    if (!greedy.error.empty()) throw runtime_error("EFT failed");
    double eft = simulator.replay(greedy.allocation).latency;
    double original = simulator.replay(q.allocation).latency;
    double selected = q.stats.shortlist.at(q.stats.winner).latency;
    double latency = simulator.replay(d.allocation).latency;
    if (latency != d.stats.score || selected > original ||
        (q.stats.feasible && latency < q.stats.fastest))
        throw runtime_error("inconsistent replay");
    out << eft << ',' << original << ',' << selected << ',' << latency << ',';
    if (q.stats.feasible) out << q.stats.fastest;
    out << ',' << median(qTime) << ',' << median(dTime) << '\n';
}

int main() {
    try {
        ifstream input("examples/demo.txt");
        ostringstream text;
        text << input.rdbuf();
        vector<string> removed;
        Graph original = Graph::parse(text.str(), removed);
        Graph base = GraphOptimizer().run(original, removed).back().graph;
        const char* metrics = "eft_ms,qubo_ms,rerank_ms,latency_sa_ms,enumerated_ms,qubo_with_rerank_host_ms,latency_sa_host_ms\n";
        ofstream small("output/annealing-125.csv"), scale("output/annealing-scale.csv");
        if (!small || !scale) throw runtime_error("cannot write output");
        small << "left_ms,right_ms,mb," << metrics;
        for (int left = 2; left <= 10; left += 2)
            for (int right = 2; right <= 10; right += 2)
                for (int mb = 1; mb <= 5; ++mb) {
                    vector<Op> ops = base.nodes();
                    for (Op& op : ops) {
                        if (op.out.name == "left") op.ms = left;
                        if (op.out.name == "right") op.ms = right;
                        op.out.elements = 250000 * mb;
                    }
                    small << left << ',' << right << ',' << mb << ',';
                    measure(small, base.rewritten(ops), {{"A",2,8},{"B",1,3}}, 1);
                }
        scale << "nodes,repeats," << metrics;
        for (int levels : {1, 3, 8, 16, 32, 64}) {
            Graph g = forkJoin(levels);
            int n = int(g.nodes().size());
            scale << n << ",5,";
            measure(scale, g, {{"A",2,n},{"B",1,n}}, 5);
        }
        if (!small.flush() || !scale.flush()) throw runtime_error("CSV write failed");
        cout << "125 configurations and 6 graph sizes completed.\n";
    } catch (const exception& error) {
        cerr << error.what() << '\n';
        return 1;
    }
}
