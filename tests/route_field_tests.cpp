#include "app/route_gpu.hpp"
#include "sim/route_field.hpp"
#include "sim/route_landmarks.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace rf = curved::route_field;
namespace {
void check(bool ok, const char *message) { if (!ok) throw std::runtime_error(message); }
struct Failed final : rf::Compute {
    std::string_view name() const override { return "failure fixture"; }
    std::vector<rf::Cost> solve(const rf::Graph &) override { throw std::runtime_error("lost device"); }
};
struct Corrupt final : rf::Compute {
    unsigned index{};
    rf::Cost value{};
    std::string_view name() const override { return "invalid result fixture"; }
    std::vector<rf::Cost> solve(const rf::Graph &graph) override {
        auto d = rf::solve_cpu(graph);
        d[index] = value;
        return d;
    }
};

rf::Graph halls() {
    // Exercise both sides of the dispatch threshold, uneven row lengths,
    // multiple packed groups, a partial group, and a full goal bitmask.
    rf::Graph g;
    g.offsets.push_back(0);
    constexpr unsigned size=523;
    for(unsigned i=0;i<size;++i) {
        const unsigned links=i<17?23+i:i==size-1?size-1:1;
        for(unsigned j=1;j<=links;++j)
            g.incoming.push_back({(i+j)%size,1+(j*11+i*13)%99});
        g.offsets.push_back(static_cast<unsigned>(g.incoming.size()));
    }
    for(unsigned k=0;k<rf::max_goals;++k)g.goals.push_back(k?2*k:size-1);
    return g;
}

rf::Graph grid(unsigned w, unsigned h, unsigned goals) {
    rf::Graph g;
    g.offsets.push_back(0);
    for (unsigned i = 0; i < w * h; ++i) {
        // Broken diagonal corridors, obstacles and a one-way slope.
        auto edge = [&](unsigned neighbor,unsigned length) {
            if ((neighbor%47==6 && neighbor/w%7!=3) || neighbor%311==1) return;
            g.incoming.push_back({neighbor, length + ((i ^ (neighbor * 3)) % 27)});
        };
        if (i%w) edge(i-1,64);
        if (i%w+1<w) edge(i+1,64);
        if (i>=w) edge(i-w,66);
        if (i+w<w*h && i%19) edge(i+w,68);
        if (i%w && i>=w) edge(i-w-1,91);
        if (i%w+1<w && i+w<w*h) edge(i+w+1,91);
        g.offsets.push_back(static_cast<unsigned>(g.incoming.size()));
    }
    for (unsigned i = 0; i < goals; ++i) g.goals.push_back(i * (w*h-1) / std::max(1u,goals-1));
    return g;
}
}

