#include "../src/Scheduler.h"
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <random>
#include <sstream>
using namespace std;

// 每个终点均声明为输出，避免预处理删除分支。零输入防止深链数值溢出。
static string graphText(string family,int n,int seed) {
    mt19937 random(seed);
    ostringstream out;
    out<<"INPUT x 0\n";
    vector<bool> sink(n,true);
    for (int i=0;i<n;++i) {
        vector<int> p;
        if (i) {
            if (family=="chain") p={i-1};
            else if (family=="fork") p={0};
            else if (family=="diamond") {
                if (i%3==0) p={i-1,i-2};
                else p={i-1-(i%3==2)};
            } else if (family=="residual") {
                p={i-1};
                if (i%3==0) p.push_back(i-3);
            } else if (family=="network") {
                if (i>=3) p={i-3,(i/3-1)*3+(i+1)%3};
            } else {
                p={int(random()%i)};
                int second=int(random()%i);
                if (second!=p[0]) p.push_back(second);
            }
        }
        out<<"OP n"<<i<<(family=="network" && i%3==0 ? " MUL" : " ADD");
        for (int j:p) { out<<" n"<<j; sink[j]=false; }
        for (size_t k=p.size();k<2;++k) out<<" x";
        int time=1+random()%16;
        int size=1+random()%8;
        out<<" "<<time<<" "<<size*62500<<" 4 1\n";
    }
    for (int i=0;i<n;++i) if (sink[i]) out<<"OUTPUT n"<<i<<"\n";
    return out.str();
}

// 统一比例算力、无启动成本下，分别求总工作量和最长依赖路径的乐观下界。
static double lowerBound(const Graph& graph,const Devices& ds) {
    double work=0,total=0,fastest=0;
    for (const Device& d:ds) {total+=d.speed; fastest=max(fastest,d.speed);}
    vector<double> finish;
    for (const Op& op:graph.nodes()) {
        double start=0;
        for (int p:op.parents) start=max(start,finish[p]);
        finish.push_back(start+op.ms/fastest);
        work+=op.ms;
    }
    return max(work/total,*max_element(finish.begin(),finish.end()));
}

// 五节点双设备。穷举合法拓扑序和二进制分配，按各设备先后次序尽早开工。
static double optimum(const Graph& g,const Devices& ds) {
    const int n=int(g.nodes().size());
    if (n!=5 || ds.size()!=2) throw logic_error("unexpected exact case");
    vector<int> order(n),pos(n),a(n);
    iota(order.begin(),order.end(),0);
    double best=1e100;
    do {
        bool valid=true;
        for (int i=0;i<n;++i) pos[order[i]]=i;
        for (int i=0;i<n;++i)
            for (int p:g.nodes()[i].parents) if (pos[p]>pos[i]) valid=false;
        if (!valid) continue;
        Simulator s(g,ds,order,false);
        for (int mask=0;mask<(1<<n);++mask) {
            for (int i=0;i<n;++i) a[i]=(mask>>i)&1;
            best=min(best,s.replay(a).latency);
        }
    } while (next_permutation(order.begin(),order.end()));
    return best;
}

static void verify(const Graph& g,const Devices& ds,const Result& r) {
    const double tol=1e-8;
    vector<vector<pair<double,double> > > tasks(ds.size());
    double last=0;
    for (size_t i=0;i<g.nodes().size();++i) {
        Task t=r.tasks.at(i);
        const Op& op=g.nodes()[i];
        if (t.start<0 || abs(t.end-t.start-ds.at(t.device).duration(op))>tol)
            throw runtime_error("duration");
        tasks[t.device].push_back({t.start,t.end});
        for (int p:op.parents) {
            Task a=r.tasks.at(p);
            double delay=a.device==t.device ? 0 : g.nodes()[p].out.mb()/ds[a.device].bandwidthTo(ds[t.device]);
            if (t.start+tol<a.end+delay) throw runtime_error("precedence");
        }
        last=max(last,t.end);
    }
    if (last!=r.latency) throw runtime_error("makespan");
    for (auto& lane:tasks) {
        sort(lane.begin(),lane.end());
        for (size_t j=1;j<lane.size();++j)
            if (lane[j].first+tol<lane[j-1].second) throw runtime_error("overlap");
    }
}

