#pragma once
#include "Optimizer.h"
#include "Scheduler.h"
#include <iosfwd>

struct Run {
    size_t stage;
    Devices devices;
    std::string policy;
    Plan plan;
    Result result;
};

struct CostStudy {
    std::vector<Stage> variants;
    std::vector<Run> trials; // stage 是候选图的位掩码
    int winner=-1;
};

class ConsolePresenter {
public:
    void print(std::ostream& out,const std::vector<Stage>&,const std::vector<Run>&) const;
};

class HtmlReporter {
public:
    std::string data(const std::vector<Stage>&,const std::vector<Run>&,const CostStudy&) const;
    std::string render(const std::string& json) const;
};
