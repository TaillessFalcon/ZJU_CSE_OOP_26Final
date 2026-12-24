#include "Report.h"
#include <ostream>
using namespace std;

void ConsolePresenter::print(ostream& out,const vector<Stage>& stages,const vector<Run>& runs) const {
    for (const auto& st:stages) {
        const Graph& g=st.graph;
        out << "\n" << st.title << "  " << g.nodes().size() << " 个算子\n";
        for (const auto& change:st.changes) out << "  " << change << '\n';
        for (const Op& op:g.nodes()) {
            out << "  " << op.out.name << " = " << op.type << "(";
            for (const auto& name:op.inputs) out << name << " ";
            out << ")  " << op.ms << " ms  " << op.out.mb() << " MB\n";
        }
        auto values=g.evaluate();
        for (size_t j=0;j<values.size();++j)
            out << "  " << g.outputs()[j] << " = " << values[j] << '\n';
    }
    for (const Run& run:runs) {
        const Result& r=run.result;
        const SolverStats& stats=run.plan.stats;
        const Graph& g=stages.at(run.stage).graph;
        out << '\n' << (run.stage?"优化图":"原图") << "  ";
        for (size_t i=0;i<run.devices.size();++i) out << (i?"+":"") << run.devices[i].name;
        out << "  " << run.policy << "  ";
        if (!run.plan.error.empty()) out << run.plan.error << '\n';
        else {
            out << "总时延 " << r.latency << " ms  传输 " << r.traffic << " ms\n";
            for (size_t d=0;d<run.devices.size();++d)
                out << run.devices[d].name << "  负载 " << r.load[d] << (run.devices[d].live?" ms  峰值 ":" ms  预留 ") << r.used[d]
                    << "/" << run.devices[d].capacity << " MB\n";
            if (!run.plan.order.empty()) {
                out << "安排顺序（括号内为优先级）";
                for (int i:run.plan.order)
                    out << "  " << g.nodes()[i].out.name << "(" << stats.priority[i] << ")";
                out << "\n";
            }
            out << "算子\t设备\t开始(ms)\t结束(ms)\n";
            for (size_t i=0;i<r.tasks.size();++i) {
                const Task& t=r.tasks[i];
                out << g.nodes()[i].out.name << "\t" << run.devices[t.device].name
                    << "\t" << t.start << "\t" << t.end << '\n';
            }
        }
        if (stats.steps) {
            out << "提案 " << stats.steps << " 次  种子 " << stats.seed
                << "  评分 " << stats.steps+1 << " 次（含初始）  超容量 " << stats.overCapacity
                << " 次  搜索用时 " << stats.searchMs << " ms\n";
            if (run.policy=="时延退火")
                out << "搜索中仿真回放 " << stats.steps+1-stats.overCapacity
                    << " 次  求解用时 " << stats.elapsed << " ms\n";
        }
        if (stats.bits || stats.candidates) {
            if (stats.candidates) out << "可行 " << stats.feasible << "/" << stats.candidates;
            else out << "未枚举";
            out << "  求解用时 " << stats.elapsed << " ms\n";
            if (run.plan.error.empty()) out << "模型分数 " << stats.score << '\n';
            if (stats.feasible) out << "最低分 " << stats.optimum << "  固定顺序最短时延 " << stats.fastest << " ms\n";
            if (!stats.shortlist.empty()) {
                out << "下标\t模型分数\t时延(ms)\t设备顺序\n";
                for (size_t i=0;i<stats.shortlist.size();++i) {
                    const Candidate& c=stats.shortlist[i];
                    out << i << "\t" << c.score << "\t" << c.latency << "\t";
                    for (int d:c.allocation) out << run.devices.at(d).name << " ";
                    if (i==0) out << " 原版";
                    if (i==stats.winner) out << " 复选采用";
                    out << "\n";
                }
            }
        }
    }
}
