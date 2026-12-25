#include "Graph.h"
#include <sstream>
#include <queue>
using namespace std;

static runtime_error errorAt(int line, const string& message) {
    ostringstream s;
    s << "第 " << line << " 行，" << message;
    return runtime_error(s.str());
}

template<class T>
static T number(const string& token, int line) {
    istringstream stream(token);
    T value;
    if (!(stream >> value) || !stream.eof() || !isfinite(double(value)))
        throw errorAt(line, "数字无效 " + token);
    return value;
}

double Op::eval(const map<string,double>& values) const {
    double a = values.at(inputs[0]);
    if (type == "RELU") return max(0.0,a);
    double b = values.at(inputs[1]);
    double value = type == "MUL" ? a*b : a+b;
    if (!isfinite(value)) throw errorAt(line, "计算溢出 " + out.name);
    return type == "ADD_RELU" ? max(0.0,value) : value;
}

vector<double> Graph::evaluate() const {
    map<string,double> values = sources_;
    for (const Op& op : nodes_) values[op.out.name] = op.eval(values);
    vector<double> result;
    for (const string& name : outputs_) result.push_back(values.at(outputSource(name)));
    return result;
}

void Graph::addEdge(int from, int to) {
    vector<int>& p = nodes_.at(to).parents;
    if (find(p.begin(),p.end(),from) == p.end()) p.push_back(from);
}

// 先按张量名解析前向引用，再用文件顺序打破拓扑并列。
void Graph::rebuild() {
    map<string,int> producer;
    int n = int(nodes_.size());
    for (int i=0;i<n;++i) {
        const Op& op=nodes_[i];
        if (sources_.count(op.out.name) || !producer.emplace(op.out.name,i).second)
            throw errorAt(op.line,"重复定义 "+op.out.name);
        bool unary=op.type=="RELU";
        if ((!unary && op.type!="ADD" && op.type!="MUL" && op.type!="ADD_RELU") ||
            op.inputs.size()!=(unary?1u:2u) || !(op.ms>0) || !isfinite(op.ms) ||
            op.memory<=0 || op.out.elements<=0 || op.out.bytes<=0)
            throw errorAt(op.line,"算子无效 "+op.out.name);
    }
    for (const string& output:outputs_) {
        const string source=outputSource(output);
        if (!sources_.count(source) && !producer.count(source))
            throw runtime_error("缺少输出来源 "+output);
    }
    vector<vector<int> > children(n);
    vector<int> degree(n);
    priority_queue<int,vector<int>,greater<int> > ready;
    for (int i=0;i<n;++i) {
        Op& op=nodes_[i];
        op.parents.clear();
        for (const string& name : op.inputs) {
            if (sources_.count(name)) continue;
            if (!producer.count(name)) throw errorAt(op.line,"未定义输入 "+name);
            addEdge(producer.at(name),i);
        }
        for (int p : op.parents) children[p].push_back(i);
        degree[i]=int(op.parents.size());
        if (!degree[i]) ready.push(i);
    }
    vector<Op> sorted;
    vector<int> pos(n);
    while (!ready.empty()) {
        int i=ready.top(); ready.pop();
        pos[i]=int(sorted.size());
        sorted.push_back(nodes_[i]);
        for (int& p : sorted.back().parents) p=pos[p];
        for (int child : children[i]) if (--degree[child]==0) ready.push(child);
    }
    for (int i=0;i<n;++i) if (degree[i])
        throw errorAt(nodes_[i].line,"循环依赖阻塞 "+nodes_[i].out.name);
    nodes_.swap(sorted);
}

Graph Graph::fromTasks(vector<Op> tasks) {
    Graph graph;
    set<string> names;
    for (int i=0; i<int(tasks.size()); ++i) {
        const Op& t=tasks[i];
        if (!names.insert(t.out.name).second || t.memory<0 || t.out.elements<=0)
            throw invalid_argument("Invalid task "+t.out.name);
        for (int p:t.parents)
            if (p<0 || p>=i) throw invalid_argument("Task order violates dependency");
    }
    if (tasks.empty()) throw invalid_argument("Empty task graph");
    graph.outputs_.push_back(tasks.back().out.name);
    graph.nodes_=move(tasks);
    return graph;
}

