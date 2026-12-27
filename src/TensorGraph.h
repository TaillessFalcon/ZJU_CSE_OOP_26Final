#pragma once

#include "../vendor/json.hpp"
#include "Optimizer.h"
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace tensor {

using Json = nlohmann::json;
using Shape = std::vector<int>;

inline void check(bool ok, const std::string& why) {
    if (!ok) throw std::invalid_argument(why);
}

struct TensorDesc {
    Shape shape;
    int elements() const;
    int bytes() const { return elements()*4; }
};

struct OpNode {
    std::string id, kind, ref;
    std::vector<std::string> inputs;
    TensorDesc out;
    Json attrs;
    long long weight;
    std::vector<Shape> in;
    std::string folded;
};

class OpRule {
public:
    virtual ~OpRule() = default;
    virtual void validate(const OpNode& n) const;
    virtual double estimateWorkload(const OpNode& n) const;
};

struct MergeRule : public OpRule {
    void validate(const OpNode& n) const override;
};

struct SpatialRule : public OpRule {
    void validate(const OpNode& n) const override;
    double estimateWorkload(const OpNode& n) const override;
};

struct DenseRule : public OpRule {
    void validate(const OpNode& n) const override;
    double estimateWorkload(const OpNode& n) const override;
};

const OpRule& rule(const std::string& type);

class TensorGraph {
public:
    explicit TensorGraph(const Json& g);
    const std::string& input() const { return input_; }
    const std::string& output() const { return output_; }
    const TensorDesc& source() const { return source_; }
    const std::vector<OpNode>& nodes() const { return calls; }
    std::map<std::string, int> uses() const;

private:
    friend class ConvBnFoldPass;
    std::vector<OpNode> calls;
    std::map<std::string, int> index;
    std::string input_, output_;
    TensorDesc source_;
};

// Keep the convolution call id and redirect users of its private BN result.
class ConvBnFoldPass : public GraphPass<TensorGraph> {
public:
    std::string name() const override { return "Conv-BN"; }
    TensorGraph apply(const TensorGraph& src, std::vector<std::string>& changes) const override;
};

} // namespace tensor
