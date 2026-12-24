#include "Qubo.h"
#include <random>
#include <chrono>
#include <limits>
using namespace std;

Qubo::Coefficient& Qubo::term(int i,int j) {
    return q[min(i,j)][max(i,j)];
}

// 把 (Σ a_i x_i - target)² 展开为整数系数。求能量时再统一乘惩罚权重，
// 避免大容量下正负惩罚项抵消时丢失小数部分的计算/通信成本。
void Qubo::constraint(const vector<pair<int,int> >& terms,int target) {
    offset+=1LL*target*target;
    for (size_t i=0;i<terms.size();++i) {
        long long a=terms[i].second;
        term(terms[i].first,terms[i].first).violation+=a*(a-2LL*target);
        for (size_t j=0;j<i;++j)
            term(terms[i].first,terms[j].first).violation+=2*a*terms[j].second;
    }
}

Qubo::Qubo(const Graph& g,const Devices& ds):graph(g),devices(ds),offset(0),baseline(0) {
    validateDevices(ds);
    if (g.nodes().size()>size_t(maxBits)/ds.size() || ds.size()>size_t(maxBits))
        throw length_error("超出稠密 Q 矩阵的规模限制");
    int n=int(g.nodes().size()),m=int(ds.size()),bits=n*m;
    int total=0;
    for (const Op& op:g.nodes()) total+=op.memory;
    double upper=0;
    for (const Op& op:g.nodes()) {
        baseline+=op.ms/ds[0].speed;
        for (int p:op.parents) upper+=Simulator::delay(g.nodes()[p]);
    }
    for (const Device& d:ds) {
        double load=baseline*ds[0].speed/d.speed;
        if (n) upper+=load*load/baseline;
        slack.push_back(bits);
        // 超出全图需求的容量不影响任何分配，压缩松弛位并减小大数相消误差。
        capacity.push_back(min(total,d.capacity));
        for (int k=1;k<=capacity.back();k*=2) ++bits;
    }
    if (!isfinite(upper) || (n && !(baseline>0))) throw runtime_error("设备速度超出数值范围");
    penalty=n?2*upper:1; // 即使 A 装不下，也大于任一合法分配的未罚目标
    if (bits>maxBits) throw length_error("超出稠密 Q 矩阵的规模限制");
    q.assign(bits,vector<Coefficient>(bits));
    for (int d=0;d<m;++d) {
        vector<pair<int,int> > space;
        for (int i=0;i<n;++i) {
            // x²=x，上三角中交叉项系数加倍。
            double time=g.nodes()[i].ms/ds[d].speed;
            for (int j=0;j<=i;++j) {
                double other=g.nodes()[j].ms/ds[d].speed;
                term(index(i,d),index(j,d)).cost+=(i==j?1:2)*time*other/baseline;
            }
            space.push_back({index(i,d),g.nodes()[i].memory});
        }
        int bit=slack[d];
        for (int k=1;k<=capacity[d];k*=2) space.push_back({bit++,k});
        constraint(space,capacity[d]);
    }
    for (int i=0;i<n;++i) {
        vector<pair<int,int> > once;
        for (int d=0;d<m;++d) {
            once.push_back({index(i,d),1});
            for (int p:g.nodes()[i].parents)
                for (int e=0;e<m;++e) if (d!=e)
                    term(index(p,e),index(i,d)).cost+=Simulator::delay(g.nodes()[p]);
        }
        constraint(once,1);
    }
}

vector<int> Qubo::encode(const Assignment& plan) const {
    if (plan.size()!=graph.nodes().size()) throw invalid_argument("分配表不完整");
    vector<int> x(size()),used(devices.size());
    for (size_t i=0;i<plan.size();++i) {
        if (plan[i]<0 || size_t(plan[i])>=devices.size()) throw invalid_argument("设备下标越界");
        x.at(index(int(i),plan[i]))=1;
        used.at(plan[i])+=graph.nodes()[i].memory;
    }
    for (size_t d=0;d<devices.size();++d) {
        int remaining=capacity[d]-used[d];
        for (int bit=slack[d];remaining>0;++bit,remaining/=2) x[bit]=remaining%2;
    }
    return x;
}

double Qubo::energy(const vector<int>& x) const {
    if (x.size()!=q.size()) throw invalid_argument("QUBO 位数不匹配");
    double cost=0;
    long long violations=offset;
    for (int i=0;i<size();++i) if (x[i]) {
        if (x[i]!=1) throw invalid_argument("QUBO 变量必须为 0 或 1");
        for (int j=i;j<size();++j) if (x[j]) {
            cost+=q[i][j].cost;
            violations+=q[i][j].violation;
        }
    }
    return cost+penalty*violations;
}

double Qubo::objective(const Result& r) const {
    double value=r.traffic;
    if (baseline>0) for (double load:r.load) value+=load*load/baseline;
    return value;
}

static bool fits(const Graph& g,const Devices& ds,const Assignment& a) {
    vector<int> used(ds.size());
    for (size_t i=0;i<a.size();++i)
        if ((used[a[i]]+=g.nodes()[i].memory)>ds[a[i]].capacity) return false;
    return true;
}

