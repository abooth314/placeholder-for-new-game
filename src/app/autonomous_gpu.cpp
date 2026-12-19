#include "app/autonomous_gpu.hpp"
#include "app/autonomous_gpu_program.hpp"
#include "sim/limits.hpp"
#include <algorithm>
#include <cstring>
#include <map>
#include <mutex>
#include <numeric>
#include <stdexcept>
#include <string>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#endif

namespace curved {
#ifdef _WIN32
namespace {
using namespace combat_ai;
namespace graph = combat_ai::autonomous_graph;
template<class T> struct Release { void operator()(T *p) const { if(p) p->Release(); } };
template<class T> using Com=std::unique_ptr<T,Release<T>>;
void checked(HRESULT result,const char *where) { if(FAILED(result)) throw std::runtime_error(where); }
struct Library {
    HMODULE module;
    explicit Library(const wchar_t *name):module(LoadLibraryExW(name,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32)) {}
    ~Library() { if(module) FreeLibrary(module); }
    template<class T> T load(const char *name) {
        auto p=module?GetProcAddress(module,name):nullptr;
        if(!p) throw std::runtime_error(std::string("Could not load ")+name);
        return reinterpret_cast<T>(p);
    }
};
struct Buffer { Com<ID3D11Buffer> data; Com<ID3D11ShaderResourceView> read; Com<ID3D11UnorderedAccessView> write; };
struct Constants {
    unsigned begin=0,count=1,training=0,operation=0;
    unsigned weights=0,input=0,output=0,columns=0;
    unsigned rows=0,activation=0,first_weight=0,weight_count=0;
    unsigned step=0,role=0,shared_only=0,grokfast_mode=0;
    float rate=.0005f,ema_decay=grokfast_decay,ema_gain=grokfast_gain,reserved=0;
};
static_assert(sizeof(Constants)==80);
class AutonomousCompute final:public Compute {
  public:
    explicit AutonomousCompute(bool training) {
        const auto create=d3d_.load<decltype(&D3D11CreateDevice)>("D3D11CreateDevice");
        ID3D11Device *dev=nullptr; ID3D11DeviceContext *ctx=nullptr;
        constexpr D3D_FEATURE_LEVEL level=D3D_FEATURE_LEVEL_11_0;
        bool created=false;
        Library dxgi(L"dxgi.dll");
        const auto make=dxgi.load<decltype(&CreateDXGIFactory1)>("CreateDXGIFactory1");
        IDXGIFactory6 *raw_factory=nullptr;
        if(SUCCEEDED(make(__uuidof(IDXGIFactory6),reinterpret_cast<void **>(&raw_factory)))) {
            Com<IDXGIFactory6> factory(raw_factory);
            for(unsigned i=0;!created;++i) {
                IDXGIAdapter1 *raw=nullptr;
                if(FAILED(factory->EnumAdapterByGpuPreference(i,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                    __uuidof(IDXGIAdapter1),reinterpret_cast<void **>(&raw)))) break;
                Com<IDXGIAdapter1> adapter(raw); DXGI_ADAPTER_DESC1 info{};
                adapter->GetDesc1(&info);
                if((info.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)==0 && SUCCEEDED(create(adapter.get(),D3D_DRIVER_TYPE_UNKNOWN,
                    nullptr,D3D11_CREATE_DEVICE_SINGLETHREADED,&level,1,D3D11_SDK_VERSION,&dev,nullptr,&ctx))) created=true;
            }
        }
        if(!created) checked(create(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_SINGLETHREADED,
            &level,1,D3D11_SDK_VERSION,&dev,nullptr,&ctx),"Autonomous DirectCompute device creation failed");
        device_.reset(dev); context_.reset(ctx);
        name_=adapter_name();
        source_=autonomous_gpu_detail::shader_source();
        dense_=compile("Dense"); forward_=compile("Forward"); attention_=compile("AttentionRead");
        inference_done_=query();
        D3D11_BUFFER_DESC desc{}; desc.ByteWidth=sizeof(Constants); desc.Usage=D3D11_USAGE_DEFAULT;desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        ID3D11Buffer *raw=nullptr; checked(device_->CreateBuffer(&desc,nullptr,&raw),"Autonomous constant buffer failed"); constants_.reset(raw);
        if(training) prepare_training();
    }
    bool submit_inference(std::span<const ModelBank>,std::span<const NetworkInput>) override { return false; }
    Poll read_inference(std::span<NetworkOutput>) override { return Poll::Failed; }
    bool submit_training(const Weights &,const Weights &,std::span<const Sequence>) override { return false; }
    Poll read_training(Weights &) override { return Poll::Failed; }
    std::string_view device() const override { return name_; }
    void configure_autonomous_training(bool shared,bool grokfast) override {
        if(training_busy_ || !averages_.empty()) throw std::logic_error("Autonomous training configuration is already in use");
        shared_=shared;grokfast_=grokfast;
    }
    void prepare_training() override {
        if(train_ready_) return;
        dense_back_=compile("DenseBack"); backward_=compile("Backward"); attention_back_=compile("AttentionBack");
        actor_critic_=compile("ActorCritic"); update_=compile("Update"); copy_shared_=compile("CopyShared");
        train_inputs_=buffer(graph::input_floats,4,false,true,false);
        replay_=buffer(autonomous_sequence_steps*graph::replay_floats,4,false,true,false);
        train_weights_=buffer(AutonomousLayout::parameters,8,true,true,false);
        candidate_=buffer(AutonomousLayout::parameters,8,true,true,true);
        train_nodes_=buffer(autonomous_sequence_steps*graph::Nodes,8,true,false,true);
        gradients_=buffer(autonomous_sequence_steps*graph::Nodes,8,true,false,true);
        candidate_read_=staging(2*AutonomousLayout::parameters*sizeof(float));
        training_output_=buffer(autonomous_training_metrics,4,false,false,true);
        training_output_read_=staging(autonomous_training_metrics*sizeof(float));
        training_done_=query();train_ready_=true;
    }
    bool submit_autonomous_inference(std::span<const ModelBank> banks,std::span<const AutonomousInput> input) override {
        if(inference_busy_ || input.empty() || input.size()>limits::actors) return false;
        try {
            ++inference_serial_;
            if(input.size()>inference_capacity_ || (inference_capacity_>8 && input.size()<inference_capacity_/4)) {
                inference_capacity_=8;
                while(inference_capacity_<input.size()) inference_capacity_*=2;
                inputs_=buffer(inference_capacity_*graph::input_floats,4,false,true,false);
                nodes_=buffer(inference_capacity_*graph::Nodes,8,true,false,true);
                output_=buffer(inference_capacity_*graph::output_floats,4,false,false,true);
                output_read_=staging(inference_capacity_*sizeof(AutonomousOutput));
            }
            // Decisions are staggered across pilots/classes. Retain a short
            // working set across submissions rather than retiring other active
            // classes on each tick and uploading their weights again next tick.
            std::vector<Resident> spare;
            for(auto it=resident_.begin();it!=resident_.end();) {
                if(!(training_busy_ && it->first==train_role_) && inference_serial_-it->second.last_used>16) {
                    spare.push_back(std::move(it->second));it=resident_.erase(it);
                } else ++it;
            }
            order_.resize(input.size()); std::iota(order_.begin(),order_.end(),0U);
            std::stable_sort(order_.begin(),order_.end(),[&](auto a,auto b) { return input[a].model<input[b].model; });
            std::vector<AutonomousInput> packed;packed.reserve(input.size());
            for(auto i:order_) packed.push_back(input[i]);
            const D3D11_BOX input_used{0,0,0,static_cast<UINT>(packed.size()*sizeof(AutonomousInput)),1,1};
            context_->UpdateSubresource(inputs_.data.get(),0,&input_used,packed.data(),0,0);
            for(unsigned begin=0;begin<packed.size();) {
                const unsigned key=packed[begin].model,bank=key/classes,role=key%classes;
                if(bank>=banks.size() || !banks[bank].expanded) return false;
                auto &resident=resident_[key];
                if(!resident.weights.data && !spare.empty()) {
                    resident=std::move(spare.back());spare.pop_back();resident.valid=false;
                }
                if(!resident.weights.data) resident.weights=buffer(AutonomousLayout::parameters,8,true,true,true);
                resident.last_used=inference_serial_;
                if(!resident.valid || resident.revision!=banks[bank].revision || banks[bank].revision==~std::uint64_t{0}) {
                    context_->UpdateSubresource(resident.weights.data.get(),0,nullptr,(*banks[bank].expanded)[role].data(),0,0);
                    resident.revision=banks[bank].revision;
                    resident.valid=true;
                }
                unsigned end=begin+1;while(end<packed.size() && packed[end].model==key) ++end;
                for(unsigned part=begin;part<end;part+=32) {
                    Constants c;c.begin=part;c.count=std::min(32U,end-part);
                    run_forward(c,resident.weights,false);
                }
                begin=end;
            }
            const D3D11_BOX used{0,0,0,static_cast<UINT>(input.size_bytes()/sizeof(AutonomousInput)*sizeof(AutonomousOutput)),1,1};
            context_->CopySubresourceRegion(output_read_.get(),0,0,0,0,output_.data.get(),0,&used);
            context_->End(inference_done_.get());context_->Flush();inference_busy_=true;
            return true;
        } catch(const std::exception &) { return false; }
    }
    Poll read_autonomous_inference(std::span<AutonomousOutput> out) override {
        if(!inference_busy_ || out.size()!=order_.size()) return Poll::Failed;
        std::vector<AutonomousOutput> packed(out.size());
        const auto result=read(inference_done_.get(),output_read_.get(),std::as_writable_bytes(std::span(packed)));
        if(result==Poll::Ready) for(unsigned i=0;i<out.size();++i) {
            // This backend owns only the legacy prefix of the shared transport.
            // New-family state and metadata must never inherit unwritten UAV bytes.
            std::fill(packed[i].memory.begin()+autonomous_memory_floats,packed[i].memory.end(),0.f);
            packed[i].request_logits.fill(0.f);packed[i].clock_periods.fill(0.f);packed[i].clock_openness.fill(0.f);
            packed[i].typed_clocked=false;out[order_[i]]=packed[i];
        }
        inference_busy_=result==Poll::Busy;
        return result;
    }
    bool submit_autonomous_training(std::span<const float> weights,const AutonomousSequence &sequence,unsigned role,
                                    std::uint64_t revision) override {
        if(training_busy_ || weights.size()!=2*AutonomousLayout::parameters || role>=classes) return false;
        prepare_training();
        auto &resident=resident_[role];
        if(!resident.weights.data) resident.weights=buffer(AutonomousLayout::parameters,8,true,true,true);
        if(!resident.valid || resident.revision!=revision || revision==~std::uint64_t{0}) {
            context_->UpdateSubresource(resident.weights.data.get(),0,nullptr,weights.data(),0,0);resident.revision=revision;resident.valid=true;
        }
        context_->CopyResource(train_weights_.data.get(),resident.weights.data.get());
        context_->CopyResource(candidate_.data.get(),train_weights_.data.get());
        if(grokfast_) {
            auto &average=averages_[role];
            if(!average.data) {
                average=buffer(AutonomousLayout::parameters,8,true,true,true);
                const UINT zero[4]{};context_->ClearUnorderedAccessViewUint(average.write.get(),zero);
            }
            if(!candidate_average_.data) candidate_average_=buffer(AutonomousLayout::parameters,8,true,false,true);
            context_->CopyResource(candidate_average_.data.get(),average.data.get());
        }
        context_->UpdateSubresource(replay_.data.get(),0,nullptr,sequence.steps.data(),0,0);
        for(unsigned i=0;i<sequence.steps.size();++i) train_active_[i]=sequence.steps[i].active!=0;
        AutonomousInput initial;initial.memory=sequence.initial_memory;
        context_->UpdateSubresource(train_inputs_.data.get(),0,nullptr,&initial,0,0);
        const UINT zero[4]{};context_->ClearUnorderedAccessViewUint(gradients_.write.get(),zero);
        context_->ClearUnorderedAccessViewUint(train_nodes_.write.get(),zero);
        train_phase_=0;train_frame_=0;train_layer_=0;train_weight_=0;train_role_=role;
        last_diagnostics_={};
        training_busy_=true;chunk_pending_=false;
        schedule_chunk();
        return true;
    }
    Poll read_autonomous_training(std::span<float> result) override {
        if(!training_busy_ || result.size()!=2*AutonomousLayout::parameters) return Poll::Failed;
        if(chunk_pending_) {
            const auto state=context_->GetData(training_done_.get(),nullptr,0,D3D11_ASYNC_GETDATA_DONOTFLUSH);
            if(state==S_FALSE) return Poll::Busy;
            if(FAILED(state)) { training_busy_=false;return Poll::Failed; }
            chunk_pending_=false;
        }
        if(train_phase_==4) {
            const auto state=read(training_done_.get(),candidate_read_.get(),std::as_writable_bytes(result));
            if(state==Poll::Ready) {
                const auto observed=read(training_done_.get(),training_output_read_.get(),std::as_writable_bytes(std::span(last_diagnostics_.values)));
                last_diagnostics_.valid=observed==Poll::Ready && (last_diagnostics_.values[AutoTrainSteps]+last_diagnostics_.values[AutoTrainDemonstrationSteps])>0 &&
                    std::ranges::all_of(last_diagnostics_.values,[](float value){return std::isfinite(value);});
            }
            if(state!=Poll::Busy) training_busy_=false;
            return state;
        }
        schedule_chunk();return Poll::Busy;
    }
    AutonomousTrainingDiagnostics autonomous_training_diagnostics() const override {return last_diagnostics_;}
    bool read_autonomous_average(unsigned role,std::span<float> out) override {
        if(training_busy_ || out.size()!=2*AutonomousLayout::parameters || !averages_.contains(role)) return false;
        return read_bank(averages_.at(role),out);
    }
    bool read_autonomous_weights(unsigned role,std::span<float> out) override {
        if(training_busy_ || out.size()!=2*AutonomousLayout::parameters || !resident_.contains(role)) return false;
        return read_bank(resident_.at(role).weights,out);
    }
  private:
    bool read_bank(const Buffer &bank,std::span<float> out) {
        auto copy=staging(out.size_bytes());
        context_->CopyResource(copy.get(),bank.data.get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if(FAILED(context_->Map(copy.get(),0,D3D11_MAP_READ,0,&mapped))) return false;
        std::memcpy(out.data(),mapped.pData,out.size_bytes());context_->Unmap(copy.get(),0);return true;
    }
  public:
    unsigned autonomous_inference_capacity() const override { return inference_capacity_; }
    unsigned autonomous_resident_banks() const override { return static_cast<unsigned>(resident_.size()); }
    std::uint64_t autonomous_allocated_bytes() const override {
        std::uint64_t total=0;
        const auto add=[&](ID3D11Buffer *value) { if(value) { D3D11_BUFFER_DESC desc{};value->GetDesc(&desc);total+=desc.ByteWidth; } };
        for(const auto *value:{&inputs_,&nodes_,&output_,&train_inputs_,&replay_,&train_weights_,&candidate_,&train_nodes_,&gradients_,&training_output_}) add(value->data.get());
        for(auto *value:{output_read_.get(),candidate_read_.get(),training_output_read_.get(),constants_.get()}) add(value);
        for(const auto &[key,value]:resident_) add(value.weights.data.get());
        add(candidate_average_.data.get());
        for(const auto &[key,value]:averages_) add(value.data.get());
        return total;
    }
    void commit_autonomous_update(std::uint64_t revision) override {
        if(grokfast_) {
            context_->CopyResource(averages_.at(train_role_).data.get(),candidate_average_.data.get());
            averaged_[train_role_]=true;
        }
        Constants c;c.shared_only=1;
        for(auto &[key,resident]:resident_) {
            if(key>=classes) continue;
            if(key==train_role_) context_->CopyResource(resident.weights.data.get(),candidate_.data.get());
            else if(shared_) {
                dispatch(copy_shared_.get(),(AutonomousLayout::parameters+127)/128,c,candidate_,false,&resident.weights);
            }
            else continue;
            resident.revision=revision;
        }
    }
  private:
    struct Resident { Buffer weights;std::uint64_t revision=0,last_used=0;bool valid=false; };
    Buffer buffer(unsigned count,unsigned stride,bool structured,bool srv,bool uav) {
        D3D11_BUFFER_DESC desc{};desc.ByteWidth=count*stride;desc.Usage=D3D11_USAGE_DEFAULT;
        desc.BindFlags=(srv?D3D11_BIND_SHADER_RESOURCE:0)|(uav?D3D11_BIND_UNORDERED_ACCESS:0);
        if(structured) { desc.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;desc.StructureByteStride=stride; }
        ID3D11Buffer *raw=nullptr;checked(device_->CreateBuffer(&desc,nullptr,&raw),"Autonomous GPU allocation failed");
        Buffer result;result.data.reset(raw);
        if(srv) {
            D3D11_SHADER_RESOURCE_VIEW_DESC view{};view.Format=structured?DXGI_FORMAT_UNKNOWN:DXGI_FORMAT_R32_FLOAT;
            view.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;view.Buffer.NumElements=count;
            ID3D11ShaderResourceView *p=nullptr;checked(device_->CreateShaderResourceView(raw,&view,&p),"Autonomous SRV failed");result.read.reset(p);
        }
        if(uav) {
            D3D11_UNORDERED_ACCESS_VIEW_DESC view{};view.Format=structured?DXGI_FORMAT_UNKNOWN:DXGI_FORMAT_R32_FLOAT;
            view.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;view.Buffer.NumElements=count;
            ID3D11UnorderedAccessView *p=nullptr;checked(device_->CreateUnorderedAccessView(raw,&view,&p),"Autonomous UAV failed");result.write.reset(p);
        }
        return result;
    }
    Com<ID3D11Buffer> staging(unsigned bytes) {
        D3D11_BUFFER_DESC desc{};desc.ByteWidth=bytes;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ID3D11Buffer *raw=nullptr;checked(device_->CreateBuffer(&desc,nullptr,&raw),"Autonomous readback allocation failed");return Com<ID3D11Buffer>(raw);
    }
    Com<ID3D11Query> query() {
        D3D11_QUERY_DESC desc{D3D11_QUERY_EVENT,0};ID3D11Query *raw=nullptr;
        checked(device_->CreateQuery(&desc,&raw),"Autonomous GPU fence creation failed");return Com<ID3D11Query>(raw);
    }
    std::string adapter_name() {
        IDXGIDevice *raw=nullptr;checked(device_->QueryInterface(__uuidof(IDXGIDevice),reinterpret_cast<void **>(&raw)),"Autonomous adapter query failed");
        Com<IDXGIDevice> dxgi(raw);IDXGIAdapter *a=nullptr;checked(dxgi->GetAdapter(&a),"Autonomous adapter unavailable");Com<IDXGIAdapter> adapter(a);
        DXGI_ADAPTER_DESC desc{};adapter->GetDesc(&desc);char name[256]{};
        WideCharToMultiByte(CP_UTF8,0,desc.Description,-1,name,sizeof(name),nullptr,nullptr);
        return std::string("DirectCompute autonomous FP32 complex · ")+name;
    }
    Com<ID3D11ComputeShader> compile(const char *entry) {
        static std::mutex cache_mutex;
        static std::map<std::string,std::vector<std::byte>,std::less<>> cache;
        const std::lock_guard lock(cache_mutex);
        if(const auto found=cache.find(entry);found!=cache.end()) {
            ID3D11ComputeShader *raw=nullptr;
            checked(device_->CreateComputeShader(found->second.data(),found->second.size(),nullptr,&raw),"Cached autonomous shader creation failed");
            return Com<ID3D11ComputeShader>(raw);
        }
        const auto compiler=compiler_.load<decltype(&D3DCompile)>("D3DCompile");ID3DBlob *binary=nullptr,*errors=nullptr;
        const auto status=compiler(source_.data(),source_.size(),"autonomous-policy",nullptr,nullptr,entry,"cs_5_0",
            D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&binary,&errors);
        Com<ID3DBlob> error(errors),code(binary);
        if(FAILED(status)) throw std::runtime_error(std::string("Autonomous shader ")+entry+": "+
            (error?std::string(static_cast<const char *>(error->GetBufferPointer()),error->GetBufferSize()):"compile failed"));
        ID3D11ComputeShader *raw=nullptr;checked(device_->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&raw),"Autonomous shader creation failed");
        const auto bytes=std::span(static_cast<const std::byte *>(code->GetBufferPointer()),code->GetBufferSize());
        cache.emplace(entry,std::vector<std::byte>(bytes.begin(),bytes.end()));
        return Com<ID3D11ComputeShader>(raw);
    }
    void dispatch(ID3D11ComputeShader *shader,unsigned groups,const Constants &c,const Buffer &weights,bool training,Buffer *candidate=nullptr) {
        context_->UpdateSubresource(constants_.get(),0,nullptr,&c,0,0);auto *cb=constants_.get();context_->CSSetConstantBuffers(0,1,&cb);
        std::array<ID3D11ShaderResourceView *,4> srvs{training?train_inputs_.read.get():inputs_.read.get(),weights.read.get(),training?replay_.read.get():nullptr,
            training && grokfast_?averages_.at(train_role_).read.get():nullptr};
        std::array<ID3D11UnorderedAccessView *,5> uavs{training?train_nodes_.write.get():nodes_.write.get(),training?gradients_.write.get():nullptr,
            candidate?candidate->write.get():nullptr,training?training_output_.write.get():output_.write.get(),
            training && grokfast_?candidate_average_.write.get():nullptr};
        context_->CSSetShader(shader,nullptr,0);context_->CSSetShaderResources(0,srvs.size(),srvs.data());
        context_->CSSetUnorderedAccessViews(0,uavs.size(),uavs.data(),nullptr);context_->Dispatch(groups,1,1);
        srvs.fill(nullptr);uavs.fill(nullptr);context_->CSSetShaderResources(0,srvs.size(),srvs.data());context_->CSSetUnorderedAccessViews(0,uavs.size(),uavs.data(),nullptr);
    }
    void dense(Constants c,unsigned layer,const Buffer &weights,bool training,bool back=false) {
        const auto &l=graph::layers[layer];c.weights=l.weights;c.input=l.input;c.output=l.output;c.columns=l.columns;c.rows=l.rows;c.activation=l.activation;
        dispatch(back?dense_back_.get():dense_.get(),c.count*(back?l.columns:l.rows),c,weights,training);
    }
    void forward(Constants c,unsigned op,unsigned rows,const Buffer &weights,bool training) {
        c.operation=op;c.rows=rows;dispatch(forward_.get(),(rows*c.count+63)/64,c,weights,training);
    }
    void backward(Constants c,unsigned op,unsigned rows) {
        c.operation=op;c.rows=rows;dispatch(backward_.get(),(rows+63)/64,c,train_weights_,true);
    }
    void run_forward(Constants c,const Buffer &weights,bool training) {
        c.training=training;
        forward(c,0,128,weights,training);dense(c,0,weights,training);dense(c,1,weights,training);
        dispatch(attention_.get(),c.count*4,c,weights,training);
        for(unsigned i=2;i<6;++i) dense(c,i,weights,training);
        forward(c,1,512,weights,training);dense(c,6,weights,training);dense(c,7,weights,training);
        forward(c,2,768,weights,training);dense(c,8,weights,training);forward(c,3,384,weights,training);
        forward(c,4,1024,weights,training);dense(c,9,weights,training);forward(c,5,256,weights,training);
        forward(c,6,1024,weights,training);dense(c,10,weights,training);dense(c,11,weights,training);
        forward(c,7,1408,weights,training);dense(c,12,weights,training);forward(c,8,384,weights,training);
        dense(c,13,weights,training);dense(c,14,weights,training);forward(c,9,130,weights,training);
        if(!training) forward(c,10,640,weights,false);
    }
    void run_backward(unsigned frame) {
        Constants c;c.begin=frame;c.training=1;
        backward(c,0,66);dense(c,14,train_weights_,true,true);dense(c,13,train_weights_,true,true);
        backward(c,1,384);dense(c,12,train_weights_,true,true);backward(c,2,1408);
        dense(c,11,train_weights_,true,true);dense(c,10,train_weights_,true,true);backward(c,3,1024);
        backward(c,4,256);dense(c,9,train_weights_,true,true);backward(c,5,1024);
        backward(c,6,384);dense(c,8,train_weights_,true,true);backward(c,7,768);
        dense(c,7,train_weights_,true,true);dense(c,6,train_weights_,true,true);backward(c,8,512);
        for(unsigned i=2;i<6;++i) dense(c,i,train_weights_,true,true);
        dispatch(attention_back_.get(),4,c,train_weights_,true);dense(c,1,train_weights_,true,true);
    }
    void schedule_chunk() {
        Constants c;c.training=1;c.grokfast_mode=grokfast_?(averaged_[train_role_]?2:1):0;
        if(train_phase_==0) {
            c.begin=train_frame_;run_forward(c,train_weights_,true);
            if(++train_frame_==autonomous_sequence_steps) { train_phase_=1;train_frame_=autonomous_burn_in+autonomous_learn_steps-1; }
        } else if(train_phase_==1) {
            dispatch(actor_critic_.get(),1,c,train_weights_,true);train_phase_=2;
        } else if(train_phase_==2) {
            if(train_active_[train_frame_]) run_backward(train_frame_);
            if(train_frame_--==autonomous_burn_in) train_phase_=3;
        } else if(train_phase_==3) {
            const auto &l=graph::layers[train_layer_];c.weights=l.weights;c.input=l.input;c.output=l.output;
            c.columns=l.columns;c.rows=l.rows;c.activation=l.activation;c.first_weight=train_weight_;c.weight_count=l.rows*(l.columns+1);
            constexpr unsigned slice=32768;
            const unsigned count=std::min(slice,c.weight_count-train_weight_);
            dispatch(update_.get(),(count+127)/128,c,train_weights_,true,&candidate_);
            train_weight_+=count;
            if(train_weight_==c.weight_count) { train_weight_=0;if(++train_layer_==graph::layers.size()) {
                context_->CopyResource(candidate_read_.get(),candidate_.data.get());train_phase_=4;
                context_->CopyResource(training_output_read_.get(),training_output_.data.get());
            } }
        }
        context_->End(training_done_.get());context_->Flush();chunk_pending_=true;
    }
    Poll read(ID3D11Query *query,ID3D11Buffer *buffer,std::span<std::byte> output) {
        const auto ready=context_->GetData(query,nullptr,0,D3D11_ASYNC_GETDATA_DONOTFLUSH);
        if(ready==S_FALSE) return Poll::Busy;if(FAILED(ready)) return Poll::Failed;
        D3D11_MAPPED_SUBRESOURCE mapped{};
        const auto status=context_->Map(buffer,0,D3D11_MAP_READ,D3D11_MAP_FLAG_DO_NOT_WAIT,&mapped);
        if(status==DXGI_ERROR_WAS_STILL_DRAWING) return Poll::Busy;if(FAILED(status)) return Poll::Failed;
        std::memcpy(output.data(),mapped.pData,output.size());context_->Unmap(buffer,0);return Poll::Ready;
    }
    Library d3d_{L"d3d11.dll"},compiler_{L"d3dcompiler_47.dll"};
    Com<ID3D11Device> device_;Com<ID3D11DeviceContext> context_;
    Com<ID3D11Buffer> constants_,output_read_,candidate_read_,training_output_read_;
    Com<ID3D11Query> inference_done_,training_done_;
    Com<ID3D11ComputeShader> dense_,forward_,attention_,dense_back_,backward_,attention_back_,actor_critic_,update_,copy_shared_;
    Buffer inputs_,nodes_,output_,train_inputs_,replay_,train_weights_,candidate_,train_nodes_,gradients_,training_output_;
    AutonomousTrainingDiagnostics last_diagnostics_{};
    std::map<unsigned,Resident> resident_;
    std::map<unsigned,Buffer> averages_;
    Buffer candidate_average_;
    std::array<bool,classes> averaged_{};
    std::vector<unsigned> order_;
    std::array<bool,autonomous_sequence_steps> train_active_{};
    std::string source_,name_;
    unsigned train_phase_=0,train_frame_=0,train_layer_=0,train_weight_=0,train_role_=0;
    unsigned inference_capacity_=0;
    std::uint64_t inference_serial_=0;
    bool shared_=true,grokfast_=false;
    bool train_ready_=false,inference_busy_=false,training_busy_=false,chunk_pending_=false;
};
}
#endif
std::unique_ptr<combat_ai::Compute> make_autonomous_gpu(std::string &error,bool training) {
#ifdef _WIN32
    try { return std::make_unique<AutonomousCompute>(training); }
    catch(const std::exception &failure) { error=failure.what(); }
#else
    (void)training;error="Autonomous DirectCompute is unavailable on this platform";
#endif
    return {};
}
}