Graph Graph::parse(const string& text, vector<string>& removed) {
    Graph graph;
    istringstream file(text.substr(text.compare(0,3,"\xEF\xBB\xBF")==0 ? 3 : 0));
    set<string> names;
    map<string,int> requested;
    string line;
    int row=0;
    while (getline(file,line)) {
        ++row;
        istringstream in(line.substr(0,line.find('#')));
        vector<string> t;
        string word;
        while (in >> word) t.push_back(word);
        if (t.empty()) continue;
        if (t.size()<2 || t[1].size()>40 ||
            t[1].find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_")!=string::npos)
            throw errorAt(row,"名称须为 1 到 40 个英文字母、数字或下划线");
        const string& name=t[1];
        if (t[0]=="OUTPUT") {
            if (t.size()!=2 || requested.count(name)) throw errorAt(row,"输出声明无效或重复");
            graph.outputs_.push_back(name);
            requested[name]=row;
            continue;
        }
        if (!names.insert(name).second) throw errorAt(row,"重复定义 "+name);
        if (t[0]=="INPUT" || t[0]=="CONST") {
            if (t.size()!=3) throw errorAt(row,"输入或常量需要一个数值");
            graph.sources_[name]=number<double>(t[2],row);
            if (t[0]=="CONST") graph.constants_.insert(name);
        } else if (t[0]=="OP" && t.size()>=3) {
            Op op;
            op.line=row;
            op.type=t[2];
            if (op.type!="ADD" && op.type!="MUL" && op.type!="RELU")
                throw errorAt(row,"未知算子 "+op.type);
            size_t k=op.type=="RELU"?4:5;
            if (t.size()!=k+4) throw errorAt(row,"算子参数数量错误");
            op.inputs.assign(t.begin()+3,t.begin()+k);
            op.ms=number<double>(t[k],row);
            op.out=Tensor{name,number<int>(t[k+1],row),number<int>(t[k+2],row)};
            op.memory=number<int>(t[k+3],row);
            if (op.ms<=0 || op.ms>1e6 || op.out.elements<=0 || op.out.bytes<=0 ||
                op.out.bytes>1024 || op.memory<=0 || op.memory>1000000)
                throw errorAt(row,"耗时、尺寸、字节数或内存预留超出范围");
            graph.addNode(op);
        } else throw errorAt(row,"无法解析记录 "+t[0]);
    }
    if (requested.empty()) throw runtime_error("缺少 OUTPUT");
    for (const auto& item : requested)
        if (!names.count(item.first)) throw errorAt(item.second,"找不到输出 "+item.first);
    graph.rebuild();
    // 从所有输出反向标记，在优化和计时之前清理无效分支。
    set<string> live(graph.outputs_.begin(),graph.outputs_.end());
    for (auto it=graph.nodes_.rbegin();it!=graph.nodes_.rend();++it)
        if (live.count(it->out.name)) live.insert(it->inputs.begin(),it->inputs.end());
        else removed.push_back(it->out.name);
    graph.nodes_.erase(remove_if(graph.nodes_.begin(),graph.nodes_.end(),
        [&](const Op& op){ return !live.count(op.out.name); }),graph.nodes_.end());
    graph.rebuild();
    return graph;
}

string Graph::outputSource(const string& name) const {
    auto it=bindings_.find(name);
    return it==bindings_.end()?name:it->second;
}

bool Graph::isOutput(const string& producer) const {
    for (const string& name:outputs_) if (outputSource(name)==producer) return true;
    return false;
}

// 先在副本中完成整次改写并重建拓扑。校验失败时保留原图。
Graph Graph::rewritten(vector<Op> ops,const map<string,double>& folded,
                       const map<string,string>& redirects) const {
    Graph next=*this;
    next.nodes_=move(ops);
    for (const auto& item:folded) {
        if (!isfinite(item.second) || !next.sources_.insert(item).second)
            throw runtime_error("常量定义无效 "+item.first);
        next.constants_.insert(item.first);
    }
    for (const string& name:outputs_) {
        auto it=redirects.find(outputSource(name));
        if (it!=redirects.end()) next.bindings_[name]=it->second;
    }
    next.rebuild();
    return next;
}
