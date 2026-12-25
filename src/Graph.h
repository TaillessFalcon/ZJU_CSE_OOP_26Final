#pragma once
#include <vector>
#include <string>
#include <map>
#include <set>
#include <stdexcept>
#include <algorithm>
#include <cmath>

struct Tensor {
    std::string name;
    int elements, bytes;
    double mb() const { return double(elements)*bytes/1e6; }
};

struct Op {
    Tensor out;
    std::string type;
    std::vector<std::string> inputs;
    double ms;
    int memory, line;
    std::vector<int> parents;  // 唯一生产者的拓扑下标
    double eval(const std::map<std::string,double>& values) const;
};

class Graph {
private:
    std::map<std::string,double> sources_;
    std::set<std::string> constants_;
    std::vector<Op> nodes_;
    std::vector<std::string> outputs_;
    std::map<std::string,std::string> bindings_; // 外部输出名 -> 共享的生产者
    void rebuild();
    void addNode(const Op& op) { nodes_.push_back(op); }
    void addEdge(int from, int to);
public:
    static Graph parse(const std::string& text, std::vector<std::string>& removed);
    // Validated tensor tasks, already in dependency order. No scalar evaluation.
    static Graph fromTasks(std::vector<Op> tasks);
    const std::map<std::string,double>& sources() const { return sources_; }
    const std::set<std::string>& constants() const { return constants_; }
    const std::vector<Op>& nodes() const { return nodes_; }
    const std::vector<std::string>& outputs() const { return outputs_; }
    std::string outputSource(const std::string& name) const;
    bool isOutput(const std::string& producer) const;
    std::vector<double> evaluate() const;
    Graph rewritten(std::vector<Op> ops,
                    const std::map<std::string,double>& folded={},
                    const std::map<std::string,std::string>& redirects={}) const;
};
