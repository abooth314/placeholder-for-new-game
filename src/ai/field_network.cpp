#include "ai/field_network.hpp"
#include <bit>
#include <fstream>
#include <numbers>
#include <stdexcept>
#include <string>

namespace curved::combat_ai::field {
namespace {
float sigmoid(float z) { return 1.f/(1.f+std::exp(-z)); }
float radial(float a,float b) {
    const float r=std::sqrt(a*a+b*b+1.e-12f);
    return std::tanh(r)/r;
}
}
Vec<3> History::step(const Vec<8> &facts,const AutonomousMemory &prior,AutonomousOutput &output) const {
    // Store hidden then cell in pairs of interleaved complex components per
    // stage. Clear unused slots, including the separate plan feedback
    // which the pilot writes after choosing this decision.
    auto &next=output.memory;
    next.fill(0);
    Vec<16> x=silu(input(facts));
    Vec<48> all{};
    for(unsigned stage=0;stage<3;++stage) {
        float openness=1;
        if(stage) {
            const unsigned i=stage-1;
            const float period=2+30*sigmoid(theta[i]);
            const auto j=next.size()-2+i;
            const float p=prior[j]+1/period;
            const float phase=p-std::floor(p);
            next[j]=phase;
            const float v=.5f+.5f*std::cos(2*std::numbers::pi_v<float>*phase);
            openness=.1f+.9f*v*v;
            output.clock_periods[i]=period;
            output.clock_openness[i]=openness;
            x=silu(hidden[i](x));
        }
        const unsigned h=stage*32,c=h+16;
        Vec<32> values{};
        std::copy(x.begin(),x.end(),values.begin());
        std::copy_n(prior.begin()+h,16,values.begin()+16);
        const auto g=cells[stage](values);
        for(unsigned k=0;k<8;++k) {
            const unsigned j=2*k;
            const float write=sigmoid(g[k])*radial(g[24+j],g[25+j]),keep=sigmoid(g[8+k]);
            const float a=keep*prior[c+j]+write*g[24+j],b=keep*prior[c+j+1]+write*g[25+j];
            const float expose=sigmoid(g[16+k])*radial(a,b);
            for(unsigned lane=0;lane<2;++lane) {
                const unsigned l=j+lane;
                const float candidate=lane?b:a;
                next[c+l]=prior[c+l]+openness*(candidate-prior[c+l]);
                x[l]=next[h+l]=prior[h+l]+openness*(expose*candidate-prior[h+l]);
            }
        }
        std::copy(x.begin(),x.end(),all.begin()+stage*16);
    }
    auto result=out(silu(fuse(all)));
    for(auto &v:result) v=std::tanh(v);
    return result;
}

std::uint64_t parameter_digest(const Weights &weights) {
    std::uint64_t hash=14695981039346656037ULL;
    for(auto byte:std::as_bytes(std::span(&weights,1)))
        hash=(hash^std::to_integer<unsigned char>(byte))*1099511628211ULL;
    return hash;
}

std::shared_ptr<const Bank> Bank::load(const std::filesystem::path &file,unsigned role) {
    std::ifstream in(file,std::ios::binary);
    if (!in) throw std::runtime_error("Cannot open Field bank for role "+std::to_string(role)+": "+file.string());
    return read(in,role);
}
std::shared_ptr<const Bank> Bank::read(std::istream &in,unsigned role) {
    struct Header {
        char magic[8];
        std::uint32_t schema,role,seed,count;
        std::uint64_t hash;
    } h{};
    static_assert(sizeof(h)==32 && std::endian::native==std::endian::little);
    const auto fail=[&](const char *why) {
        throw std::runtime_error(std::string("Field role ")+std::to_string(role)+" "+why);
    };
    if(std::ranges::find(roles,role)==std::end(roles)) fail("is outside the trained roster");
    if(!in.read(reinterpret_cast<char *>(&h),sizeof(h)) ||
       std::string_view(h.magic,8)!="AHFIELD1" || h.schema!=version || h.role!=role ||
       h.count!=sizeof(Weights)/sizeof(float)) fail("bank header, role, or graph mismatch");
    auto bank=std::make_shared<Bank>();
    auto bytes=std::as_writable_bytes(std::span(&bank->weights,1));
    if(!in.read(reinterpret_cast<char *>(bytes.data()),bytes.size()) || in.peek()!=std::char_traits<char>::eof() || in.bad())
        fail("bank length mismatch");
    const auto hash=parameter_digest(bank->weights);
    if(hash!=h.hash) fail("payload differs from recorded digest");
    for(std::size_t i=0;i<bytes.size();i+=4) {
        std::array<std::byte,4> bits{};
        std::copy_n(bytes.begin()+i,4,bits.begin());
        const float v=std::bit_cast<float>(bits);
        if(!std::isfinite(v) || std::abs(v)>64) fail("invalid coefficient");
    }
    bank->role=h.role;bank->seed=h.seed;bank->digest=hash;
    return bank;
}
} // namespace curved::combat_ai::field