static vector<GreedyScheduler> strategies() {
    auto decl=make_shared<DeclarationOrder>();
    auto ltf=make_shared<LongestTaskFirst>();
    auto cp=make_shared<CriticalPathFirst>();
    auto load=make_shared<MinLoad>();
    auto eft=make_shared<EarliestFinish>();
    return {{"Load",decl,load},{"EFT",decl,eft},{"LTF-Load",ltf,load},{"LTF-EFT",ltf,eft},
            {"CP-Load",cp,load},{"CP-EFT",cp,eft},{"EFT-gap",decl,eft,true},{"HEFT",cp,eft,true}};
}

static void measure(ostream& out,const Graph& g,const string& id,int m,int ratio,double bw,
                    int& caseNumber,const vector<GreedyScheduler>& policies) {
    int n=int(g.nodes().size());
    Devices ds;
    for (int i=0;i<m;++i) {
        ostringstream name;
        name<<"D"<<i;
        double speed=m==1 ? 1 : 1.0+(ratio-1.0)*i/(m-1);
        ds.push_back(Device(name.str(),speed,n));
    }
    for (Device& a:ds) for (const Device& b:ds) if (a.name!=b.name) a.links[b.name]=bw;
    double lb=lowerBound(g,ds);
    double opt=n==5 ? optimum(g,ds) : 0;
    double serial=0;
    for (const Op& op:g.nodes()) serial+=op.ms/ds.back().speed;
    ++caseNumber;
    for (int repeat=0;repeat<3;++repeat) {
        for (size_t k=0;k<policies.size();++k) {
            const Scheduler& policy=policies[(k+caseNumber+repeat)%policies.size()];
            auto start=chrono::steady_clock::now();
            Plan plan=policy.schedule(g,ds);
            auto stop=chrono::steady_clock::now();
            double us=chrono::duration<double,micro>(stop-start).count();
            Result r=plan.replay(g,ds);
            verify(g,ds,r);
            if (r.latency+1e-8<max(lb,opt) || (opt && opt+1e-8<lb))
                throw runtime_error("bound mismatch");
            double busy=accumulate(r.load.begin(),r.load.end(),0.0);
            out<<caseNumber<<','<<id<<','<<m<<','<<ratio<<','<<bw<<','<<policy.name()<<','
               <<repeat+1<<','<<r.latency<<','<<serial<<','<<serial/r.latency<<','
               <<busy/(m*r.latency)<<','<<r.traffic<<','<<lb<<','<<(r.latency/lb-1)<<',';
            if (opt) out<<opt<<','<<(r.latency/opt-1);
            else out<<',';
            out<<','<<us<<',';
            for (int d=0;d<m;++d) out<<(d?"|":"")<<r.load[d]/r.latency;
            out<<',';
            for (int d:plan.allocation) out<<d;
            out<<',';
            for (size_t j=0;j<plan.order.size();++j) out<<(j?"|":"")<<plan.order[j];
            out<<'\n';
        }
    }
}

int main() {
    try {
        const auto policies=strategies();
        ofstream out("raw.csv");
        out<<setprecision(17)<<"case,family,n,seed,devices,speed_ratio,bandwidth,policy,repeat,latency_ms,serial_ms,speedup,utilization,traffic_ms,lower_ms,gap_lower,optimum_ms,gap_opt,solve_us,device_util,allocation,priority_order\n";
        int count=0;
        for (string f:{"chain","fork","diamond","residual","network","random"})
            for (int n:{5,10,20,50,100}) for (int seed:{2026,2027,2028}) {
                string text=graphText(f,n,seed);
                ostringstream key;
                key<<f<<"-"<<n<<"-"<<seed;
                ofstream file(("graphs/"+key.str()+".txt").c_str());
                if (!(file<<text<<flush)) throw runtime_error("graph write failed");
                vector<string> removed;
                Graph g=Graph::parse(text,removed);
                if (g.nodes().size()!=size_t(n)) throw runtime_error("pruned graph");
                ostringstream id;
                id<<f<<","<<n<<","<<seed;
                if (n==5) measure(out,g,id.str(),2,2,2,count,policies);
                else {
                    measure(out,g,id.str(),1,1,2,count,policies);
                    for (int m:{2,4,8}) for (int speed:{1,2,4}) for (double bw:{0.5,2.0,8.0})
                        measure(out,g,id.str(),m,speed,bw,count,policies);
                }
            }
        if (!out.flush()) throw runtime_error("CSV write failed");
        cout<<count<<" configurations, "<<count*3*policies.size()<<" raw measurements\n";
    } catch (const exception& e) {
        cerr<<e.what()<<'\n';
        return 1;
    }
}
