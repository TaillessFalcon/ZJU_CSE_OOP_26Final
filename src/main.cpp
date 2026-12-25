#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include "Report.h"
#include "Qubo.h"
#include "LatencyScheduler.h"
#include <iostream>
#include <cstdio>
#include <memory>
#include <sstream>
#include <iomanip>
using namespace std;

namespace {
// MinGW 4.9 的标准流不支持宽字符路径，用 RAII 保留 Windows Unicode 文件名。
using File=unique_ptr<FILE,decltype(&fclose)>;

string readFile(const wstring& path) {
    File file(_wfopen(path.c_str(),L"rb"),&fclose);
    if (!file) throw runtime_error("无法读取 TXT，请检查输入路径");
    string content;
    vector<char> chunk(8192);
    while (size_t n=fread(chunk.data(),1,chunk.size(),file.get())) content.append(chunk.data(),n);
    if (ferror(file.get())) throw runtime_error("读取 TXT 失败");
    return content;
}

void writeFile(const wstring& path,const string& data) {
    File file(_wfopen(path.c_str(),L"wb"),&fclose);
    if (!file) throw runtime_error("无法写入报告，请将项目解压到可写目录");
    if (fwrite(data.data(),1,data.size(),file.get())!=data.size() || fflush(file.get())!=0)
        throw runtime_error("报告写入失败");
}

wstring executableFolder() {
    vector<wchar_t> path(260);
    for (;;) {
        DWORD n=GetModuleFileNameW(nullptr,path.data(),DWORD(path.size()));
        if (!n || n>=32768) throw runtime_error("无法定位程序目录");
        if (n<path.size()) {
            wstring full(path.data(),n);
            return full.substr(0,full.find_last_of(L"\\/")+1);
        }
        path.resize(path.size()*2);
    }
}

string utf8(const wstring& wide) {
    if (wide.empty()) return "";
    int n=WideCharToMultiByte(CP_UTF8,0,wide.data(),int(wide.size()),nullptr,0,nullptr,nullptr);
    if (!n) throw runtime_error("路径编码转换失败");
    string result(n,'\0');
    if (!WideCharToMultiByte(CP_UTF8,0,wide.data(),int(wide.size()),&result[0],n,nullptr,nullptr))
        throw runtime_error("路径编码转换失败");
    return result;
}

Devices parseDevices(const string& spec) {
    istringstream in(spec);
    Devices ds;
    string field;
    if (spec.empty() || spec.back()==',') throw invalid_argument("设备列表不完整");
    while (getline(in,field,',')) {
        istringstream record(field);
        Device d;
        char colon;
        if (!getline(record,d.name,':') || !(record>>d.speed>>colon>>d.capacity) ||
            colon!=':' || !record.eof() || d.speed<1e-6 || d.speed>1e6)
            throw invalid_argument("设备格式示例 --devices A:2:8,B:1:3,C:1.5:4");
        ds.push_back(d);
    }
    validateDevices(ds);
    return ds;
}

Run runPolicy(const Scheduler& policy,const Graph& graph,const Devices& devices,size_t stage) {
    Plan plan = policy.schedule(graph, devices);
    Result result(int(devices.size()));
    if (plan.error.empty()) result = plan.replay(graph, devices);
    return Run{stage, devices, policy.name(), move(plan), move(result)};
}

CostStudy selectGraph(const Graph& graph,const Devices& devices) {
    CostStudy study;
    study.variants=GraphOptimizer().variants(graph);
    MinLoadScheduler load;
    EFTScheduler eft;
    HEFTScheduler heft;
    QuboScheduler qubo;
    const Scheduler* policies[]={&load,&eft,&heft};
    for (size_t mask=0;mask<study.variants.size();++mask) {
        const Graph& g=study.variants[mask].graph;
        for (const Scheduler* policy:policies) {
            Run trial=runPolicy(*policy,g,devices,mask);
            if (trial.plan.error.empty() && (study.winner<0 ||
                trial.result.latency<study.trials[study.winner].result.latency))
                study.winner=int(study.trials.size());
            study.trials.push_back(move(trial));
        }
        // 前缀 000、001、011、111 用来观察每一步的影响，QUBO 只作小图参照。
        if ((mask&(mask+1))==0 && !customized(devices) &&
            g.nodes().size()<=16 && devices.size()<=8)
            study.trials.push_back(runPolicy(qubo,g,devices,mask));
    }
    return study;
}

vector<Run> experiment(const vector<Stage>& stages,const Devices& devices) {
    vector<Run> runs;
    vector<Run> comparisons;
    MinLoadScheduler load;
    EFTScheduler eft;
    QuboScheduler qubo;
    LatencyScheduler latency;
    HEFTScheduler heft;
    const Scheduler* policies[]={&load,&eft,&qubo};
    const Scheduler* multiDevice[]={&latency,&heft};
    vector<Devices> configs(1,Devices{devices.front()});
    if (devices.size()>1) configs.push_back(devices);
    for (size_t stage:{size_t(0),stages.size()-1}) {
        const Graph& g=stages[stage].graph;
        for (const Devices& ds:configs) {
            for (const Scheduler* policy:policies) {
                Run run=runPolicy(*policy,g,ds,stage);
                // 同一次退火得到两份排程，原版与复选版可独立查看。
                const SolverStats& stats = run.plan.stats;
                if (!stats.shortlist.empty()) {
                    const Candidate& winner = stats.shortlist.at(stats.winner);
                    Plan selected;
                    selected.allocation = winner.allocation;
                    selected.stats.score = winner.score;
                    Result replay = Simulator(g,ds).replay(selected.allocation);
                    comparisons.push_back(Run{stage,ds,"QUBO 复选",move(selected),move(replay)});
                }
                runs.push_back(move(run));
            }
            if (ds.size()>1) {
                for (const Scheduler* policy:multiDevice)
                    comparisons.push_back(runPolicy(*policy,g,ds,stage));
            }
        }
    }
    for (Run& extra : comparisons) runs.push_back(move(extra));
    return runs;
}
}

