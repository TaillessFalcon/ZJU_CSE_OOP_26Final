#define NOMINMAX
#include <windows.h>
#include "CostModel.h"
#include "Scheduler.h"
#include <limits>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <memory>
#include <tuple>
using namespace std;

namespace tensor {
using Clock=chrono::steady_clock;

static Json readJson(const wstring& name) {
    unique_ptr<FILE,decltype(&fclose)> file(_wfopen(name.c_str(),L"rb"),&fclose);
    check(bool(file),"Cannot open JSON input");
    return Json::parse(file.get());
}
static void save(const wstring& name,const string& data) {
    unique_ptr<FILE,decltype(&fclose)> file(_wfopen(name.c_str(),L"wb"),&fclose);
    check(file && fwrite(data.data(),1,data.size(),file.get())==data.size() && !fflush(file.get()),"Cannot save result");
}

// Tasks and copies share one topologically valid event list. The synchronous
// experiment additionally serializes copies with CUDA kernels, never with CPU work.
class PlanExporter {
    const TensorGraph& ir;
    const TaskGraph& tasks;
    const Graph& graph;
    const CostModel& model;
    struct Event { double time; int task,source; };
public:
    PlanExporter(const TensorGraph& i,const TaskGraph& t,const Graph& g,const CostModel& m)
        :ir(i),tasks(t),graph(g),model(m) {}
    Json timeline(const Result& r,bool overlap) const {
        vector<Event> events;
        for (int i=0;i<int(r.tasks.size());++i) events.push_back({r.tasks[i].start,i,-1});
        for (auto& t:r.transfers) events.push_back({t.start,t.to,t.from});
        stable_sort(events.begin(),events.end(),[](const Event& a,const Event& b){
            return a.time<b.time;
        });
        const auto& ops=graph.nodes();
        double free[4]={};
        vector<double> ends(ops.size(),-1);
        map<pair<int,int>,double> copied;
        Json line=Json::array();
        for (auto e:events) {
            int i=e.task,d=r.tasks.at(i).device,p=e.source;
            int lane=p<0 ? d : (overlap ? 2+d : 1);
            double start=free[lane],duration=0;
            if (p<0) {
                for (int a:ops[i].parents) {
                    double ready=r.tasks[a].device==d ? ends[a] : copied.at({a,i});
                    check(ready>=0,"Dependency order error");
                    start=max(start,ready);
                }
                duration=tasks.devices().at(d).duration(ops[i]);
                ends[i]=start+duration;
            } else {
                check(ends[p]>=0,"Copy before producer");
                start=max(start,ends[p]);
                duration=model.transfer(1-d,ops[p].out.elements*4);
                copied[{p,i}]=start+duration;
            }
            free[lane]=start+duration;
            line.push_back(Json::array({i,p,d,start,free[lane]}));
        }
        return {{"ms",ends.back()},{"events",line}};
    }
    Json exportPlan(const Plan& p,string label,string variant,bool grouped,double search) const {
        check(p.error.empty(),p.error);
        Result r=p.replay(graph,tasks.devices());
        vector<long long> bytes(tasks.devices().size(),0);
        vector<set<string>> refs(bytes.size());
        map<string,int> device;
        long long traffic=0;
        for (size_t i=0;i<r.tasks.size();++i) {
            for (const auto& id:tasks.members().at(i)) device[id.get<string>()]=r.tasks[i].device;
        }
        bytes[0]+=ir.source().bytes();
        for (const OpNode& n:ir.nodes()) {
            int d=device.at(n.id);
            bytes[d]+=n.out.bytes();
            string ref=n.folded.empty()?n.ref:"@"+n.id;
            if (refs[d].insert(ref).second) bytes[d]+=n.weight;
        }
        for (auto& t:r.transfers) {
            long long size=graph.nodes()[t.from].out.elements*4LL;
            traffic+=size;
            bytes[0]+=size; // pinned staging
            if (r.tasks[t.to].device==1) bytes[1]+=size;
        }
        for (size_t d=0;d<bytes.size();++d)
            check(bytes[d]<=1000000LL*tasks.devices()[d].capacity,"Static reservation exceeds budget");
        Json queues=Json::array();
        for (size_t d=0;d<bytes.size();++d) {
            vector<int> q;
            for (int i=0;i<int(r.tasks.size());++i) if (r.tasks[i].device==int(d)) q.push_back(i);
            stable_sort(q.begin(),q.end(),[&](int a,int b){return r.tasks[a].start<r.tasks[b].start;});
            queues.push_back(q);
        }
        return {{"policy",label},{"variant",variant},{"grouped",grouped},
            {"id",variant+(grouped?"-group-":"-op-")+label},{"allocation",p.allocation},
            {"members",tasks.members()},{"queues",queues},{"reserved",bytes},{"traffic",traffic},
            {"solve_ms",search},{"overlap",timeline(r,true)},{"sync",timeline(r,false)}};
    }
};

static Json enumerateSmallGraph(const Graph& g,const Devices& ds) {
    const int count=int(g.nodes().size())-2;
    check(count>0 && count<=12,"Enumeration limit");
    double best=numeric_limits<double>::infinity();
    int feasible=0;
    for (int mask=0;mask<(1<<count);++mask) {
        Assignment a(count+2,0);
        for (int j=0;j<count;++j) a[j+1]=(mask>>j)&1;
        Simulator sim(g,ds);
        bool ok=true;
        for (int d:a) {
            if (!sim.fits(d)) { ok=false; break; }
            sim.commit(d);
        }
        if (ok) { ++feasible; best=min(best,sim.state().latency); }
    }
    return {{"candidates",1<<count},{"feasible",feasible},{"best_ms",best}};
}

static Json makePlans(const Json& g,const Json& profile) {
    TensorGraph raw(g);
    CalibratedCostModel model(profile);
    Json out={{"version",1},{"graph_id",g.at("graph_id")},{"profile_id",profile.at("profile_id")},
              {"model",g.at("model")},{"plans",Json::array()},{"variants",Json::object()}};
    for (int fold=0;fold<2;++fold) {
        vector<string> changes;
        TensorGraph ir=fold ? ConvBnFoldPass().apply(raw,changes) : raw;
        if (fold && ir.nodes().size()==raw.nodes().size()) continue;
        string key=fold?"folded":"raw";
        Json rewrites=Json::object(), inputs=Json::object();
        for (const auto& n:ir.nodes()) {
            inputs[n.id]=n.inputs;
            if (!n.folded.empty()) rewrites[n.id]=n.folded;
        }
        auto& v=out["variants"][key];
        v={{"folds",rewrites},{"inputs",inputs},{"output",ir.output()},{"changes",changes}};
        for (bool group:{false,true}) {
            TaskGraph tasks(ir,model,group);
            Graph graph=tasks.build();
            const auto& devices=tasks.devices();
            PlanExporter exporter(ir,tasks,graph,model);
            v["costs"]=tasks.estimates();
            if (!group) {
                for (int d=0;d<int(devices.size());++d) {
                    Plan p;
                    p.allocation.assign(graph.nodes().size(),d);
                    p.allocation.front()=p.allocation.back()=0;
                    out["plans"].push_back(exporter.exportPlan(p,d?"GPU":"CPU",key,false,0));
                }
                // A fixed split for fork/join tests, never counted as a scheduler result.
                const auto& ops=graph.nodes();
                vector<int> roots;
                for (int i=1;i<int(ops.size())-1;++i)
                    if (ops[i].parents==vector<int>{0}) roots.push_back(i);
                if (devices.size()==2 && roots.size()>=2) {
                    Plan p;
                    p.allocation.assign(graph.nodes().size(),1);
                    p.allocation.front()=p.allocation.back()=0;
                    p.allocation[roots.front()]=0;
                    for (size_t i=1;i+1<ops.size();++i)
                        if (ops[i].parents.size()==1 && ops[i].parents.front()!=0)
                            p.allocation[i]=p.allocation[ops[i].parents.front()];
                    out["plans"].push_back(exporter.exportPlan(p,"control",key,false,0));
                }
            }
            if (devices.size()==2 && graph.nodes().size()<=14)
                v[group?"group_exact":"op_exact"]=enumerateSmallGraph(graph,devices);
            EFTScheduler eft;
            HEFTScheduler heft;
            const Scheduler* policies[]={&eft,&heft};
            for (const auto* policy:policies) {
                auto start=Clock::now();
                Plan p=policy->schedule(graph,devices);
                double ms=chrono::duration<double,milli>(Clock::now()-start).count();
                out["plans"].push_back(exporter.exportPlan(p,policy==&eft?"EFT":"HEFT",key,group,ms));
            }
        }
    }
    return out;
}

static string dashboard(Json plans,const Json& measured) {
    for (string k:{"version","graph_id","profile_id"}) check(plans.at(k)==measured.at(k),"Experiment ID mismatch");
    map<pair<string,string>,const Json*> expected;
    for (const auto& p:plans.at("plans")) {
        string id=p.at("id").get<string>();
        expected[{id,"sync"}]=&p;
        if (p.at("policy")!="GPU" && p.at("policy")!="CPU") expected[{id,"overlap"}]=&p;
    }
    for (const auto& row:measured.at("rows")) {
        auto key=make_pair(row.at("id").get<string>(),row.at("mode").get<string>());
        check(expected.count(key),"Duplicate or unmatched measurement");
        const Json& p=*expected.at(key);
        check(p.at("queues")==row.at("queues") && p.at("members")==row.at("members")
            && abs(p.at(key.second).at("ms").get<double>()-row.at("predicted").get<double>())<1e-8,
            "Measurement belongs to different schedule");
        expected.erase(key);
    }
    check(expected.empty(),"Incomplete measurements");
    plans["measurements"]=measured;
    string data=plans.dump();
    for (size_t i=0;(i=data.find('<',i))!=string::npos;i+=6) data.replace(i,1,"\\u003c");
    return "<!doctype html><meta charset=utf-8><script type=application/json id=data>"+data+"</script>"+
#include "RuntimeDashboard.inc"
    ;
}
}

int runtimeCommand(int argc,wchar_t** argv) {
    using namespace tensor;
    map<wstring,wstring> args;
    for (int i=2;i<argc;i+=2) {
        check(i+1<argc && args.emplace(argv[i],argv[i+1]).second,"Invalid arguments");
    }
    if (wstring(argv[1])==L"plan") {
        check(args.size()==3,"plan --graph graph.json --profile profile.json --out directory");
        wstring dir=args.at(L"--out");
        auto data=makePlans(readJson(args.at(L"--graph")),readJson(args.at(L"--profile")));
        check(CreateDirectoryW(dir.c_str(),nullptr) || GetLastError()==ERROR_ALREADY_EXISTS,"Cannot create run folder");
        save(dir+L"/plan.json",data.dump(1));
        cout<<data.at("plans").size()<<" plans"<<endl;
    } else {
        check(args.size()==1,"report --run directory");
        wstring dir=args.at(L"--run");
        save(dir+L"/report.html",dashboard(readJson(dir+L"/plan.json"),readJson(dir+L"/measurements.json")));
    }
    return 0;
}
