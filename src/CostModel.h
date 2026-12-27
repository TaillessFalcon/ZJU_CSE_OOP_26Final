#pragma once

#include "TensorGraph.h"
#include "Simulator.h"
#include <map>
#include <string>
#include <vector>

namespace tensor {

class CostModel {
public:
    virtual ~CostModel() = default;
    virtual double compute(const OpNode&, int device) const = 0;
    virtual double transfer(int source, int bytes) const = 0;
};

// Device::duration remains the cost provider for the hand-written TXT graphs.
class CalibratedCostModel : public CostModel {
public:
    explicit CalibratedCostModel(const Json& profile);
    const Devices& devices() const { return devices_; }
    double compute(const OpNode& n, int d) const override;
    bool hit(const OpNode& n) const;
    double transfer(int d, int bytes) const override { return setup[d]+slope[d]*bytes; }

private:
    struct Point {
        double work;
        std::vector<double> ms;
        std::string signature;
    };
    static std::string signature(const OpNode& n);
    static std::string family(const OpNode& n);

    std::map<std::string, std::vector<Point>> samples;
    double setup[2]={}, slope[2]={};
    Devices devices_;
};

class TaskGraph {
public:
    explicit TaskGraph(const TensorGraph& graph, const CalibratedCostModel& model, bool grouped);
    const Devices& devices() const { return devices_; }
    const Json& members() const { return members_; }
    const Json& estimates() const { return estimates_; }
    Graph build() const { return Graph::fromTasks(tasks); }

private:
    std::vector<std::vector<int>> groups;
    std::vector<Op> tasks;
    std::map<std::string, int> owner;
    Devices devices_;
    Json members_ = Json::array();
    Json estimates_ = Json::array();
};

} // namespace tensor