int runtimeCommand(int argc,wchar_t** argv);
int wmain(int argc,wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    bool demo=argc==1;
    try {
        if (argc>1 && (wstring(argv[1])==L"plan" || wstring(argv[1])==L"report"))
            return runtimeCommand(argc,argv);
        const wstring root=executableFolder();
        wstring input;
        bool configured=false;
        string hardware;
        Devices ds={{"A",2,8},{"B",1,3}};
        for (int i=1;i<argc;++i) {
            wstring arg=argv[i];
            if (arg==L"--no-open") continue;
            if (arg==L"--devices" || arg==L"--hardware") {
                if (configured || i+1>=argc) throw invalid_argument("只能提供一组设备或一个硬件配置文件");
                configured=true;
                wstring spec=argv[++i];
                if (arg==L"--devices") ds=parseDevices(utf8(spec));
                else {
                    hardware=readFile(spec);
                    ds=parseHardware(hardware);
                }
            }
            else if (input.empty() && arg.find(L"--")!=0) input=arg;
            else throw invalid_argument("用法 Scheduler.exe [--no-open] [--devices A:2:8,B:1:3 | --hardware file.cfg] [graph.txt]");
        }
        if (input.empty()) input=root+L"examples\\demo.txt";
        vector<string> removed;
        const string source=readFile(input);
        Graph graph=Graph::parse(source,removed);
        const auto stages=GraphOptimizer().run(graph,removed);
        const auto runs=experiment(stages,ds);
        ConsolePresenter().print(cout,stages,runs);
        const CostStudy study=selectGraph(graph,ds);
        if (study.winner>=0) {
            const Run& best=study.trials[study.winner];
            cout << "\n联合选择  " << study.variants[best.stage].title << "  " << best.policy
                 << "  " << best.result.latency << " ms\n";
            for (size_t i=0;i<best.result.tasks.size();++i) {
                const Task& t=best.result.tasks[i];
                cout << study.variants[best.stage].graph.nodes()[i].out.name << "\t"
                     << ds[t.device].name << "\t" << t.start << "\t" << t.end << '\n';
            }
        } else cout << "\n联合选择未找到可行排程\n";
        wstring folder=root+L"output",output=folder+L"\\report.html";
        if (!CreateDirectoryW(folder.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS)
            throw runtime_error("不能创建 output 目录");
        if (hardware.empty()) {
            ostringstream cfg;
            cfg << setprecision(17);
            for (const Device& d:ds)
                cfg << "DEVICE " << d.name << " " << d.speed << " " << d.capacity << " 0\n";
            hardware=cfg.str();
        }
        HtmlReporter reporter;
        const string json=reporter.data(stages,runs,study);
        const string html=reporter.render(json);
        SYSTEMTIME now;
        GetSystemTime(&now);
        wchar_t id[96];
        swprintf(id,96,L"\\run-%04d%02d%02dT%02d%02d%02d-%03dZ-%lu",
                 now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute,now.wSecond,
                 now.wMilliseconds,GetCurrentProcessId());
        const wstring archive=folder+id;
        if (!CreateDirectoryW(archive.c_str(),nullptr)) throw runtime_error("无法创建独立实验目录");
        writeFile(archive+L"\\graph.txt",source);
        writeFile(archive+L"\\hardware.cfg",hardware);
        writeFile(archive+L"\\result.json",json);
        writeFile(archive+L"\\report.html",html);
        writeFile(output,html);
        cout << "\n实验存档 " << utf8(archive) << '\n';
        cout << "\n报告已生成 " << utf8(output) << endl;
        if (demo && (INT_PTR)ShellExecuteW(nullptr,L"open",output.c_str(),nullptr,nullptr,SW_SHOWNORMAL)<=32)
            throw runtime_error("浏览器启动失败，请手动打开上面的报告");
        return 0;
    } catch (const exception& e) {
        cerr << "错误 " << e.what() << endl;
        if (demo) { cerr << "按回车退出"; cin.get(); }
        return 1;
    }
}
