#pragma once
#include "TensorGraph.h"
namespace tensor {

struct CostModel {
    virtual ~CostModel() {}
    virtual double compute(const OpNode&,int device) const=0;
    virtual double transfer(int source,int bytes) const=0;
};

// Device::duration remains the cost provider for the hand-written TXT graphs.
class CalibratedCostModel:public CostModel {
    struct Point { double work; vector<double> ms; string signature; };
    map<string,vector<Point>> samples;
    double setup[2]={},slope[2]={};
    static string signature(const OpNode& n) {
        return Json::array({n.in,n.out.shape}).dump();
    }
    static string family(const OpNode& n) {
        auto inputs=n.in;
        Shape output=n.out.shape;
        // Vary only spatial extent, never mix channels, batch sizes or kernel geometry.
        for (Shape& s:inputs) if (s.size()==4) s.resize(2);
        if (output.size()==4) output.resize(2);
        return Json::array({n.kind,n.attrs,inputs,output}).dump();
    }
public:
    Devices devices;
    explicit CalibratedCostModel(const Json& profile) {
        check(profile.at("version")==1 && profile.at("dtype")=="float32" &&
              profile.at("layout")=="NCHW","Profile format");
        const auto& dev=profile.at("devices");
        check(dev==Json::array({"cpu"}) || dev==Json::array({"cpu","cuda"}),"Expected CPU or CPU+CUDA");
        for (int d=0;d<int(dev.size());++d) {
            devices.emplace_back(dev[d].get<string>(),1,profile.at("budget_mb").at(d).get<int>());
            if (dev.size()==2) {
                auto& link=profile.at("links").at(d?"d2h":"h2d");
                slope[d]=link.at("ms_byte").get<double>();
                setup[d]=link.at("setup").get<double>();
                check(slope[d]>0 && setup[d]>=0,"Invalid transfer calibration");
                devices[d].links[dev[1-d].get<string>()]=1e-6/slope[d];
                devices[d].transferSetup=setup[d];
                devices[d].contended=true;
            }
        }
        for (auto& j:profile.at("samples")) {
            OpNode n{"sample",j.at("op").get<string>(),"",{},{j.at("shape").get<Shape>()},
                     j.at("attrs"),0,j.at("in_shapes").get<vector<Shape>>(),""};
            n.out.elements();
            for (const auto& s:n.in) TensorDesc{s}.elements();
            rule(n.kind).validate(n);
            auto ms=j.at("ms").get<vector<double>>();
            check(ms.size()==dev.size(),"Missing device measurement");
            for (double t:ms) check(t>0 && std::isfinite(t),"Invalid sample time");
            samples[family(n)].push_back({rule(n.kind).estimateWorkload(n),ms,signature(n)});
        }
    }
    double compute(const OpNode& n,int d) const override {
        const auto it=samples.find(family(n));
        check(it!=samples.end(),n.id+": no calibrated family");
        double work=rule(n.kind).estimateWorkload(n);
        const Point *a=nullptr,*b=nullptr;
        string key=signature(n);
        for (const auto& p:it->second) {
            if (p.signature==key) return p.ms.at(d);
            if (p.work<=work && (!a || a->work<p.work)) a=&p;
            if (p.work>=work && (!b || b->work>p.work)) b=&p;
        }
        check(a && b,n.id+": outside calibration range");
        double t=a->ms.at(d);
        if (a->work==b->work) return t;
        return t+(b->ms.at(d)-t)*(work-a->work)/(b->work-a->work);
    }
    bool hit(const OpNode& n) const {
        for (const auto& p:samples.at(family(n))) if (signature(n)==p.signature) return true;
        return false;
    }
    double transfer(int d,int bytes) const override { return setup[d]+slope[d]*bytes; }
};

class TaskGraph {
    vector<vector<int>> groups;
    vector<Op> tasks;
    map<string,int> owner;
public:
    Devices devices;
    Json members=Json::array(), estimates=Json::array();
    explicit TaskGraph(const TensorGraph& graph,const CalibratedCostModel& model,bool grouped)
        :devices(model.devices) {
        const auto& nodes=graph.nodes();
        auto refs=graph.uses();
        groups.push_back({});
        owner[graph.input]=0;
        for (int i=0;i<int(nodes.size());++i) {
            const auto& n=nodes[i];
            const string& p=n.inputs.at(0);
            const bool attach=grouped && n.inputs.size()==1 && p!=graph.input &&
                refs[p]==1 && (n.kind=="ReLU" || n.kind=="BatchNorm2d") &&
                nodes[groups.at(owner.at(p)).front()].kind!="Add" &&
                nodes[groups.at(owner.at(p)).front()].kind!="Concat";
            if (!attach) groups.push_back({});
            int k=attach ? owner.at(p) : int(groups.size())-1;
            groups[k].push_back(i);
            owner[n.id]=k;
        }
        groups.push_back({});
        for (int i=0;i<int(groups.size());++i) {
            Op op;
            op.line=i;
            op.type="T"+std::to_string(i);
            vector<double> duration(devices.size(),0);
            Json ids=Json::array();
            long long bytes=0;
            if (groups[i].empty()) {
                op.out={i?"@output":"@input",i?nodes.back().out.elements():graph.source.elements(),4};
                if (i) op.parents.push_back(owner.at(graph.output));
                if (devices.size()>1) devices[1].blocked.insert(op.type);
                duration[0]=1e-9;
            } else {
                for (int j:groups[i]) {
                    const auto& n=nodes.at(j);
                    for (const string& s:n.inputs) {
                        int p=owner.at(s);
                        if (p!=i && std::find(op.parents.begin(),op.parents.end(),p)==op.parents.end())
                            op.parents.push_back(p);
                    }
                    ids.push_back(n.id);
                    op.out={n.id,n.out.elements(),4};
                    bytes+=n.out.bytes();
                    vector<double> costs;
                    for (int d=0;d<int(devices.size());++d) {
                        costs.push_back(model.compute(n,d));
                        duration[d]+=costs.back();
                    }
                    estimates.push_back({{"id",n.id},{"hit",model.hit(n)},{"ms",costs}});
                }
                for (int d=0;d<int(devices.size());++d) devices[d].times[op.type]=duration[d];
            }
            op.ms=duration[0];
            check(bytes<1000000000000LL,"Oversize task");
            op.memory=int((bytes+999999)/1000000);
            tasks.push_back(op);
            members.push_back(ids);
        }
    }
    Graph build() const { return Graph::fromTasks(tasks); }
};
}