int main(int argc,char **argv) try {
    const bool device = argc==2 && std::string_view(argv[1])=="--gpu";
    auto load = curved::load_route_device(device);
    auto ready = device ? load.get() : curved::RouteDevice{};
    auto compute = std::move(ready.compute);
    if (device && !compute) throw std::runtime_error(ready.error);
    rf::Stats stats;
    {
        const curved::h3::Space space;
        std::vector<curved::h3::Vec> points;
        for (int i=0;i<6;++i) points.push_back(space.offset(curved::h3::origin(),i,0.,0.));
        rf::Corridors previous;
        const std::vector<int> path{0,1,2,3,4};
        std::vector<std::pair<double,int>> links{{.5,4}};
        std::vector<unsigned char> expanded(points.size());
        expanded[1]=1;
        previous.remember(path,3,space,points);
        const auto tail=previous.suffix(1,3,4.,links,expanded);
        check(tail.size()==3 && tail[0]==2 && tail[2]==4,"Missing directed route suffix");
        check(previous.suffix(1,3,1.,links,expanded).empty(),"Excessive detour");
        check(previous.suffix(1,4,4.,links,expanded).empty(),"Wrong terrain component");
        expanded[2]=1;
        check(previous.suffix(1,3,4.,links,expanded).empty(),"Route joins its own prefix");
        expanded[2]=0;
        links.front().second=5;
        check(previous.suffix(1,3,4.,links,expanded).empty(),"Unconnected destination");
        const std::vector<int> other{0,2,3,5};
        for (int i=0;i<32;++i) previous.remember(other,3,space,points);
        check(previous.suffix(1,3,4.,links,expanded).empty(),"Stale path after ring reuse");
        previous={};
        check(previous.suffix(0,3,6.,links,expanded).empty(),"Invalidation retained old paths");
    }
    // Reverse CSR. 0 -> 1 -> 2 improves the direct edge. 3 -> 1 is
    // one-way. The last node is disconnected. Duplicate goals are legal.
    const rf::Graph example{{0,0,2,4,4,4},{2,0,2},{{0,2},{3,3},{1,3},{0,17}}};
    const std::vector<rf::Cost> answer{5,3,0,6,rf::infinity,0,rf::infinity,rf::infinity,rf::infinity,
                                     rf::infinity,5,3,0,6,rf::infinity};
    check(rf::solve_cpu(example)==answer,"Wrong direction, unreachable cost, duplicate goal or relaxation");
    {
        rf::Guide guide;
        guide.goals.resize(example.goals.size());
        guide.distances=answer;
        std::vector<std::pair<double,int>> ends{{.4,1}};
        const rf::Landmarks one(guide,ends);
        check(one.active() && one.estimate(0)==2 && one.estimate(3)==3 &&
              !one.estimate(2) && !one.estimate(4),"Directional goal estimate or unreachable landmark");
        ends.push_back({.1,3});
        check(!rf::Landmarks(guide,ends).estimate(0),"A second finish must lower the bound");
        ends.push_back({.1,4});
        check(!rf::Landmarks(guide,ends).active(),"Infinite landmark difference");
        ends={{1.,-1}};
        check(!rf::Landmarks(guide,ends).active(),"Negative finish index");
        auto graph=grid(29,23,8);
        guide.goals.resize(graph.goals.size());
        guide.distances=rf::solve_cpu(graph);
        graph.goals={8,31,522};
        const auto exact=rf::solve_cpu(graph);
        ends={{.6,8},{.1,31},{.3,522}};
        const rf::Landmarks many(guide,ends);
        unsigned useful=0;
        for (unsigned node=0;node<graph.size();++node) {
            const auto cost=many.estimate(node);
            useful+=cost>0;
            for (unsigned column=0;column<graph.goals.size();++column)
                check(cost<=exact[node+column*graph.size()],"Overestimated a reachable finish");
        }
        check(useful>100,"Directed landmarks did no work");
    }
    check(rf::solve(example, compute.get(), device, stats)==answer,"Incorrect accelerator labels");
    auto invalid=example;
    invalid.incoming[0].node=invalid.size();
    check(!invalid.valid(),"Out-of-domain node admitted");
    invalid=example;invalid.incoming[0].cost=0;
    check(!invalid.valid(),"Zero cost admitted");
    invalid=example;invalid.offsets[3]=0;
    check(!invalid.valid(),"Reversed row boundaries admitted");
    invalid=example;invalid.goals.assign(17,0);
    check(!invalid.valid(),"Invalid goal count admitted");
    Failed failed;
    rf::Stats rejected;
    check(rf::solve(example,&failed,false,rejected)==answer && !rejected.gpu_graphs &&
        rejected.fallback=="lost device","Device error did not preserve CPU routes");
    Corrupt corrupt;
    for (auto [index, value] : std::vector<std::pair<unsigned, rf::Cost>>{
             {0, 0}, {0, 4}, {0, 6}, {0, rf::infinity}, {2, 5}, {4, 16}, {11, rf::infinity + 1}}) {
        rf::Stats guard;
        corrupt.index = index;
        corrupt.value = value;
        check(rf::solve(example,&corrupt,false,guard)==answer && !guard.gpu_graphs && !guard.fallback.empty(),
              "A damaged device result escaped CPU validation");
    }
    for (auto graph : {halls(),grid(17,29,16),grid(137,91,1),grid(173,231,5),grid(201,193,12)}) {
        rf::Stats times;
        const auto result=rf::solve(graph,compute.get(),device,times);
        const auto cells=graph.goals.size()*graph.size();
        check(result.size()==cells && (!device || times.verified==cells),"Truncated or divergent grid");
        std::cout<<"Grid "<<graph.size()<<" x "<<graph.goals.size()<<" cells="<<cells
                 <<" solve_ms="<<1000*times.solve_seconds<<" cpu_reference_ms="<<1000*times.reference_seconds
                 <<" unreachable="<<std::count(result.begin(),result.end(),rf::infinity)<<'\n';
    }
    std::cout<<"Route field checks passed on "<<(device?stats.device:"CPU")<<'\n';
    return 0;
} catch(const std::exception &e) { std::cerr<<e.what()<<'\n';return 1; }
