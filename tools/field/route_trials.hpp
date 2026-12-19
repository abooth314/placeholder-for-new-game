#pragma once
#include "app/route_gpu.hpp"
#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace curved::field_lab {
// Capture only in the validation executable. A run still pays for a single
// production solve. Repeat on its exact native graph after the timed setup,
// never in a real-time simulation or in a training worker.
class RouteTrials final : public route_field::Compute {
    route_field::Compute *backend_;
    route_field::Graph graph_;
  public:
    explicit RouteTrials(route_field::Compute *backend):backend_(backend) {}
    route_field::Compute *select(bool verify) {
        if(backend_ && verify && std::getenv("CURVED_PROFILE_ROUTE_FIELDS"))return this;
        return backend_;
    }
    std::string_view name() const override {return backend_->name();}
    std::vector<route_field::Cost> solve(const route_field::Graph &graph) override {
        auto values=backend_->solve(graph);
        graph_=graph;
        return values;
    }
    void measure() {
        if(!graph_.size())return;
        // Alternate solve order, including the integer certificate in GPU time.
        auto run=[&](route_field::Compute *device,route_field::Stats &stats){
            auto out=route_field::solve(graph_,device,false,stats);
            if(device && !stats.gpu_graphs)throw std::runtime_error(stats.fallback);
            return out;
        };
        for(unsigned i=0;i<8;++i) {
            route_field::Stats gpu,cpu;
            auto a=i%2?run(backend_,gpu):run(nullptr,cpu);
            auto b=i%2?run(nullptr,cpu):run(backend_,gpu);
            if(a!=b)throw std::runtime_error("Route timing changed shortest paths");
            std::cerr<<"route trial "<<i<<" costs "<<a.size()<<" gpu_ms "<<gpu.solve_seconds*1000
                     <<" cpu_ms "<<cpu.solve_seconds*1000<<'\n';
        }
        graph_={};
    }
};
} // namespace curved::field_lab
