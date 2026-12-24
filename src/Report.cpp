#include "Report.h"
#include <sstream>
#include <limits>
#include <iomanip>
using namespace std;

template<class T> static void numbers(ostream& s,const vector<T>& list) {
    s << "[";
    for (size_t i=0;i<list.size();++i) s << (i?",":"") << list[i];
    s << "]";
}

// 标识符在读入时已限制为英文字母、数字、下划线。其余文本来自内部标签。
static void strings(ostream& s,const vector<string>& v) {
    s << "[";
    for (size_t i=0;i<v.size();++i) s << (i?",\"":"\"") << v[i] << "\"";
    s << "]";
}

static void describe(ostream& s,const Stage& st,size_t id) {
    const Graph& g=st.graph;
    s << "{\"id\":" << id << ",\"title\":\"" << st.title << "\",\"changes\":";
    strings(s,st.changes);
    s << ",\"sources\":[";
    int k=0;
    for (const auto& x:g.sources())
        s << (k++?",":"") << "[\"" << x.first << "\"," << x.second << "," << g.constants().count(x.first) << "]";
    s << "],\"nodes\":[";
    k=0;
    for (auto& op:g.nodes()) {
        s << (k++?",":"") << "{\"name\":\"" << op.out.name << "\",\"type\":\"" << op.type
          << "\",\"ms\":" << op.ms << ",\"mb\":" << op.out.mb() << ",\"memory\":" << op.memory << ",\"inputs\":";
        strings(s,op.inputs);
        s << ",\"parents\":";
        numbers(s,op.parents);
        s << "}";
    }
    vector<double> out=g.evaluate();
    s << "],\"outputs\":";
    strings(s,g.outputs());
    s << ",\"values\":";
    numbers(s,out);
    s << "}";
}

static void summarize(ostream& s,const Run& run) {
    const Result& r=run.result;
    const SolverStats& a=run.plan.stats;
    s << "{\"devices\":[";
    for (size_t i=0;i<run.devices.size();++i) {
        const auto& d=run.devices[i];
        s << (i?",":"") << "{\"name\":\"" << d.name << "\",\"speed\":" << d.speed
          << ",\"capacity\":" << d.capacity << ",\"launch\":" << d.launch << "}";
    }
    s << "],\"stage\":" << run.stage << ",\"policy\":\"" << run.policy << "\",\"error\":\""
      << run.plan.error << "\",\"ms\":" << r.latency << ",\"traffic\":" << r.traffic << ",\"load\":";
    numbers(s,r.load);
    s << ",\"used\":";
    numbers(s,r.used);
    s << ",\"live\":" << run.devices.front().live << ",\"memory\":[";
    for (size_t d=0;d<r.memory.size();++d) {
        s << (d?",[":"[");
        size_t pos=0;
        for (const auto& p:r.memory[d]) s << (pos++?",[":"[") << p.first << "," << p.second << "]";
        s << "]";
    }
    s << "]";
    if (!run.plan.order.empty()) {
        s << ",\"order\":";
        numbers(s,run.plan.order);
        s << ",\"rank\":";
        numbers(s,a.priority);
    }
    s << ",\"tasks\":[";
    for (size_t i=0;i<r.tasks.size();++i) {
        const Task& t=r.tasks[i];
        s << (i?",":"") << "[" << t.device << "," << t.start << "," << t.end << "]";
    }
    s << "],\"transfers\":[";
    int k=0;
    for (auto& t:r.transfers)
        s << (k++?",":"") << "[" << t.from << "," << t.to << "," << t.start << "," << t.end << "]";
    s << "],\"score\":" << a.score << ",\"elapsed\":" << a.elapsed << ",\"optimal\":" << a.optimum
      << ",\"fastest\":" << a.fastest << ",\"feasible\":" << a.feasible << ",\"count\":" << a.candidates
      << ",\"bits\":" << a.bits << ",\"penalty\":" << a.penalty
      << ",\"seed\":" << a.seed << ",\"steps\":" << a.steps
      << ",\"searchMs\":" << a.searchMs << ",\"overCapacity\":" << a.overCapacity
      << ",\"startTemperature\":" << a.startTemperature << ",\"endTemperature\":" << a.endTemperature << ",\"trace\":[";
    k=0;
    for (auto& p:a.trace) s << (k++?",":"") << "[" << p.first << "," << p.second << "]";
    s << "],\"winner\":" << a.winner << ",\"shortlist\":[";
    for (size_t i=0;i<a.shortlist.size();++i) {
        const Candidate& c=a.shortlist[i];
        s << (i?",":"") << "{\"score\":" << c.score << ",\"latency\":" << c.latency << ",\"allocation\":";
        numbers(s,c.allocation);
        s << "}";
    }
    s << "]}";
}

string HtmlReporter::data(const vector<Stage>& stages,const vector<Run>& runs,const CostStudy& study) const {
    ostringstream s;
    s << setprecision(numeric_limits<double>::max_digits10)
      << "{\"schema\":3,\"bandwidth\":" << Simulator::bandwidth() << ",\"stages\":[";
    for (size_t i=0;i<stages.size();++i) {
        if (i) s << ",";
        describe(s,stages[i],i);
    }
    s << "],\"runs\":[";
    for (size_t i=0;i<runs.size();++i) {
        if (i) s << ",";
        summarize(s,runs[i]);
    }
    const Devices& full=max_element(runs.begin(),runs.end(),[](const Run& a,const Run& b){
        return a.devices.size()<b.devices.size();
    })->devices;
    s << "],\"contention\":" << full.front().contended << ",\"links\":[";
    for (size_t i=0;i<full.size();++i) {
        s << (i?",[":"[");
        for (size_t j=0;j<full.size();++j)
            s << (j?",":"") << (i==j ? 0 : full[i].bandwidthTo(full[j]));
        s << "]";
    }
    s << "],\"winner\":" << study.winner << ",\"variants\":[";
    for (size_t i=0;i<study.variants.size();++i) {
        if (i) s << ",";
        describe(s,study.variants[i],i);
    }
    s << "],\"trials\":[";
    for (size_t i=0;i<study.trials.size();++i) {
        if (i) s << ",";
        summarize(s,study.trials[i]);
    }
    s << "]}";
    return s.str();
}

string HtmlReporter::render(const string& json) const {
    static const char page[]=
#include "Dashboard.inc"
    ;
    return "<!doctype html><html lang=\"zh-CN\"><head><meta charset=\"utf-8\">"
           "<script type=\"application/json\" id=\"data\">"+json+"</script>"+page;
}
