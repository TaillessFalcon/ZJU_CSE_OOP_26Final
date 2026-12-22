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

class ConsolePresenter {
public:
    void print(std::ostream& out,const std::vector<Stage>&,const std::vector<Run>&) const;
};

class HtmlReporter {
public:
    std::string render(const std::vector<Stage>&,const std::vector<Run>&) const;
};
