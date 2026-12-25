#pragma once
#include "Graph.h"
#include <memory>

struct Stage {
    Graph graph;
    std::string title;
    std::vector<std::string> changes;
};

template<class GraphType>
class GraphPass {
public:
    virtual ~GraphPass() {}
    virtual std::string name() const=0;
    virtual GraphType apply(const GraphType&, std::vector<std::string>& changes) const=0;
};
using OptimizationPass=GraphPass<Graph>;

class ConstantFoldingPass : public OptimizationPass {
public:
    std::string name() const override { return "常量折叠"; }
    Graph apply(const Graph&,std::vector<std::string>&) const override;
};

class CSEPass : public OptimizationPass {
public:
    std::string name() const override { return "公共子表达式消除"; }
    Graph apply(const Graph&,std::vector<std::string>&) const override;
};

class FusionPass : public OptimizationPass {
public:
    std::string name() const override { return "算子融合"; }
    Graph apply(const Graph&,std::vector<std::string>&) const override;
};

class GraphOptimizer {
    std::vector<std::unique_ptr<OptimizationPass> > passes;
public:
    GraphOptimizer();
    void addPass(std::unique_ptr<OptimizationPass> pass);
    std::vector<Stage> run(const Graph&,const std::vector<std::string>& removed) const;
    // 下标的第 k 位表示是否执行第 k 个优化步骤，步骤间相对顺序不变。
    std::vector<Stage> variants(const Graph&) const;
};
