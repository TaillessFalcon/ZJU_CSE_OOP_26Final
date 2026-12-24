#include "Optimizer.h"
#include <sstream>
#include <tuple>
using namespace std;

Graph ConstantFoldingPass::apply(const Graph& g,vector<string>& changes) const {
    auto values=g.sources();
    auto constants=g.constants();
    map<string,double> folded;
    vector<Op> keep;
    for (const Op& op:g.nodes()) {
        bool fixed=true;
        for (const string& x:op.inputs) if (!constants.count(x)) fixed=false;
        if (!fixed) { keep.push_back(op); continue; }
        double result=op.eval(values);
        values[op.out.name]=folded[op.out.name]=result;
        constants.insert(op.out.name);
        ostringstream s;
        s << op.out.name << " = " << result;
        changes.push_back(s.str());
    }
    return g.rewritten(move(keep),folded);
}

Graph CSEPass::apply(const Graph& g,vector<string>& changes) const {
    // 先用稳定的表达式代表建立等价类，避免后遇到 OUTPUT 时破坏已建的键。
    typedef tuple<string,vector<string>,int,int,double,int> Key;
    map<Key,string> first;
    map<string,string> representative,preferred,redirects;
    vector<Op> keep;
    for (Op op:g.nodes()) {
        for (string& x:op.inputs)
            if (representative.count(x)) x=representative.at(x);
        vector<string> args=op.inputs;
        if (op.type=="ADD" || op.type=="MUL" || op.type=="ADD_RELU")
            sort(args.begin(),args.end());
        Key key(op.type,args,op.out.elements,op.out.bytes,op.ms,op.memory);
        auto inserted=first.emplace(key,op.out.name);
        const string& id=inserted.first->second;
        representative[op.out.name]=id;
        if (inserted.second) {
            keep.push_back(op);
            preferred[id]=id;
        } else if (g.isOutput(op.out.name) && !g.isOutput(preferred.at(id))) {
            preferred[id]=op.out.name;
        }
    }
    // 一次性改写所有消费者，包括先于输出声明的消费者。多输出共享同一生产者。
    for (const auto& item:representative) {
        const string& target=preferred.at(item.second);
        if (item.first==target) continue;
        redirects[item.first]=target;
        changes.push_back(item.first+" → "+target);
    }
    for (Op& op:keep) {
        op.out.name=preferred.at(op.out.name);
        for (string& x:op.inputs) if (preferred.count(x)) x=preferred.at(x);
    }
    return g.rewritten(move(keep),{},redirects);
}

Graph FusionPass::apply(const Graph& g,vector<string>& changes) const {
    const double launchMs=1.0;
    vector<Op> ops=g.nodes();
    map<string,int> uses;
    for (const auto& op:ops) for (const auto& x:op.inputs) ++uses[x];
    set<string> erase;
    for (Op& op:ops) {
        if (op.type!="RELU" || op.parents.empty()) continue;
        const Op& add=ops[op.parents[0]];
        if (add.type!="ADD" || uses[add.out.name]!=1 || g.isOutput(add.out.name)
            || min(add.ms,op.ms)<launchMs) continue;
        op.type="ADD_RELU";
        op.inputs=add.inputs;
        op.ms+=add.ms-launchMs;
        op.memory=max(op.memory,add.memory);
        erase.insert(add.out.name);
        changes.push_back(add.out.name+" + "+op.out.name+" → "+op.out.name);
    }
    ops.erase(remove_if(ops.begin(),ops.end(),
        [&](const Op& op){return erase.count(op.out.name)>0;}),ops.end());
    return g.rewritten(move(ops));
}

GraphOptimizer::GraphOptimizer() {
    addPass(unique_ptr<OptimizationPass>(new ConstantFoldingPass));
    addPass(unique_ptr<OptimizationPass>(new CSEPass));
    addPass(unique_ptr<OptimizationPass>(new FusionPass));
}

void GraphOptimizer::addPass(unique_ptr<OptimizationPass> pass) {
    if (!pass) throw invalid_argument("优化步骤不能为空");
    passes.push_back(move(pass));
}

static void checkOutputs(const Graph& original,const Graph& graph,const string& label) {
    if (graph.outputs()!=original.outputs()) throw runtime_error(label+" 更改了输出声明");
    const auto expected=original.evaluate(),actual=graph.evaluate();
    for (size_t j=0;j<expected.size();++j) if (actual[j]!=expected[j])
        throw runtime_error(label+" 后 "+original.outputs()[j]+" 不一致，停止比较");
}

vector<Stage> GraphOptimizer::variants(const Graph& original) const {
    if (passes.size()>8) throw length_error("候选图组合超过预算");
    vector<Stage> options(1,Stage{original,"原图",{}});
    for (const auto& pass:passes) {
        const size_t before=options.size();
        for (size_t mask=0;mask<before;++mask) {
            const Stage& previous=options[mask];
            vector<string> changes=previous.changes;
            Graph next=pass->apply(previous.graph,changes);
            checkOutputs(original,next,pass->name());
            string title=(mask ? previous.title+" + " : "")+pass->name();
            options.push_back(Stage{move(next),title,move(changes)});
        }
    }
    return options;
}

vector<Stage> GraphOptimizer::run(const Graph& original,const vector<string>& removed) const {
    vector<Stage> stages;
    stages.push_back(Stage{original,"原图",removed});
    for (const auto& pass:passes) {
        vector<string> changes;
        Graph graph=pass->apply(stages.back().graph,changes);
        checkOutputs(original,graph,pass->name());
        stages.push_back(Stage{move(graph),pass->name(),move(changes)});
    }
    return stages;
}
