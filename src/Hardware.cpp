#include "Simulator.h"
#include <sstream>
using namespace std;

Devices parseHardware(const string& text) {
    istringstream input(text.substr(text.compare(0,3,"\xEF\xBB\xBF")==0 ? 3 : 0));
    string line;
    Devices devices;
    map<string,int> index;
    set<string> flags;
    const set<string> types={"ADD","MUL","RELU","ADD_RELU"};
    bool live=false,contention=false;
    int number=0;
    while (getline(input,line)) {
        ++number;
        istringstream in(line.substr(0,line.find('#')));
        string cmd,a,b,extra;
        if (!(in>>cmd)) continue;
        auto invalid=[&](){
            ostringstream msg;
            msg<<"设备配置第 "<<number<<" 行无效或重复";
            return invalid_argument(msg.str());
        };
        if (!(in>>a)) throw invalid();
        if (cmd=="DEVICE") {
            Device d;
            d.name=a;
            if (index.count(a) || !(in>>d.speed>>d.capacity>>d.launch) ||
                d.speed<1e-6 || d.speed>1e6 || d.launch>1e6) throw invalid();
            index[a]=int(devices.size());
            devices.push_back(d);
        } else if (cmd=="MEMORY" || cmd=="CONTENTION") {
            if (!flags.insert(cmd).second) throw invalid();
            if (cmd=="MEMORY" && (a=="live" || a=="static")) live=a=="live";
            else if (cmd=="CONTENTION" && (a=="on" || a=="off")) contention=a=="on";
            else throw invalid();
        } else {
            if (!index.count(a) || !(in>>b)) throw invalid();
            Device& d=devices[index.at(a)];
            if (cmd=="BLOCK") {
                if (!types.count(b) || !d.blocked.insert(b).second) throw invalid();
            } else {
                double x;
                if (!(in>>x) || x<1e-6 || x>1e6) throw invalid();
                if (cmd=="TIME" && types.count(b) && d.times.emplace(b,x).second) {}
                else if (cmd=="LINK" && index.count(b) && d.links.emplace(b,x).second) {}
                else throw invalid();
            }
        }
        if (in>>extra) throw invalid();
    }
    for (Device& d:devices) {
        d.live=live;
        d.contended=contention;
    }
    validateDevices(devices);
    return devices;
}
