#include "app/route_gpu.hpp"
#include "app/typed_gpu_device.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

namespace curved {
#ifdef _WIN32
namespace {
// Two frontiers share a buffer. One bit marks a changed destination for
// this vertex. Each dispatch consumes one half and writes only to the other.
// Integer minima make the final labels independent of warp/driver ordering.
constexpr auto kernels = R"(
StructuredBuffer<uint> offsets : register(t0);
StructuredBuffer<uint2> incoming : register(t1);
StructuredBuffer<uint> busy : register(t2);
RWStructuredBuffer<uint> costs : register(u0);
RWStructuredBuffer<uint> frontier : register(u1);
RWStructuredBuffer<uint> unfinished : register(u2);
uint nodes() {
    uint entries,stride;
    offsets.GetDimensions(entries,stride);
    return entries - 1;
}
groupshared uint changed[4];
void propagate(uint group, uint thread, uint n, uint src, uint dst) {
    uint groups=(n+127)/128;
    uint i,bits,begin,end,width=1,lane=0;
    if(group<groups) {
        i=group*128+thread;
        if(i>=n) return;
        begin=offsets[i]; end=offsets[i+1];
        if(end-begin>=busy[0])return;
        bits=frontier[src+i];
        if(!bits) return;
        frontier[src+i]=0;
    } else {
        // The final groups divide long adjacency lists into 32 lanes.
        // Only the leader consumes the changed mask. All four lists in
        // a group take the same barrier, including final padding lanes.
        uint list=thread/32;
        i=busy[1+4*(group-groups)+list];
        lane=thread%32;
        if(!lane) {
            uint active=0;
            if(i<n) {
                active=frontier[src+i];
                if(active)frontier[src+i]=0;
            }
            changed[list]=active;
        }
        GroupMemoryBarrierWithGroupSync();
        bits=changed[list];
        if(!bits || i>=n)return;
        begin=offsets[i];end=offsets[i+1];
        width=32;
    }
    [allow_uav_condition]
    while (bits!=0) {
        uint column=firstbitlow(bits);
        uint bit=1u<<column;
        bits&=bits-1;
        uint distance;
        InterlockedAdd(costs[column*n+i],0u,distance);
        [loop] for(uint j=begin+lane;j<end;j+=width) {
            uint2 edge=incoming[j];
            uint prior;
            uint next=distance+edge.y;
            InterlockedMin(costs[column*n+edge.x],next,prior);
            if(next<prior) InterlockedOr(frontier[dst+edge.x],bit);
        }
    }
}
[numthreads(128,1,1)] void evenStep(uint3 g:SV_GroupID,uint i:SV_GroupIndex) {
    uint n=nodes(); propagate(g.x,i,n,0,n);
}
[numthreads(128,1,1)] void oddStep(uint3 g:SV_GroupID,uint i:SV_GroupIndex) {
    uint n=nodes(); propagate(g.x,i,n,n,0);
}
[numthreads(128,1,1)] void remaining(uint3 id:SV_DispatchThreadID) {
    if (id.x<nodes() && frontier[id.x]!=0) InterlockedOr(unfinished[0],1);
}
)";

class DirectRoutes final : public route_field::Compute {
    using Cost = route_field::Cost;
    typed_device::Device gpu_{typed_device::Device::Access::Transferable};
    typed_device::Com<ID3D11ComputeShader> even_, odd_, check_;
    std::string name_;
    void download(ID3D11Buffer *data, ID3D11Buffer *staging, std::span<Cost> values) {
        auto *context = gpu_.context.get();
        context->CopyResource(staging, data);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        typed_device::checked(context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped), "Route cost download failed");
        std::memcpy(values.data(), mapped.pData, values.size_bytes());
        context->Unmap(staging, 0);
    }
  public:
    DirectRoutes() : even_(gpu_.compile(kernels, "evenStep")), odd_(gpu_.compile(kernels, "oddStep")),
                     check_(gpu_.compile(kernels, "remaining")) {
        const auto start = gpu_.name.rfind(" · ");
        name_ = "DirectCompute integer routes";
        if (start != std::string::npos) name_ += " / " + gpu_.name.substr(start + std::string_view(" · ").size());
    }
    std::string_view name() const override { return name_; }
    std::vector<Cost> solve(const route_field::Graph &graph) override {
        if (!graph.valid()) throw std::invalid_argument("Invalid GPU route field");
        const unsigned n = graph.size(), count = n * static_cast<unsigned>(graph.goals.size());
        std::vector<Cost> result(count, route_field::infinity), active(2 * n);
        for (unsigned i = 0; i < graph.goals.size(); ++i) {
            result[i * n + graph.goals[i]] = 0;
            active[graph.goals[i]] |= 1u << i;
        }
        if (graph.incoming.empty()) return result;
        // Hall, ramp and tunnel samples have hundreds of neighbours,
        // while ordinary outdoor cells have only a handful. Each high
        // degree node appears once. Round the list up to whole groups.
        constexpr unsigned threshold=24;
        const unsigned grid=(n+127)/128;
        std::vector<unsigned> busy{threshold};
        for(unsigned i=0;i<n;++i)
            if(graph.offsets[i+1]-graph.offsets[i]>=threshold)busy.push_back(i);
        while((busy.size()-1)%4)busy.push_back(n);
        if(grid+(busy.size()-1)/4>65535 || std::getenv("CURVED_SERIAL_ROUTE_KERNEL"))
            busy.assign(1,route_field::max_edges+1);
        const unsigned groups=grid+static_cast<unsigned>((busy.size()-1)/4);
        auto rows = gpu_.buffer(static_cast<unsigned>(busy.size()), 4, true, true, false);
        auto offsets = gpu_.buffer(n + 1, 4, true, true, false);
        auto incoming = gpu_.buffer(static_cast<unsigned>(graph.incoming.size()), 8, true, true, false);
        auto costs = gpu_.buffer(count, 4, true, false, true);
        auto frontier = gpu_.buffer(n * 2, 4, true, false, true);
        auto flag = gpu_.buffer(1, 4, true, false, true);
        auto status = gpu_.staging(4), output = gpu_.staging(count * 4);
        auto *ctx = gpu_.context.get();
        const auto upload = [&](const typed_device::Buffer &dst, const void *src) {
            ctx->UpdateSubresource(dst.data.get(), 0, nullptr, src, 0, 0);
        };
        upload(offsets, graph.offsets.data());
        upload(incoming, graph.incoming.data());
        upload(rows, busy.data());
        upload(costs, result.data());
        upload(frontier, active.data());
        std::array reads{offsets.read.get(), incoming.read.get(), rows.read.get()};
        std::array writes{costs.write.get(), frontier.write.get(), flag.write.get()};
        ctx->CSSetShaderResources(0, static_cast<UINT>(reads.size()), reads.data());
        ctx->CSSetUnorderedAccessViews(0, static_cast<UINT>(writes.size()), writes.data(), nullptr);
        struct Reset { ID3D11DeviceContext *ctx; ~Reset() { ctx->ClearState(); } } reset{ctx};
        const auto dispatch = [&](ID3D11ComputeShader *kernel) {
            ctx->CSSetShader(kernel, nullptr, 0);
            ctx->Dispatch(kernel == check_.get() ? grid : groups, 1, 1);
        };
        // Avoid a CPU fence per edge wave. Only an empty frontier permits
        // publication. A long chain or device failure uses the CPU fallback.
        const unsigned chunk = n > 8192 ? 96 : 24;
        const unsigned limit = std::min(2048U, n + 1);
        for (unsigned step = 0; step < limit; step += chunk) {
            for (unsigned j = 0; j < chunk; j += 2) {
                dispatch(even_.get());
                dispatch(odd_.get());
            }
            const UINT clear[4]{};
            ctx->ClearUnorderedAccessViewUint(flag.write.get(), clear);
            dispatch(check_.get());
            std::array<Cost,1> pending{1};
            download(flag.data.get(), status.get(), pending);
            if (!pending[0]) {
                download(costs.data.get(), output.get(), result);
                return result;
            }
        }
        throw std::runtime_error("GPU route field did not converge within the wave budget");
    }
};
} // namespace
#endif
std::unique_ptr<route_field::Compute> make_route_gpu(std::string &error) {
    error.clear();
#ifdef _WIN32
    try { return std::make_unique<DirectRoutes>(); }
    catch (const std::exception &e) { error = e.what(); }
#else
    error = "DirectCompute is unavailable on this platform";
#endif
    return {};
}

std::future<RouteDevice> load_route_device(bool enable) {
    if (!enable) return {};
    try {
        return std::async(std::launch::async, [] {
            const auto start = std::chrono::steady_clock::now();
            RouteDevice device;
            device.compute = make_route_gpu(device.error);
            if (device.compute) {
                // Drivers may link on first dispatch. Check the entire
                // compute and readback path while the scene is loading.
                const route_field::Graph probe{{0,0,1,3,3},{2,1},{{0,3},{1,2},{0,11}}};
                try {
                    route_field::Stats stats;
                    route_field::solve(probe, device.compute.get(), true, stats);
                } catch (const std::exception &e) {
                    device.error = e.what();
                    device.compute.reset();
                }
            }
            device.startup_seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            return device;
        });
    } catch (const std::system_error &) {
        return std::async(std::launch::deferred, [] {
            return RouteDevice{nullptr, "Could not start route device loader"};
        });
    }
}
} // namespace curved
