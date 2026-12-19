#include "app/typed_gpu.hpp"
#include "ai/typed_io.hpp"
#include "app/typed_gpu_program.hpp"
#include "app/typed_gpu_device.hpp"
#include "sim/limits.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <numeric>

namespace curved {
#ifdef _WIN32
namespace {
using namespace combat_ai;
using namespace typed_device;
namespace program=typed_gpu_detail;
using Constants=program::Constants;
class TypedCompute final:public TypedLabCompute {
  public:
    explicit TypedCompute(bool training,TypedGradientFilter filter,TypedClockMode clock_mode,TypedActivation dense_activation,const TypedGraph &graph=typed_graph,std::uint32_t activation_mask=0,TypedLabOptions options={},bool lab_controls=false):graph_(graph),frozen_real_head_rows_(options.frozen_real_head_rows),frozen_final_dense_tail_rows_(options.frozen_final_dense_tail_rows),filter_(filter),clock_mode_(clock_mode),input_view_(options.input_view),center_heads_(options.center_heads),bow_only_(options.bow_only),lab_controls_(lab_controls) {
        if((filter.component!=TypedGradientComponent::SlowMean && filter.component!=TypedGradientComponent::FastResidual) ||
           !std::isfinite(filter.decay) || filter.decay<0 || filter.decay>=1 ||
           !std::isfinite(filter.gain) || filter.gain<0 || filter.gain>4)
            throw std::invalid_argument("Typed gradient filter requires decay0..<1 and gain0..4");
        if(static_cast<unsigned>(dense_activation)>static_cast<unsigned>(TypedActivation::Mixed)) throw std::invalid_argument("Invalid typed dense activation mode");
        if(activation_mask) (void)typed_masked_activation_group(0,768,activation_mask);
        (void)typed_input_view_name(input_view_);
        if(options.aim_only&&options.bow_only)throw std::invalid_argument("Aim-only and bow-only are separate objectives");
        if(!std::isfinite(options.look_loss_weight)||options.look_loss_weight<=0||options.look_loss_weight>128)throw std::invalid_argument("Look loss weight must be finite and in0..128");
        if(frozen_final_dense_tail_rows_ && !lab_controls_)throw std::invalid_argument("Final Dense tail freeze requires staged laboratory backend");
        if(frozen_real_head_rows_ && !lab_controls_)throw std::invalid_argument("Real-head row freeze requires staged laboratory backend");
        if(frozen_real_head_rows_&~((1U<<typed_head_rows)-1U))throw std::invalid_argument("Real-head row freeze contains absent rows");
        capture_readout_features_=options.capture_readout_features;
        allow_secondary_raw_bank_=options.allow_secondary_raw_bank;
        if(allow_secondary_raw_bank_&&graph_.stage_count!=3)throw std::invalid_argument("Secondary raw bank requires the full laboratory graph");
        trainable_masks_.fill(options.trainable_matrices.value_or((1U<<graph_.matrix_count)-1));
        source_=program::shader_source(clock_mode,dense_activation,graph_,activation_mask,options.aim_only,center_heads_,options.bow_only,options.look_loss_weight,
            options.dense_distribution?&*options.dense_distribution:nullptr,options.dense_distributions?&*options.dense_distributions:nullptr,lab_controls_,frozen_real_head_rows_,frozen_final_dense_tail_rows_);dense_=gpu_.compile(source_,"Dense");forward_=gpu_.compile(source_,"Forward");
        D3D11_BUFFER_DESC desc{};desc.ByteWidth=sizeof(Constants);desc.Usage=D3D11_USAGE_DEFAULT;desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        ID3D11Buffer *raw=nullptr;checked(gpu_.device->CreateBuffer(&desc,nullptr,&raw),"Typed constant buffer failed");constants_.reset(raw);
        inference_done_=gpu_.query();if(training) prepare_training();
    }
    bool submit_inference(std::span<const ModelBank>,std::span<const NetworkInput>) override { return false; }
    Poll read_inference(std::span<NetworkOutput>) override { return Poll::Failed; }
    bool submit_training(const Weights &,const Weights &,std::span<const Sequence>) override { return false; }
    Poll read_training(Weights &) override { return Poll::Failed; }
    std::string_view device() const override { return gpu_.name; }
    void configure_autonomous_training(bool shared,bool grokfast) override {
        if(shared || training_busy_ || !averages_.empty()) throw std::logic_error("Typed networks require independently owned class parameters");
        grokfast_=grokfast;
    }
    void prepare_training() override {
        if(train_ready_) return;
        dense_back_=gpu_.compile(source_,"DenseBack");backward_=gpu_.compile(source_,"Backward");
        observe_mean_=gpu_.compile(source_,"ObserveFeatureMean");shift_bias_=gpu_.compile(source_,"ShiftCenteredBias");
        clock_back_=gpu_.compile(source_,"ClockBack");critic_=gpu_.compile(source_,"ActorCritic");update_=gpu_.compile(source_,"Update");
        train_inputs_=gpu_.buffer(program::input_floats,4,false,true,false);
        replay_=gpu_.buffer(autonomous_sequence_steps*program::replay_floats,4,false,true,false);
        train_weights_=gpu_.buffer(graph_.parameters,8,true,true,false);
        candidate_=gpu_.buffer(graph_.parameters,8,true,true,true);
        train_nodes_=gpu_.buffer(autonomous_sequence_steps*graph_.nodes,8,true,false,true);
        gradients_=gpu_.buffer(autonomous_sequence_steps*graph_.nodes,8,true,false,true);
        candidate_mean_=gpu_.buffer(graph_.parameters,8,true,false,true);
        candidate_variance_=gpu_.buffer(graph_.parameters,8,true,false,true);
        candidate_feature_mean_=gpu_.buffer(feature_mean_columns(),8,true,false,true);
        candidate_read_=gpu_.staging(2*graph_.parameters*4);
        metrics_=gpu_.buffer(autonomous_training_metrics,4,false,false,true);
        metrics_read_=gpu_.staging(autonomous_training_metrics*4);training_done_=gpu_.query();train_ready_=true;
    }
    bool submit_autonomous_inference(std::span<const ModelBank> banks,std::span<const AutonomousInput> inputs) override {
        readout_features_ready_=false;
        if(graph_.stage_count!=3) return false;
        return submit_inference_impl(banks,{},0,inputs);
    }
    bool submit_autonomous_weights_inference(std::span<const float> weights,std::uint64_t revision,std::span<const AutonomousInput> inputs) override {
        readout_features_ready_=false;
        if(weights.size()!=2*graph_.parameters || inputs.empty() || inputs.front().model>=classes*(allow_secondary_raw_bank_?2U:1U) ||
           std::ranges::any_of(inputs,[&](const auto &input){return input.model!=inputs.front().model;})) return false;
        return submit_inference_impl({},weights,revision,inputs);
    }
    bool submit_inference_impl(std::span<const ModelBank> banks,std::span<const float> raw_weights,std::uint64_t raw_revision,std::span<const AutonomousInput> inputs) {
        if(inference_busy_ || inputs.empty() || inputs.size()>limits::actors) return false;
        for(const auto &input:inputs) if(!finite_buffer(input.memory)) return false;
        try {
            ++inference_serial_;
            if(inputs.size()>capacity_ || (capacity_>8 && inputs.size()<capacity_/4)) {
                capacity_=8;while(capacity_<inputs.size()) capacity_*=2;
                inputs_=gpu_.buffer(capacity_*program::input_floats,4,false,true,false);
                nodes_=gpu_.buffer(capacity_*graph_.nodes,8,true,false,true);
                output_=gpu_.buffer(capacity_*program::output_floats,4,false,false,true);
                output_read_=gpu_.staging(capacity_*program::output_floats*4);
                if(capture_readout_features_)features_read_=gpu_.staging(capacity_*graph_.matrices[graph_.head_matrix].columns*8);
            }
            for(auto it=resident_.begin();it!=resident_.end();) {
                const bool pending=it->first==role_ && (training_busy_ || candidate_ready_);
                if(!pending && inference_serial_-it->second.used>16) it=resident_.erase(it);else ++it;
            }
            order_.resize(inputs.size());std::iota(order_.begin(),order_.end(),0U);
            std::stable_sort(order_.begin(),order_.end(),[&](auto a,auto b){return inputs[a].model<inputs[b].model;});
            std::vector<float> packed(inputs.size()*program::input_floats);auto packet=std::make_unique<TypedPacket>();
            for(unsigned i=0;i<inputs.size();++i) {
                const auto &input=inputs[order_[i]];
                program::pack_input(input.observation,&input.memory,std::span(packed).subspan(i*program::input_floats,program::input_floats),*packet,input_view_);
            }
            const D3D11_BOX inputBox{0,0,0,static_cast<UINT>(packed.size()*4),1,1};
            gpu_.context->UpdateSubresource(inputs_.data.get(),0,&inputBox,packed.data(),0,0);
            for(unsigned begin=0;begin<inputs.size();) {
                const unsigned key=inputs[order_[begin]].model,bank=key/classes,role=key%classes;
                const bool raw=!raw_weights.empty();
                if(!raw && (bank>=banks.size() || !banks[bank].expanded)) return false;
                auto &r=resident_[key];if(!r.weights.data) r.weights=gpu_.buffer(graph_.parameters,8,true,true,true);
                r.used=inference_serial_;
                const auto revision=raw?raw_revision:banks[bank].revision;
                const auto weights=raw?raw_weights:(*banks[bank].expanded)[role];
                if(weights.size()!=2*graph_.parameters) return false;
                bind_weights(r,weights,revision,raw);
                unsigned end=begin+1;while(end<inputs.size() && inputs[order_[end]].model==key) ++end;
                for(unsigned part=begin;part<end;part+=32) { Constants c;c.begin=part;c.count=std::min(32U,end-part);run_forward(c,r.weights,false); }
                begin=end;
            }
            const D3D11_BOX used{0,0,0,static_cast<UINT>(inputs.size()*program::output_floats*4),1,1};
            gpu_.context->CopySubresourceRegion(output_read_.get(),0,0,0,0,output_.data.get(),0,&used);
            if(capture_readout_features_) {
                const auto &head=graph_.matrices[graph_.head_matrix];
                for(unsigned row=0;row<inputs.size();++row) {
                    const unsigned offset=(row*graph_.nodes+head.input)*8;
                    const D3D11_BOX features{offset,0,0,offset+head.columns*8,1,1};
                    gpu_.context->CopySubresourceRegion(features_read_.get(),0,row*head.columns*8,0,0,nodes_.data.get(),0,&features);
                }
            }
            gpu_.context->End(inference_done_.get());gpu_.context->Flush();inference_busy_=true;return true;
        } catch(const std::exception &) { return false; }
    }
    Poll read_autonomous_inference(std::span<AutonomousOutput> out) override {
        if(!inference_busy_ || out.size()!=order_.size()) return Poll::Failed;
        std::vector<float> values(out.size()*program::output_floats);
        const auto result=read(inference_done_.get(),output_read_.get(),std::as_writable_bytes(std::span(values)));
        if(result==Poll::Ready) {
            // A bad row must not partly publish a batch or poison the next
            // decision through recurrent memory. The mask sentinel is finite.
            if(!finite_buffer(values)) { inference_busy_=false;return Poll::Failed; }
            for(unsigned i=0;i<out.size();++i)
                out[order_[i]]=program::unpack_output(std::span(values).subspan(i*program::output_floats,program::output_floats));
            readout_features_ready_=capture_readout_features_;
        }
        inference_busy_=result==Poll::Busy;return result;
    }
    Poll read_autonomous_readout_features(std::span<float> out) override {
        const unsigned width=2*graph_.matrices[graph_.head_matrix].columns;
        if(!readout_features_ready_ || inference_busy_ || out.size()!=order_.size()*width)return Poll::Failed;
        std::vector<float> values(out.size());
        const auto result=read(inference_done_.get(),features_read_.get(),std::as_writable_bytes(std::span(values)));
        if(result==Poll::Ready) {
            if(!finite_buffer(values))return Poll::Failed;
            for(unsigned row=0;row<order_.size();++row)
                std::copy_n(values.data()+row*width,width,out.data()+order_[row]*width);
        }
        return result;
    }
    bool submit_autonomous_training(std::span<const float> weights,const AutonomousSequence &sequence,unsigned role,std::uint64_t revision) override {
        return submit_autonomous_training_batch(weights,std::span(&sequence,1),role,revision);
    }
    bool submit_autonomous_training_batch(std::span<const float> weights,std::span<const AutonomousSequence> sequences,unsigned role,std::uint64_t revision) override {
        if(training_busy_ || weights.size()!=2*graph_.parameters || role>=classes || sequences.empty() || sequences.size()>2) return false;
        const unsigned bootstrap=autonomous_burn_in+autonomous_learn_steps/static_cast<unsigned>(sequences.size());
        for(const auto &sequence:sequences) {
            if(!finite_buffer(sequence.initial_memory))return false;
            unsigned learn_count=0;
            for(unsigned t=0;t<autonomous_sequence_steps;++t) {
                const auto &s=sequence.steps[t];
                if(!s.active)continue;
                if(t>bootstrap || s.active!=1 || !finite_typed_observation(s.observation))return false;
                if(t<autonomous_burn_in || t==bootstrap)continue;
                if(s.supervised>1 || !valid_typed_behavior(s.observation,s.behavior) ||
                   !std::isfinite(s.reward) || !std::isfinite(s.discount) || s.discount<0 || s.discount>1)return false;
                ++learn_count;
            }
            if(!learn_count)return false;
        }
        candidate_ready_=false;submitted_mask_=trainable_masks_[role];
        prepare_training();training_sequences_=static_cast<unsigned>(sequences.size());
        learning_steps_=autonomous_learn_steps/training_sequences_;
        if(training_sequences_>training_capacity_) {
            training_capacity_=training_sequences_;
            train_inputs_=gpu_.buffer(training_capacity_*program::input_floats,4,false,true,false);
            replay_=gpu_.buffer(training_capacity_*autonomous_sequence_steps*program::replay_floats,4,false,true,false);
            train_nodes_=gpu_.buffer(training_capacity_*autonomous_sequence_steps*graph_.nodes,8,true,false,true);
            gradients_=gpu_.buffer(training_capacity_*autonomous_sequence_steps*graph_.nodes,8,true,false,true);
        }
        auto &r=resident_[role];
        if(!r.weights.data) r.weights=gpu_.buffer(graph_.parameters,8,true,true,true);
        bind_weights(r,weights,revision,lab_controls_ || (r.raw && r.source==storage_id(weights)));
        training_source_=r.source;
        training_raw_=r.raw;
        gpu_.context->CopyResource(train_weights_.data.get(),r.weights.data.get());gpu_.context->CopyResource(candidate_.data.get(),train_weights_.data.get());
        auto &optimizer=optimizers_[role];
        if(!optimizer.mean.data) {
            optimizer.mean=gpu_.buffer(graph_.parameters,8,true,true,true);
            optimizer.variance=gpu_.buffer(graph_.parameters,8,true,true,true);
            optimizer.features=gpu_.buffer(feature_mean_columns(),8,true,true,true);
            const UINT zero[4]{};
            gpu_.context->ClearUnorderedAccessViewUint(optimizer.mean.write.get(),zero);
            gpu_.context->ClearUnorderedAccessViewUint(optimizer.variance.write.get(),zero);
            gpu_.context->ClearUnorderedAccessViewUint(optimizer.features.write.get(),zero);
        }
        gpu_.context->CopyResource(candidate_mean_.data.get(),optimizer.mean.data.get());
        gpu_.context->CopyResource(candidate_variance_.data.get(),optimizer.variance.data.get());
        gpu_.context->CopyResource(candidate_feature_mean_.data.get(),optimizer.features.data.get());
        training_rows_=0;training_has_rl_=false;
        for(const auto &sequence:sequences) for(const auto &step:std::span(sequence.steps).subspan(autonomous_burn_in,learning_steps_)) {
            training_rows_+=step.active!=0;training_has_rl_|=step.active && !step.supervised;
        }
        if(grokfast_) {
            auto &average=averages_[role];
            if(!average.data) { average=gpu_.buffer(graph_.parameters,8,true,true,true);const UINT zero[4]{};gpu_.context->ClearUnorderedAccessViewUint(average.write.get(),zero); }
            if(!candidate_average_.data) candidate_average_=gpu_.buffer(graph_.parameters,8,true,false,true);
            gpu_.context->CopyResource(candidate_average_.data.get(),average.data.get());
        }
        std::vector<float> packed(training_capacity_*autonomous_sequence_steps*program::replay_floats);auto packet=std::make_unique<TypedPacket>();
        std::vector<float> initial(training_capacity_*program::input_floats);
        for(unsigned sequence=0;sequence<training_sequences_;++sequence) {
            for(unsigned i=0;i<autonomous_sequence_steps;++i) if(sequences[sequence].steps[i].active)
                program::pack_step(sequences[sequence].steps[i],std::span(packed).subspan((sequence*autonomous_sequence_steps+i)*program::replay_floats,program::replay_floats),*packet,input_view_);
            std::copy(sequences[sequence].initial_memory.begin(),sequences[sequence].initial_memory.end(),initial.begin()+sequence*program::input_floats+program::memory_offset);
        }
        gpu_.context->UpdateSubresource(replay_.data.get(),0,nullptr,packed.data(),0,0);
        gpu_.context->UpdateSubresource(train_inputs_.data.get(),0,nullptr,initial.data(),0,0);
        const UINT zero[4]{};gpu_.context->ClearUnorderedAccessViewUint(gradients_.write.get(),zero);gpu_.context->ClearUnorderedAccessViewUint(train_nodes_.write.get(),zero);
        phase_=frame_=layer_=weight_=0;role_=role;diagnostics_={};training_busy_=true;schedule();return true;
    }
    Poll read_autonomous_training(std::span<float> out) override {
        if(!training_busy_ || out.size()!=2*graph_.parameters) return Poll::Failed;
        if(chunk_pending_) {
            const auto ready=gpu_.context->GetData(training_done_.get(),nullptr,0,D3D11_ASYNC_GETDATA_DONOTFLUSH);
            if(ready==S_FALSE) return Poll::Busy;if(FAILED(ready)) { training_busy_=false;return Poll::Failed; }chunk_pending_=false;
        }
        if(phase_==5) {
            const auto result=read(training_done_.get(),candidate_read_.get(),std::as_writable_bytes(out));
            if(result==Poll::Ready) {
                const auto observed=read(training_done_.get(),metrics_read_.get(),std::as_writable_bytes(std::span(diagnostics_.values)));
                diagnostics_.valid=observed==Poll::Ready && (diagnostics_.values[AutoTrainSteps]+diagnostics_.values[AutoTrainDemonstrationSteps])>0 &&
                    std::ranges::all_of(diagnostics_.values,[](float v){return std::isfinite(v);});
                // The lab may inspect a rejected proposal. A live learner must
                // never copy that proposal into its online bank before checking.
                if(!diagnostics_.valid && !lab_controls_) {training_busy_=false;return Poll::Failed;}
                // Raw callers swap the candidate into service. The old input
                // allocation must not acquire the candidate's revision.
                if(training_raw_)training_source_=storage_id(out);
                candidate_ready_=true;
            }
            training_busy_=result==Poll::Busy;return result;
        }
        schedule();return Poll::Busy;
    }
    void commit_autonomous_update(std::uint64_t revision) override {
        if(training_busy_ || !candidate_ready_ || !diagnostics_.valid)
            throw std::logic_error("Typed update must finish with valid diagnostics before commit");
        if(grokfast_) { gpu_.context->CopyResource(averages_.at(role_).data.get(),candidate_average_.data.get());if(!lab_controls_)averaged_[role_]=true; }
        auto &optimizer=optimizers_.at(role_);
        gpu_.context->CopyResource(optimizer.mean.data.get(),candidate_mean_.data.get());
        gpu_.context->CopyResource(optimizer.variance.data.get(),candidate_variance_.data.get());
        gpu_.context->CopyResource(optimizer.features.data.get(),candidate_feature_mean_.data.get());
        ++optimizer.steps;
        if(lab_controls_) {
            for(unsigned matrix=0;matrix<graph_.matrix_count;++matrix)if(submitted_mask_&(1U<<matrix)) {
                ++optimizer.matrix_steps[matrix];if(grokfast_)optimizer.matrix_averaged[matrix]=true;
            }
        }
        if(training_has_rl_ && (!lab_controls_ || (submitted_mask_&(1U<<graph_.head_matrix))) &&
           !(frozen_real_head_rows_&(1U<<(typed_head_rows-1))))++optimizer.value_steps;
        auto &r=resident_.at(role_);gpu_.context->CopyResource(r.weights.data.get(),candidate_.data.get());r.revision=revision;r.valid=true;
        r.source=training_source_;r.raw=training_raw_;
        candidate_ready_=false;
    }
    bool set_trainable_matrices(unsigned role,std::uint32_t mask) override {
        if(!lab_controls_ || training_busy_ || inference_busy_ || candidate_ready_ || role>=classes ||
           (mask&~((1U<<graph_.matrix_count)-1)))return false;
        trainable_masks_[role]=mask;return true;
    }
    std::uint32_t trainable_matrices(unsigned role) const override {
        if(!lab_controls_ || role>=classes)throw std::invalid_argument("Invalid laboratory class mask request");
        return trainable_masks_[role];
    }
    bool discard_lab_update() override {
        if(!lab_controls_ || training_busy_ || inference_busy_)return false;
        candidate_ready_=false;return true;
    }
    bool read_matrix_state(unsigned role,unsigned matrix,TypedLabMatrixState &out) override {
        if(!lab_controls_ || training_busy_ || inference_busy_ || role>=classes || matrix>=graph_.matrix_count ||
           !resident_.contains(role))return false;
        const auto &m=graph_.matrices[matrix];out={};out.weight_words=2*m.rows*(m.columns+1);
        const unsigned start=2*m.weights;
        out.weights_hash=hash_range(resident_.at(role).weights,start,out.weight_words);
        unsigned feature_start=2*graph_.feature_mean_offsets[matrix];
        if(m.kind==TypedMatrixKind::Mixed || m.kind==TypedMatrixKind::Lstm)out.feature_words=2*m.columns;
        else if(center_heads_ && m.kind==TypedMatrixKind::Real) {
            feature_start=2*graph_.feature_mean_columns;out.feature_words=2*m.columns;
        }
        // Raw inference need not allocate optimizer banks. Snapshot their
        // declared initial zeros without changing initialization/counter state.
        if(!optimizers_.contains(role)) {
            out.first_moment_hash=out.second_moment_hash=zero_hash(out.weight_words);
            out.gradient_average_hash=grokfast_?out.first_moment_hash:0;
            out.feature_mean_hash=zero_hash(out.feature_words);return true;
        }
        const auto &optimizer=optimizers_.at(role);
        out.steps=optimizer.matrix_steps[matrix];out.value_steps=matrix==graph_.head_matrix?optimizer.value_steps:0;
        out.average_initialized=optimizer.matrix_averaged[matrix];
        out.first_moment_hash=hash_range(optimizer.mean,start,out.weight_words);
        out.second_moment_hash=hash_range(optimizer.variance,start,out.weight_words);
        out.gradient_average_hash=grokfast_?hash_range(averages_.at(role),start,out.weight_words):0;
        out.feature_mean_hash=hash_range(optimizer.features,feature_start,out.feature_words);return true;
    }
    std::uint32_t frozen_real_head_rows() const override {return frozen_real_head_rows_;}
    bool read_real_head_rows_state(unsigned role,std::uint32_t rows,TypedLabHeadRowsState &out) override {
        if(!lab_controls_ || training_busy_ || inference_busy_ || role>=classes || !rows ||
           (rows&~((1U<<typed_head_rows)-1U)) || !resident_.contains(role))return false;
        const auto &head=graph_.matrices[graph_.head_matrix];out={};out.row_mask=rows;
        const unsigned row_words=2*(head.columns+1);
        for(unsigned row=0;row<head.rows;++row)if(rows&(1U<<row))out.weight_words+=row_words;
        const auto selected=[&](const Buffer &bank) {
            auto hash=hash_bytes({});
            for(unsigned row=0;row<head.rows;++row)if(rows&(1U<<row))
                hash=hash_range(bank,2*(head.weights+row*(head.columns+1)),row_words,hash);
            return hash;
        };
        out.weights_hash=selected(resident_.at(role).weights);
        if(!optimizers_.contains(role)) {
            out.first_moment_hash=out.second_moment_hash=zero_hash(out.weight_words);
            out.gradient_average_hash=grokfast_?out.first_moment_hash:0;return true;
        }
        const auto &optimizer=optimizers_.at(role);
        out.first_moment_hash=selected(optimizer.mean);out.second_moment_hash=selected(optimizer.variance);
        out.gradient_average_hash=grokfast_?selected(averages_.at(role)):0;return true;
    }
    unsigned frozen_final_dense_tail_rows() const override {return frozen_final_dense_tail_rows_;}
    bool read_final_dense_tail_state(unsigned role,TypedLabDenseTailState &out) override {
        if(!lab_controls_ || frozen_final_dense_tail_rows_!=2 || training_busy_ || inference_busy_ ||
           role>=classes || !resident_.contains(role))return false;
        const auto &dense=graph_.matrices[graph_.final_dense_matrix];out={};
        out.first_row=dense.rows-2;out.row_count=2;out.weight_words=2*out.row_count*(dense.columns+1);
        const unsigned start=2*(dense.weights+out.first_row*(dense.columns+1));
        out.weights_hash=hash_range(resident_.at(role).weights,start,out.weight_words);
        if(!optimizers_.contains(role)) {
            out.first_moment_hash=out.second_moment_hash=zero_hash(out.weight_words);
            out.gradient_average_hash=grokfast_?out.first_moment_hash:0;return true;
        }
        const auto &optimizer=optimizers_.at(role);
        out.first_moment_hash=hash_range(optimizer.mean,start,out.weight_words);
        out.second_moment_hash=hash_range(optimizer.variance,start,out.weight_words);
        out.gradient_average_hash=grokfast_?hash_range(averages_.at(role),start,out.weight_words):0;return true;
    }
    AutonomousTrainingDiagnostics autonomous_training_diagnostics() const override { return diagnostics_; }
    bool read_autonomous_average(unsigned role,std::span<float> out) override { return !training_busy_ && averages_.contains(role) && read_bank(averages_.at(role),out); }
    bool read_autonomous_weights(unsigned role,std::span<float> out) override { return !training_busy_ && resident_.contains(role) && read_bank(resident_.at(role).weights,out); }
    unsigned autonomous_inference_capacity() const override { return capacity_; }
    unsigned autonomous_resident_banks() const override { return static_cast<unsigned>(resident_.size()); }
    std::uint64_t autonomous_allocated_bytes() const override {
        std::uint64_t total=0;const auto add=[&](ID3D11Buffer *b){if(b){D3D11_BUFFER_DESC d{};b->GetDesc(&d);total+=d.ByteWidth;}};
        for(const auto *b:{&inputs_,&nodes_,&output_,&train_inputs_,&replay_,&train_weights_,&candidate_,&train_nodes_,&gradients_,&metrics_,&candidate_average_,&candidate_mean_,&candidate_variance_,&candidate_feature_mean_}) add(b->data.get());
        for(const auto *b:{constants_.get(),output_read_.get(),features_read_.get(),candidate_read_.get(),metrics_read_.get()}) add(const_cast<ID3D11Buffer *>(b));
        for(const auto &[key,r]:resident_) { (void)key;add(r.weights.data.get()); }
        for(const auto &[key,b]:averages_) { (void)key;add(b.data.get()); }
        for(const auto &[key,o]:optimizers_) { (void)key;add(o.mean.data.get());add(o.variance.data.get());add(o.features.data.get()); }return total;
    }
  private:
    struct Resident { Buffer weights;std::uint64_t revision=0,used=0;std::uintptr_t source=0;bool valid=false,raw=false; };
    static bool finite_buffer(std::span<const float> data) {
        return std::ranges::all_of(data,[](float x){return std::isfinite(x);});
    }
    // Revisions are local to a bank. Track the storage token as well, without
    // retaining/dereferencing a caller-owned span. In-place edits still need a
    // new revision (or the explicit always-upload revision).
    static std::uintptr_t storage_id(std::span<const float> data) {
        return reinterpret_cast<std::uintptr_t>(data.data());
    }
    void bind_weights(Resident &r,std::span<const float> weights,std::uint64_t revision,bool raw) {
        const auto source=storage_id(weights);
        if(!r.valid || r.raw!=raw || r.source!=source || r.revision!=revision || revision==~std::uint64_t{0}) {
            gpu_.context->UpdateSubresource(r.weights.data.get(),0,nullptr,weights.data(),0,0);
            r.source=source;r.revision=revision;r.valid=true;r.raw=raw;
        }
    }
    struct Optimizer {
        Buffer mean,variance,features;std::uint64_t steps=0,value_steps=0;
        std::array<std::uint64_t,9> matrix_steps{};
        std::array<bool,9> matrix_averaged{};
    };
    void dispatch(ID3D11ComputeShader *shader,unsigned groups,const Constants &c,const Buffer &weights,bool training,Buffer *candidate=nullptr) {
        gpu_.context->UpdateSubresource(constants_.get(),0,nullptr,&c,0,0);auto *cb=constants_.get();gpu_.context->CSSetConstantBuffers(0,1,&cb);
        std::array<ID3D11ShaderResourceView *,7> srvs{training?train_inputs_.read.get():inputs_.read.get(),weights.read.get(),training?replay_.read.get():nullptr,
            training && grokfast_?averages_.at(role_).read.get():nullptr,training?optimizers_.at(role_).mean.read.get():nullptr,
            training?optimizers_.at(role_).variance.read.get():nullptr,training?optimizers_.at(role_).features.read.get():nullptr};
        std::array<ID3D11UnorderedAccessView *,8> uavs{training?train_nodes_.write.get():nodes_.write.get(),training?gradients_.write.get():nullptr,
            candidate?candidate->write.get():nullptr,training?metrics_.write.get():output_.write.get(),training && grokfast_?candidate_average_.write.get():nullptr,
            training?candidate_mean_.write.get():nullptr,training?candidate_variance_.write.get():nullptr,training?candidate_feature_mean_.write.get():nullptr};
        gpu_.context->CSSetShader(shader,nullptr,0);gpu_.context->CSSetShaderResources(0,srvs.size(),srvs.data());gpu_.context->CSSetUnorderedAccessViews(0,uavs.size(),uavs.data(),nullptr);
        gpu_.context->Dispatch(groups,1,1);srvs.fill(nullptr);uavs.fill(nullptr);
        gpu_.context->CSSetShaderResources(0,srvs.size(),srvs.data());gpu_.context->CSSetUnorderedAccessViews(0,uavs.size(),uavs.data(),nullptr);
    }
    void matrix(Constants c,unsigned index,const Buffer &weights,bool training,bool back=false) {
        const auto &m=graph_.matrices[index];c.weights=m.weights;c.input=m.input;c.output=m.output;c.columns=m.columns;c.rows=m.rows;c.pre=m.pre;c.kind=static_cast<unsigned>(m.kind);
        dispatch(back?dense_back_.get():dense_.get(),c.count*(back?m.columns:m.rows),c,weights,training);
    }
    void forward(Constants c,unsigned op,unsigned rows,const Buffer &weights,bool training) {
        c.operation=op;c.rows=rows;dispatch(forward_.get(),(c.count*rows+63)/64,c,weights,training);
    }
    void backward(Constants c,unsigned op,unsigned rows) { c.operation=op;c.rows=rows;dispatch(backward_.get(),(rows+63)/64,c,train_weights_,true); }
    void run_forward(Constants c,const Buffer &weights,bool training) {
        c.training=training;forward(c,0,typed_input_columns,weights,training);if(graph_.clock_count) forward(c,1,2,weights,training);
        for(unsigned stage=0;stage<graph_.stage_count;++stage) {
            const auto &s=graph_.stages[stage];c.stage=stage;
            if(s.dense_matrix!=~0U) matrix(c,s.dense_matrix,weights,training);
            forward(c,2,s.input_width+typed_width,weights,training);
            matrix(c,s.matrix,weights,training);forward(c,3,typed_width,weights,training);
        }
        if(graph_.has_final_dense) matrix(c,graph_.final_dense_matrix,weights,training);
        matrix(c,graph_.head_matrix,weights,training);matrix(c,graph_.pointer_matrix,weights,training);forward(c,4,130,weights,training);
        if(!training) forward(c,5,typed_state_cells,weights,false);
    }
    void run_backward(unsigned frame) {
        Constants c;c.begin=frame;c.training=1;backward(c,0,typed_pointer_rows);
        if(bow_only_)return; // Only head deltas are consumed by trainable matrices.
        matrix(c,graph_.pointer_matrix,train_weights_,true,true);matrix(c,graph_.head_matrix,train_weights_,true,true);
        if(graph_.has_final_dense) matrix(c,graph_.final_dense_matrix,train_weights_,true,true);
        for(int stage=static_cast<int>(graph_.stage_count)-1;stage>=0;--stage) {
            c.stage=stage;backward(c,1,typed_width);
            if(stage && clock_mode_==TypedClockMode::Learned) dispatch(clock_back_.get(),1,c,train_weights_,true);
            const auto &s=graph_.stages[stage];matrix(c,s.matrix,train_weights_,true,true);backward(c,2,s.input_width+typed_width);
            if(s.dense_matrix!=~0U) matrix(c,s.dense_matrix,train_weights_,true,true);
        }
    }
    void schedule() {
        Constants c;c.training=1;c.grokfast_mode=grokfast_?(averaged_[role_]?2:1):0;
        if(grokfast_ && filter_.component==TypedGradientComponent::FastResidual) c.grokfast_mode|=4;
        c.ema_decay=filter_.decay;c.ema_gain=filter_.gain;
        const auto &optimizer=optimizers_.at(role_);
        c.inverse_bias1=1.f/(1.f-std::pow(c.beta1,static_cast<float>(optimizer.steps+1)));
        c.inverse_bias2=1.f/(1.f-std::pow(c.beta2,static_cast<float>(optimizer.steps+1)));
        c.value_step=static_cast<unsigned>(std::min<std::uint64_t>(optimizer.value_steps+1,1000000));
        c.learning_rows=learning_steps_;c.count=training_sequences_;c.prior_fraction=optimizer.steps?.95f:0.f;
        c.new_inverse=(1.f-c.prior_fraction)/std::max(training_rows_,1U);
        if(phase_==0) { c.begin=frame_;c.count=1;run_forward(c,train_weights_,true);if(++frame_==training_sequences_*autonomous_sequence_steps) { phase_=1;frame_=(training_sequences_-1)*autonomous_sequence_steps+autonomous_burn_in+learning_steps_-1; } }
        else if(phase_==1) { dispatch(critic_.get(),1,c,train_weights_,true);phase_=2; }
        else if(phase_==2) { run_backward(frame_);if(frame_%autonomous_sequence_steps==autonomous_burn_in) { if(frame_==autonomous_burn_in) phase_=3;else frame_=frame_-autonomous_sequence_steps+learning_steps_-1; }else --frame_; }
        else if(phase_==3) {
            if(bow_only_&&layer_<graph_.head_matrix)layer_=graph_.head_matrix;
            if(lab_controls_)while(layer_<graph_.matrix_count && !(submitted_mask_&(1U<<layer_)))++layer_;
            if(layer_==graph_.matrix_count) {phase_=4;}
            else {
            const auto steps=lab_controls_?optimizer.matrix_steps[layer_]:optimizer.steps;
            if(lab_controls_) {
                c.grokfast_mode=grokfast_?(optimizer.matrix_averaged[layer_]?2:1):0;
                if(grokfast_ && filter_.component==TypedGradientComponent::FastResidual)c.grokfast_mode|=4;
                c.inverse_bias1=1.f/(1.f-std::pow(c.beta1,static_cast<float>(steps+1)));
                c.inverse_bias2=1.f/(1.f-std::pow(c.beta2,static_cast<float>(steps+1)));
                c.prior_fraction=steps?.95f:0.f;c.new_inverse=(1.f-c.prior_fraction)/std::max(training_rows_,1U);
            }
            const auto &m=graph_.matrices[layer_];c.weights=m.weights;c.input=m.input;c.output=m.output;c.pre=m.pre;
            const bool centered=m.kind==TypedMatrixKind::Mixed || m.kind==TypedMatrixKind::Lstm || (center_heads_&&m.kind==TypedMatrixKind::Real);
            if(m.kind==TypedMatrixKind::Mixed || m.kind==TypedMatrixKind::Lstm)
                c.rate*=std::min(1.f,static_cast<float>(steps+1)/16.f);
            c.columns=m.columns;c.rows=m.rows;c.kind=static_cast<unsigned>(m.kind);c.first_weight=weight_;c.weight_count=m.rows*(m.columns+1);
            c.feature_mean_offset=center_heads_&&m.kind==TypedMatrixKind::Real?graph_.feature_mean_columns:graph_.feature_mean_offsets[layer_];
            if(weight_==0 && centered)
                dispatch(observe_mean_.get(),(m.columns+127)/128,c,train_weights_,true);
            // A 13,590-column input map otherwise needs hundreds of host
            // polls per update. Keep bounded GPU slices, with enough work
            // per dispatch that native ticks can complete useful batches.
            const unsigned count=std::min(131072U,c.weight_count-weight_);
            dispatch(update_.get(),(count+127)/128,c,train_weights_,true,&candidate_);weight_+=count;
            if(weight_==c.weight_count) {
                if(centered)
                    dispatch(shift_bias_.get(),m.rows,c,train_weights_,true,&candidate_);
                weight_=0;if(++layer_==graph_.matrix_count) phase_=4;
            }
            }
        } else if(phase_==4) {
            c.rate*=std::min(1.f,static_cast<float>(optimizer.steps+1)/16.f);
            if(graph_.clock_count && clock_mode_==TypedClockMode::Learned) {
                c.operation=1;c.weights=graph_.clock_weights;c.weight_count=1;
                dispatch(update_.get(),1,c,train_weights_,true,&candidate_);
            }
            gpu_.context->CopyResource(candidate_read_.get(),candidate_.data.get());gpu_.context->CopyResource(metrics_read_.get(),metrics_.data.get());phase_=5;
        }
        gpu_.context->End(training_done_.get());gpu_.context->Flush();chunk_pending_=true;
    }
    Poll read(ID3D11Query *query,ID3D11Buffer *buffer,std::span<std::byte> out) {
        const auto status=gpu_.context->GetData(query,nullptr,0,D3D11_ASYNC_GETDATA_DONOTFLUSH);
        if(status==S_FALSE) return Poll::Busy;if(FAILED(status)) return Poll::Failed;
        D3D11_MAPPED_SUBRESOURCE mapped{};const auto result=gpu_.context->Map(buffer,0,D3D11_MAP_READ,D3D11_MAP_FLAG_DO_NOT_WAIT,&mapped);
        if(result==DXGI_ERROR_WAS_STILL_DRAWING) return Poll::Busy;if(FAILED(result)) return Poll::Failed;
        std::memcpy(out.data(),mapped.pData,out.size());gpu_.context->Unmap(buffer,0);return Poll::Ready;
    }
    bool read_bank(const Buffer &bank,std::span<float> out) {
        if(out.size()!=2*graph_.parameters) return false;
        auto staging=gpu_.staging(out.size_bytes());gpu_.context->CopyResource(staging.get(),bank.data.get());
        D3D11_MAPPED_SUBRESOURCE mapped{};if(FAILED(gpu_.context->Map(staging.get(),0,D3D11_MAP_READ,0,&mapped))) return false;
        std::memcpy(out.data(),mapped.pData,out.size_bytes());gpu_.context->Unmap(staging.get(),0);return true;
    }
    std::uint64_t hash_range(const Buffer &bank,unsigned first_word,unsigned words,std::uint64_t seed=hash_bytes({})) {
        if(!words)return hash_bytes({});
        const unsigned bytes=4*words;auto staging=gpu_.staging(bytes);
        const D3D11_BOX box{4*first_word,0,0,4*(first_word+words),1,1};
        gpu_.context->CopySubresourceRegion(staging.get(),0,0,0,0,bank.data.get(),0,&box);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        checked(gpu_.context->Map(staging.get(),0,D3D11_MAP_READ,0,&mapped),"Laboratory optimizer state readback failed");
        const auto hash=hash_bytes(std::span<const std::byte>(static_cast<const std::byte*>(mapped.pData),bytes),seed);
        gpu_.context->Unmap(staging.get(),0);return hash;
    }
    static std::uint64_t zero_hash(unsigned words) {
        constexpr std::array<std::byte,4096> zeros{};std::uint64_t hash=hash_bytes({});
        for(std::uint64_t remaining=4ULL*words;remaining;) {
            const auto count=static_cast<std::size_t>(std::min<std::uint64_t>(remaining,zeros.size()));
            hash=hash_bytes(std::span(zeros).first(count),hash);remaining-=count;
        }
        return hash;
    }
    unsigned feature_mean_columns() const {return graph_.feature_mean_columns+(center_heads_?graph_.matrices[graph_.head_matrix].columns:0U);}
    const TypedGraph graph_;
    const std::uint32_t frozen_real_head_rows_;
    const unsigned frozen_final_dense_tail_rows_;
    Device gpu_;std::string source_;TypedGradientFilter filter_;
    Com<ID3D11Buffer> constants_,output_read_,features_read_,candidate_read_,metrics_read_;
    Com<ID3D11Query> inference_done_,training_done_;
    Com<ID3D11ComputeShader> dense_,forward_,dense_back_,backward_,clock_back_,critic_,update_,observe_mean_,shift_bias_;
    Buffer inputs_,nodes_,output_,train_inputs_,replay_,train_weights_,candidate_,train_nodes_,gradients_,metrics_,candidate_average_,candidate_mean_,candidate_variance_,candidate_feature_mean_;
    std::map<unsigned,Resident> resident_;std::map<unsigned,Buffer> averages_;std::array<bool,classes> averaged_{};
    std::map<unsigned,Optimizer> optimizers_;
    std::array<std::uint32_t,classes> trainable_masks_{};
    std::vector<unsigned> order_;AutonomousTrainingDiagnostics diagnostics_{};
    unsigned training_sequences_=1,training_capacity_=1,learning_steps_=autonomous_learn_steps;
    unsigned capacity_=0,phase_=0,frame_=0,layer_=0,weight_=0,role_=0,training_rows_=0;
    std::uint64_t inference_serial_=0;
    std::uintptr_t training_source_=0;
    bool training_raw_=false;
    std::uint32_t submitted_mask_=0;
    TypedClockMode clock_mode_=TypedClockMode::Learned;
    TypedInputView input_view_=TypedInputView::Full;
    bool center_heads_=false;
    bool bow_only_=false;
    bool capture_readout_features_=false,readout_features_ready_=false,allow_secondary_raw_bank_=false;
    bool lab_controls_=false,candidate_ready_=false;
    bool grokfast_=true,train_ready_=false,inference_busy_=false,training_busy_=false,chunk_pending_=false,training_has_rl_=false;
};
} // namespace
#endif
std::unique_ptr<combat_ai::Compute> make_typed_gpu(std::string &error,bool training,TypedGradientFilter filter,combat_ai::TypedClockMode clock_mode,combat_ai::TypedActivation dense_activation,TypedLabOptions options) {
    if(options.dense_distributions || options.trainable_matrices || options.frozen_real_head_rows || options.frozen_final_dense_tail_rows) {error="Per-matrix controls require the staged laboratory factory";return {};}
    if(options.dense_distribution) {error="Custom activation counts are restricted to the reduced direct laboratory factory";return {};}
#ifdef _WIN32
    try { return std::make_unique<TypedCompute>(training,filter,clock_mode,dense_activation,combat_ai::typed_graph,0,options); }
    catch(const std::exception &failure) { error=failure.what(); }
#else
    (void)training;(void)filter;(void)clock_mode;(void)dense_activation;(void)options;error="Typed autonomous DirectCompute is unavailable on this platform";
#endif
    return {};
}
std::unique_ptr<combat_ai::Compute> make_reduced_typed_gpu(std::string &error,bool training,std::uint32_t mask,TypedGradientFilter filter,bool direct_lstm_output,bool lstm_only,TypedLabOptions options) {
    if(options.dense_distributions || options.trainable_matrices || options.frozen_real_head_rows || options.frozen_final_dense_tail_rows) {error="Per-matrix controls require the staged laboratory factory";return {};}
    if(lstm_only?mask!=0:(mask==0 || (mask&~31U)!=0)) {error="Dense graphs require mask1..31; LSTM-only requires mask0";return {};}
    try {combat_ai::validate_typed_activation_distribution(combat_ai::reduced_graph(direct_lstm_output,lstm_only),mask,
        options.dense_distribution?&*options.dense_distribution:nullptr);}
    catch(const std::invalid_argument &failure) {error=failure.what();return {};}
#ifdef _WIN32
    try {return std::make_unique<TypedCompute>(training,filter,combat_ai::TypedClockMode::EveryDecision,
        combat_ai::TypedActivation::Mixed,combat_ai::reduced_graph(direct_lstm_output,lstm_only),mask,options);}
    catch(const std::exception &failure) {error=failure.what();}
#else
    (void)training;(void)filter;(void)direct_lstm_output;(void)lstm_only;(void)options;error="Reduced typed DirectCompute is unavailable on this platform";
#endif
    return {};
}
std::unique_ptr<TypedLabCompute> make_typed_lab_gpu(std::string &error,bool training,const combat_ai::TypedGraph &graph,TypedLabOptions options,TypedGradientFilter filter) {
    try {
        combat_ai::validate_typed_lab_graph(graph);
        if(options.frozen_real_head_rows&~((1U<<combat_ai::typed_head_rows)-1U))
            throw std::invalid_argument("Invalid staged laboratory real-head row freeze mask");
        if(options.dense_distribution || options.bow_only || options.allow_secondary_raw_bank)
            throw std::invalid_argument("Staged lab excludes legacy single-vector, bow-only and secondary-bank modes");
        if(!options.dense_distributions)options.dense_distributions=combat_ai::typed_lab_dense_distributions(graph);
        combat_ai::validate_typed_dense_distributions(graph,*options.dense_distributions);
        typed_gpu_detail::validate_final_dense_tail_freeze(graph,&*options.dense_distributions,true,options.frozen_final_dense_tail_rows);
        if(options.trainable_matrices && (*options.trainable_matrices&~((1U<<graph.matrix_count)-1)))
            throw std::invalid_argument("Invalid staged laboratory trainability mask");
#ifdef _WIN32
        return std::make_unique<TypedCompute>(training,filter,combat_ai::TypedClockMode::EveryDecision,
            combat_ai::TypedActivation::Mixed,graph,0,options,true);
#else
        (void)training;(void)filter;error="Staged typed DirectCompute is unavailable on this platform";
#endif
    }catch(const std::exception &failure) {error=failure.what();}
    return {};
}
} // namespace curved