namespace {
const int enumerationLimit=65536;
const int annealingSteps=6000;
const unsigned demoSeed=2026;

// 先检查 m^n 会不会超过枚举预算，避免移位溢出和意外的指数级运行。
int candidateCount(int n,int m) {
    if (m==1) return 1;
    int count=1;
    for (int i=0;i<n;++i) {
        if (count>enumerationLimit/m) return 0;
        count*=m;
    }
    return count;
}
}

// 每次保持每个算子恰选一台设备，允许暂时超容量，最终只保留可行分配。
void QuboScheduler::anneal(const Graph& g,const Devices& ds,const Qubo& model,Plan& plan) {
    SolverStats& stats=plan.stats;
    int n=int(g.nodes().size()),m=int(ds.size());
    stats.seed=demoSeed;
    stats.steps=m>1?annealingSteps:0;
    mt19937 rng(stats.seed);
    uniform_real_distribution<double> unit(0,1);
    uniform_int_distribution<int> node(0,n-1);
    uniform_int_distribution<int> alternate(0,max(0,m-2));
    Assignment current(n,0);
    double value=model.energy(model.encode(current));
    // 所有算子在第一台设备上串行时的理论时延是负载项的自然尺度。
    stats.startTemperature=model.scale();
    stats.endTemperature=stats.startTemperature*0.001;
    for (int t=0;t<=stats.steps;++t) {
        if (t) {
            Assignment next=current;
            int i=node(rng);
            if (rng()%4==0) {
                int j=node(rng);
                swap(next[i],next[j]);
            } else {
                // 跳过原设备，在其余 m-1 台设备中等概率选择。
                int other=alternate(rng);
                next[i]=other+(other>=current[i]);
            }
            double candidate=model.energy(model.encode(next));
            double temperature=stats.startTemperature*
                pow(stats.endTemperature/stats.startTemperature,double(t)/stats.steps);
            if (candidate<=value || unit(rng)<exp((value-candidate)/temperature)) {
                current.swap(next);
                value=candidate;
            }
        }
        if (!fits(g,ds,current)) continue;
        if (plan.allocation.empty() || value<stats.score-1e-10*model.scale()) {
            // 新方案夺得最低分时，旧的第一名仍有机会在复选中胜出。
            if (!plan.allocation.empty())
                keepAlternative(stats.shortlist, plan.allocation, stats.score);
            stats.score=value;
            plan.allocation=current;
            stats.trace.push_back({t,value});
        } else if (current != plan.allocation) {
            keepAlternative(stats.shortlist, current, value);
        }
    }
    if (plan.allocation.empty()) plan.error="退火未找到满足容量限制的分配";
}

void QuboScheduler::enumerate(const Graph& g,const Devices& ds,const Qubo& model,SolverStats& stats) {
    int n=int(g.nodes().size()),m=int(ds.size());
    Simulator sim(g,ds);
    Assignment a(n);
    for (int code=0;code<stats.candidates;++code) {
        int digits=code;
        for (int i=0;i<n;++i) {
            a[i]=digits%m;
            digits/=m;
        }
        if (!fits(g,ds,a)) continue;
        Result r=sim.replay(a);
        double direct=model.objective(r);
        if (fabs(direct-model.energy(model.encode(a)))>1e-7*max(model.scale(),direct))
            throw runtime_error("Q 矩阵与直接目标不一致");
        if (!stats.feasible || direct<stats.optimum) stats.optimum=direct;
        if (!stats.feasible || r.latency<stats.fastest) stats.fastest=r.latency;
        ++stats.feasible;
    }
}

Plan QuboScheduler::schedule(const Graph& g,const Devices& ds) const {
    validateDevices(ds);
    Plan plan;
    SolverStats& stats=plan.stats;
    stats.candidates=candidateCount(int(g.nodes().size()),int(ds.size()));
    if (g.nodes().empty()) {
        stats.feasible=1;
        return plan;
    }
    long long capacity=0,requested=0;
    for (const Device& d:ds) capacity+=d.capacity;
    for (const Op& op:g.nodes()) requested+=op.memory;
    if (requested>capacity) {
        plan.error="预留总量超过设备总容量";
        return plan;
    }
    try {
        Qubo model(g,ds);
        stats.bits=model.size();
        stats.penalty=model.penalty;
        auto start=chrono::steady_clock::now();
        anneal(g,ds,model,plan);
        if (plan.error.empty() && ds.size()>1) {
            // 固定把原版放在第 0 项，让复选至少可以选回原方案。
            Candidate original{plan.allocation, stats.score, 0};
            stats.shortlist.insert(stats.shortlist.begin(), original);
            Simulator simulator(g,ds);
            stats.winner = chooseFastest(stats.shortlist, simulator);
        }
        stats.elapsed=chrono::duration<double,milli>(chrono::steady_clock::now()-start).count();
        // 枚举只用于事后检查，复选完成之前看不到枚举答案。
        enumerate(g,ds,model,stats);
    } catch (const length_error& e) {
        stats.candidates=0;
        plan.error=e.what();
    }
    return plan;
}
