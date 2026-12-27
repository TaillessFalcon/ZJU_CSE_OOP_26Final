#include "TensorGraph.h"
#include <limits>
#include <utility>

namespace tensor {

int TensorDesc::elements() const {
    int count=1;
    check(!shape.empty(),"Empty tensor shape");
    for (int d:shape) {
        check(d>0 && count<=std::numeric_limits<int>::max()/4/d,"Invalid tensor size");
        count*=d;
    }
    return count;
}

void OpRule::validate(const OpNode& n) const {
    check(n.in.size()==1 && n.in[0]==n.out.shape,n.id+": expected shape-preserving op");
}

double OpRule::estimateWorkload(const OpNode& n) const {
    double bytes=n.out.bytes();
    for (const Shape& s:n.in) bytes+=TensorDesc{s}.bytes();
    return bytes;
}

void MergeRule::validate(const OpNode& n) const {
    Shape expected=n.out.shape;
    if (n.kind=="Add") {
        check(n.in.size()==2 && n.in[0]==expected && n.in[1]==expected,n.id+": Add shape");
        return;
    }
    int axis=n.attrs.at("dim").get<int>();
    if (axis<0) axis+=int(expected.size());
    check(!n.in.empty() && axis>=0 && axis<int(expected.size()),n.id+": cat axis");
    long long sum=0;
    for (Shape s:n.in) {
        sum+=s.at(axis);
        s[axis]=expected[axis];
        check(s==expected,n.id+": cat shape");
    }
    check(sum==expected[axis],n.id+": cat length");
}

void SpatialRule::validate(const OpNode& n) const {
    const Shape& out=n.out.shape;
    const Shape& in=n.in.at(0);
    check(n.in.size()==1 && in.size()==4 && out.size()==4 && out[0]==in[0],n.id+": expected NCHW");
    if (n.kind!="Conv2d") check(out[1]==in[1],n.id+": pooling channels");
    if (n.kind=="AdaptiveAvgPool2d") {
        check(n.attrs.at("size")==Json::array({out[2],out[3]}),n.id+": adaptive pool size");
        return;
    }
    int groups=n.attrs.value("groups",1);
    check(groups>0 && in[1]%groups==0 && out[1]%groups==0,n.id+": groups");
    for (int i=0;i<2;++i) {
        long long k=n.attrs.at("kernel").at(i).get<int>(), s=n.attrs.at("stride").at(i).get<int>();
        long long p=n.attrs.at("padding").at(i).get<int>(), d=n.attrs.at("dilation").at(i).get<int>();
        long long span=in[i+2]+2*p-d*(k-1)-1;
        check(k>0 && s>0 && p>=0 && d>0 && span>=0 && span/s+1==out[i+2],n.id+": spatial shape");
    }
}

double SpatialRule::estimateWorkload(const OpNode& n) const {
    if (n.kind!="Conv2d") return OpRule::estimateWorkload(n);
    const Json& k=n.attrs.at("kernel");
    return 2.0*n.out.elements()*n.in[0][1]*k[0].get<int>()*k[1].get<int>()/n.attrs.at("groups").get<int>();
}

void DenseRule::validate(const OpNode& n) const {
    Shape expected=n.in.at(0);
    check(n.in.size()==1,n.id+": unary input");
    if (n.kind=="Linear") expected.back()=n.out.shape.back();
    else {
        int a=n.attrs.at("start").get<int>(), b=n.attrs.at("end").get<int>();
        int rank=int(expected.size());
        if (a<0) a+=rank;
        if (b<0) b+=rank;
        check(a>=0 && a<=b && b<rank,n.id+": flatten range");
        for (int i=a+1;i<=b;++i) expected[a]*=expected[i];
        expected.erase(expected.begin()+a+1,expected.begin()+b+1);
    }
    check(expected==n.out.shape,n.id+": dense shape");
}

double DenseRule::estimateWorkload(const OpNode& n) const {
    return n.kind=="Linear" ? 2.0*n.out.elements()*n.in[0].back() : 1.0;
}

const OpRule& rule(const std::string& type) {
    static OpRule unary;
    static MergeRule merge;
    static SpatialRule spatial;
    static DenseRule dense;
    if (type=="Conv2d" || type=="MaxPool2d" || type=="AdaptiveAvgPool2d") return spatial;
    if (type=="Linear" || type=="Flatten") return dense;
    if (type=="Concat" || type=="Add") return merge;
    check(type=="ReLU" || type=="BatchNorm2d","Unsupported operator "+type);
    return unary;
}

TensorGraph::TensorGraph(const Json& g)
    : input_(g.at("input").get<std::string>()),
      output_(g.at("output").get<std::string>()),
      source_{g.at("shape").get<Shape>()} {
    check(g.at("version")==1 && g.at("dtype")=="float32" && g.at("layout")=="NCHW","Unsupported graph format");
    source_.elements();
    for (const auto& j:g.at("nodes")) {
        OpNode n{j.at("id").get<std::string>(),j.at("op").get<std::string>(),j.at("ref").get<std::string>(),
            j.at("inputs").get<std::vector<std::string>>(),{j.at("shape").get<Shape>()},j.at("attrs"),
            j.at("weight").get<long long>(),{},{}};
        check(!n.id.empty() && n.id!=input_ && !index.count(n.id) && n.weight>=0 && n.weight< (1LL<<40),n.id+": invalid node");
        n.out.elements();
        for (const std::string& id:n.inputs) {
            check(id==input_ || index.count(id),n.id+": unknown or cyclic input "+id);
            n.in.push_back(id==input_ ? source_.shape : calls[index.at(id)].out.shape);
        }
        rule(n.kind).validate(n);
        index[n.id]=int(calls.size());
        calls.push_back(std::move(n));
    }
    check(!calls.empty() && calls.back().id==output_,"Invalid output");
    auto count=uses();
    for (const OpNode& n:calls) check(count[n.id]>0,n.id+": dead call");
}

std::map<std::string,int> TensorGraph::uses() const {
    std::map<std::string,int> refs;
    for (const auto& n:calls) for (const auto& s:n.inputs) ++refs[s];
    ++refs[output_];
    return refs;
}

TensorGraph ConvBnFoldPass::apply(const TensorGraph& src, std::vector<std::string>& changes) const {
    TensorGraph dst=src;
    dst.calls.clear();
    dst.index.clear();
    std::map<std::string,std::string> redirect;
    auto refs=src.uses();
    for (auto n:src.nodes()) {
        for (auto& id:n.inputs) if (redirect.count(id)) id=redirect.at(id);
        const auto& prev=n.inputs.at(0);
        if (n.kind=="BatchNorm2d" && n.attrs.at("foldable")==true && refs[prev]==1 &&
            dst.index.count(prev)) {
            auto& conv=dst.calls[dst.index.at(prev)];
            if (conv.kind=="Conv2d" && conv.folded.empty()) {
                conv.folded=n.id;
                changes.push_back(prev+" + "+n.id);
                if (conv.attrs.at("bias")==false) conv.weight+=4LL*conv.out.shape[1];
                conv.attrs["bias"]=true;
                redirect[n.id]=prev;
                if (dst.output_==n.id) dst.output_=prev;
                continue;
            }
        }
        dst.index[n.id]=int(dst.calls.size());
        dst.calls.push_back(std::move(n));
    }
    return dst;
}

} // namespace tensor
