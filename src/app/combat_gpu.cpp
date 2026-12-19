#include "app/combat_gpu.hpp"
#include "app/autonomous_gpu.hpp"
#include "app/typed_gpu.hpp"
#include "app/combat_gpu_shaders.hpp"
#include "app/policy_loss_shaders.hpp"
#include "app/combat_sight_shader.hpp"
#include "sim/limits.hpp"
#include <cstring>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string_view>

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

template <class T> struct ComRelease {
    void operator()(T *value) const { value->Release(); }
};
template <class T> using Com = std::unique_ptr<T, ComRelease<T>>;

struct Library {
    HMODULE handle;
    explicit Library(const wchar_t *name) : handle(LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {}
    ~Library() { if (handle) FreeLibrary(handle); }
    Library(const Library &) = delete;
    Library &operator=(const Library &) = delete;

    template <class Function> Function load(const char *name) const {
        const auto symbol = handle ? GetProcAddress(handle, name) : nullptr;
        if (!symbol)
            throw std::runtime_error(std::string("Could not load ") + name);
        return reinterpret_cast<Function>(symbol);
    }
};

void check(HRESULT result, const char *operation) {
    if (FAILED(result))
        throw std::runtime_error(operation);
}

HRESULT create_preferred_device(decltype(&D3D11CreateDevice) create, ID3D11Device **device,
                                ID3D11DeviceContext **context) {
    constexpr auto level = D3D_FEATURE_LEVEL_11_0;
    constexpr auto flags = D3D11_CREATE_DEVICE_SINGLETHREADED;
    Library dxgi(L"dxgi.dll");
    const auto make_factory = dxgi.handle ? reinterpret_cast<decltype(&CreateDXGIFactory1)>(
        GetProcAddress(dxgi.handle, "CreateDXGIFactory1")) : nullptr;
    IDXGIFactory6 *raw_factory = nullptr;
    if (make_factory && SUCCEEDED(make_factory(__uuidof(IDXGIFactory6), reinterpret_cast<void **>(&raw_factory)))) {
        const Com<IDXGIFactory6> factory(raw_factory);
        for (unsigned i = 0;; ++i) {
            IDXGIAdapter1 *raw_adapter = nullptr;
            if (FAILED(factory->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                    __uuidof(IDXGIAdapter1), reinterpret_cast<void **>(&raw_adapter))))
                break;
            const Com<IDXGIAdapter1> adapter(raw_adapter);
            DXGI_ADAPTER_DESC1 desc{};
            if (SUCCEEDED(adapter->GetDesc1(&desc)) && !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) &&
                SUCCEEDED(create(adapter.get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags, &level, 1,
                                 D3D11_SDK_VERSION, device, nullptr, context)))
                return S_OK;
        }
    }
    return create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, &level, 1, D3D11_SDK_VERSION,
                  device, nullptr, context);
}

struct Buffer {
    Com<ID3D11Buffer> storage;
    Com<ID3D11ShaderResourceView> read;
    Com<ID3D11UnorderedAccessView> write;
};
struct Batch {
    unsigned count, examples;
    float rate = learning_rate;
    unsigned grokfast_mode = 0;
    float ema_decay = grokfast_decay, ema_gain = grokfast_gain;
    float alignment_weight = aim_alignment_weight;
    unsigned weight_offset = 0;
    unsigned ema_role = 0, ema_shared = 0, live_roles = 0, trace_row = no_inference_trace;
};
static_assert(sizeof(Batch) == 48);
struct SightConstants {
    unsigned count, side, nodes, padding = 0;
    float x_min, z_min, inverse_x_step, inverse_z_step;
};
struct TargetUpload {
    const float *source = nullptr;
    std::vector<float> weights;
};

class DirectCompute final : public Compute {
  public:
    DirectCompute(bool sight, NetworkSize size, bool training)
        : size_(size), layout_(network_layout(size)), wide_(size != NetworkSize::Compact) {
        auto create = d3d_.load<decltype(&D3D11CreateDevice)>("D3D11CreateDevice");
        ID3D11Device *device = nullptr;
        ID3D11DeviceContext *context = nullptr;
        check(create_preferred_device(create, &device, &context), "Direct3D 11 hardware device unavailable");
        device_.reset(device);
        context_.reset(context);
        name_ = adapter_name();
        inference_ = compile("inference");
        if (training)
            prepare_training();
        const auto parameters = layout_.parameters;
        if (wide_) {
            pack_ = compile("pack_forward");
            train_forward_ = buffer(parameters * (2 + classes), value_bytes(),
                                    D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
            // The wide shader retains inputs, recurrent states, gate values and
            // layer deltas across the learnable suffix in global GPU memory.
            const unsigned sparse_encoder = layout_.sense_offset - layout_.contact_encoder_offset +
                (layout_.full_complex ? complex_contact_parameters : 0) + layout_.attention_parameters;
            const unsigned words = learn_steps * (layout_.encoded_features + 4 * layout_.width +
                8 * layout_.memory_width + 4 + sparse_encoder +
                (2 + 3 * layout_.gated_residual) * layout_.residual_width) +
                2 * (learn_steps + 1) * layout_.memory_width;
            history_ = buffer(training_batch * words, value_bytes(), D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
            const unsigned prepared_words = layout_.encoded_features + layout_.width + 4 * layout_.memory_width + 4;
            prepared_ = buffer(2 * training_batch * sequence_steps * prepared_words, value_bytes(),
                               D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
            const unsigned rollout_words = layout_.memory_width + score_count + sense_actions + focus_actions;
            rollouts_ = buffer(2 * training_batch * sequence_steps * rollout_words, value_bytes(),
                               D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
        } else {
            models_ = buffer(parameters * classes * inference_banks, sizeof(float), D3D11_BIND_SHADER_RESOURCE);
        }
        input_ = buffer(limits::actors * input_words(), sizeof(float), D3D11_BIND_SHADER_RESOURCE);
        output_ = buffer(limits::actors * output_words(), sizeof(float), D3D11_BIND_UNORDERED_ACCESS);
        output_read_ = staging(limits::actors * output_words() * sizeof(float));
        if (layout_.full_complex) {
            inference_trace_ = buffer(layout_.trace_values(), value_bytes(), D3D11_BIND_UNORDERED_ACCESS);
            trace_read_ = staging(layout_.trace_values() * value_bytes());
        }
        train_weights_ = buffer(parameters * (wide_ ? 2 + classes : 3), value_bytes(), D3D11_BIND_SHADER_RESOURCE);
        replay_ = buffer(training_batch * sequence_steps * sizeof(ReplayStep) / sizeof(float), sizeof(float),
                         D3D11_BIND_SHADER_RESOURCE);
        gradient_ = buffer(training_batch * (parameters - (wide_ ? layout_.output_offset : 0)), value_bytes(),
                           D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
        updated_ = buffer(parameters * 2, value_bytes(),
                          D3D11_BIND_UNORDERED_ACCESS | (wide_ ? D3D11_BIND_SHADER_RESOURCE : 0));
        updated_read_ = staging(parameters * value_bytes() * 2);
        constants_ = buffer(1, sizeof(Batch), D3D11_BIND_CONSTANT_BUFFER).storage;
        inference_done_ = query();
        training_done_ = query();
        if (sight) {
            try {
                const std::string threads = std::to_string(sight_group_size);
                const D3D_SHADER_MACRO macros[]{{"SIGHT_GROUP", threads.c_str()}, {nullptr, nullptr}};
                sight_shader_ = compile_shader(combat_sight_shader, "combat_sight.hlsl", "sight", macros);
                sight_rays_ = buffer(max_sight_rays, sizeof(SightRay), D3D11_BIND_SHADER_RESOURCE);
                sight_nodes_ = buffer(max_sight_nodes, sizeof(SightNode), D3D11_BIND_SHADER_RESOURCE);
                sight_verdicts_ = buffer(max_sight_rays, sizeof(SightVerdict), D3D11_BIND_UNORDERED_ACCESS);
                sight_read_ = staging(max_sight_rays * sizeof(SightVerdict));
                sight_constants_ = buffer(1, sizeof(SightConstants), D3D11_BIND_CONSTANT_BUFFER).storage;
                sight_done_ = query();
            } catch (const std::exception &failure) {
                sight_shader_.reset();
                sight_error_ = failure.what();
            }
        }
    }

    void prepare_training() override {
        if (backprop_)
            return;
        auto backprop = compile("backprop");
        update_ = compile("update");
        if (wide_) {
            prepare_ = compile("prepare_replay");
            rollout_replay_ = compile("rollout_replay");
            score_replay_ = compile("score_replay");
            encode_backward_ = compile("backward_encoder");
            commit_update_ = compile("commit_update");
        }
        backprop_ = std::move(backprop);
    }

    bool submit_inference(std::span<const ModelBank> banks, std::span<const NetworkInput> input) override {
        if (wide_ || input.empty() || input.size() > limits::actors || banks.size() > inference_banks ||
            std::ranges::any_of(input, [&](const NetworkInput &entry) {
                const auto index = entry.model / classes;
                return index >= banks.size() || !banks[index].models;
            }))
            return false;
        for (unsigned index = 0; index < banks.size(); ++index)
            if (const auto &bank = banks[index]; bank.models && revisions_[index] != bank.revision) {
                upload(models_, std::as_bytes(std::span(*bank.models)), index * sizeof(Models));
                revisions_[index] = bank.revision;
            }
        run_inference(std::as_bytes(input), static_cast<unsigned>(input.size()));
        return true;
    }

    Poll read_inference(std::span<NetworkOutput> output) override {
        return read(inference_done_.get(), output_read_.get(), std::as_writable_bytes(output));
    }

    bool submit_expanded_inference(std::span<const ModelBank> banks, std::span<const NetworkInput> input,
                                   std::span<const float> recurrent, unsigned trace_row) override {
        if (!wide_ || input.empty() || input.size() > limits::actors || banks.size() > inference_banks ||
            recurrent.size() != input.size() * 2 * layout_.memory_words() ||
            (trace_row != no_inference_trace && (!layout_.full_complex || trace_row >= input.size())))
            return false;
        std::array<bool, inference_banks * classes> requested{};
        unsigned needed = 0;
        for (const auto &entry : input) {
            const unsigned bank = entry.model / classes;
            if (bank >= banks.size() || !banks[bank].expanded)
                return false;
            requested[entry.model] = true;
            needed = std::max(needed, entry.model + 1);
        }
        if (needed > resident_roles_) {
            try {
                auto rows = buffer(needed * layout_.parameters, value_bytes(),
                                   D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
                auto packed = buffer(needed * layout_.parameters, value_bytes(),
                                     D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
                models_ = std::move(rows);
                models_forward_ = std::move(packed);
                resident_roles_ = needed;
                role_revisions_.fill(0);
            } catch (const std::runtime_error &) {
                return false;
            }
        }
        for (unsigned role = 0; role < needed; ++role) {
            if (!requested[role])
                continue;
            const auto &bank = banks[role / classes];
            if (role_revisions_[role] != bank.revision) {
                const unsigned offset = role * layout_.parameters;
                const auto weights = (*bank.expanded)[role % classes];
                if (weights.size() != layout_.weight_words())
                    return false;
                upload(models_, std::as_bytes(weights), offset * value_bytes());
                pack_forward(models_, models_forward_, offset);
                role_revisions_[role] = bank.revision;
            }
        }
        wide_input_.resize(input.size() * input_words());
        for (unsigned i = 0; i < input.size(); ++i) {
            auto *row = wide_input_.data() + i * input_words();
            std::memcpy(row, input[i].observation.data(), sizeof(Observation));
            std::memcpy(row + features, recurrent.data() + i * 2 * layout_.memory_words(),
                        2 * layout_.memory_words() * sizeof(float));
            row[input_words() - 2] = input[i].model;
            row[input_words() - 1] = input[i].focus_mask;
        }
        run_inference(std::as_bytes(std::span(wide_input_)), static_cast<unsigned>(input.size()), trace_row);
        return true;
    }

    Poll read_expanded_inference(std::span<float> output, std::span<float> trace) override {
        const auto result = read(inference_done_.get(), output_read_.get(), std::as_writable_bytes(output));
        if (result != Poll::Ready || trace.empty())
            return result;
        if (!trace_read_ || trace.size_bytes() != layout_.trace_values() * value_bytes())
            return Poll::Failed;
        return read(inference_done_.get(), trace_read_.get(), std::as_writable_bytes(trace));
    }

    bool submit_training(const Weights &online, const Weights &target, std::span<const Sequence> batch) override {
        return !wide_ && submit_batch(online, target, batch, 1.f, false, {});
    }

    bool submit_grokfast_training(const Weights &online, const Weights &target, std::span<const Sequence> batch,
                                  const Weights *average) override {
        return !wide_ && submit_batch(online, target, batch, 1.f, true, average ? std::span(*average) : std::span<const float>{});
    }

    Poll read_training(Weights &weights) override {
        return read(training_done_.get(), updated_read_.get(), std::as_writable_bytes(std::span(weights)));
    }

    Poll read_grokfast_training(Weights &weights, Weights &average) override {
        return read(training_done_.get(), updated_read_.get(), std::as_writable_bytes(std::span(weights)),
                    std::as_writable_bytes(std::span(average)));
    }

    bool submit_expanded_training(std::span<const float> online, std::span<const float> target,
                                  std::span<const Sequence> batch, float scale, bool grokfast,
                                  std::span<const float> average, unsigned role, bool shared,
                                  std::uint64_t online_revision) override {
        return wide_ && submit_batch(online, target, batch, scale, grokfast, average, role, shared, online_revision);
    }

    Poll read_expanded_training(std::span<float> weights, std::span<float> average) override {
        return read(training_done_.get(), updated_read_.get(), std::as_writable_bytes(weights), std::as_writable_bytes(average));
    }

    void commit_expanded_update(std::uint64_t revision) override {
        auto pending = pending_update_;
        if (pending.ema_role >= classes)
            return;
        if (revision && models_.storage) {
            for (unsigned role = 0; role < classes; ++role)
                if (role_revisions_[role] == revision - 1) {
                    pending.live_roles |= 1u << role;
                    role_revisions_[role] = revision;
                }
        }
        if (pending.grokfast_mode >= 3 || pending.live_roles) {
            set_constants(pending);
            std::array<ID3D11ShaderResourceView *, 10> inputs{updated_.read.get()};
            inputs[4] = train_weights_.read.get();
            inputs[9] = shared_flags_.read.get();
            dispatch(commit_update_.get(), (layout_.parameters + 127) / 128, inputs,
                     {layout_.full_complex ? nullptr : models_.write.get(), nullptr, nullptr,
                      models_forward_.write.get(), averages_.write.get(), layout_.full_complex ? models_.write.get() : nullptr});
        }
        if (pending.grokfast_mode >= 3) {
            class_averaged_[pending.ema_role] = true;
            shared_averaged_ |= pending.ema_shared != 0;
        }
        pending_update_.ema_role = classes;
    }

  private:
    unsigned value_bytes() const { return layout_.components() * sizeof(float); }
    unsigned input_words() const { return features + 2 * layout_.memory_words() + 2; }
    unsigned output_words() const { return layout_.output_words(); }

    void set_constants(const Batch &constants) {
        context_->UpdateSubresource(constants_.get(), 0, nullptr, &constants, 0, 0);
        auto *cb = constants_.get();
        context_->CSSetConstantBuffers(0, 1, &cb);
    }

    void pack_forward(const Buffer &source, const Buffer &destination, unsigned offset) {
        set_constants(Batch{.count = 0, .examples = 0, .weight_offset = offset});
        dispatch(pack_.get(), (layout_.output_offset + 127) / 128, {source.read.get()}, {nullptr, destination.write.get()});
    }

    void run_inference(std::span<const std::byte> input, unsigned count, unsigned trace_row = no_inference_trace) {
        upload(input_, input);
        if (layout_.full_complex)
            set_constants(Batch{.count = count, .examples = 0, .trace_row = trace_row});
        dispatch(inference_.get(), count,
                 {models_.read.get(), input_.read.get(), nullptr, nullptr, models_forward_.read.get()},
                 {output_.write.get(), nullptr, inference_trace_.write.get()});
        const D3D11_BOX used{0, 0, 0, count * output_words() * unsigned(sizeof(float)), 1, 1};
        context_->CopySubresourceRegion(output_read_.get(), 0, 0, 0, 0, output_.storage.get(), 0, &used);
        if (trace_row != no_inference_trace)
            context_->CopyResource(trace_read_.get(), inference_trace_.storage.get());
        context_->End(inference_done_.get());
        context_->Flush();
    }

    unsigned resident_target(std::span<const float> weights) {
        auto cached = std::ranges::find(targets_, weights.data(), &TargetUpload::source);
        if (cached == targets_.end()) {
            cached = std::ranges::find(targets_, nullptr, &TargetUpload::source);
            if (cached == targets_.end())
                cached = targets_.begin() + next_target_slot_++ % targets_.size();
            cached->source = weights.data();
        }
        const unsigned offset = layout_.parameters * (2 + static_cast<unsigned>(cached - targets_.begin()));
        if (cached->weights.size() != weights.size() ||
            std::memcmp(cached->weights.data(), weights.data(), weights.size_bytes()) != 0) {
            cached->weights.assign(weights.begin(), weights.end());
            upload(train_weights_, std::as_bytes(weights), offset * value_bytes());
            pack_forward(train_weights_, train_forward_, offset);
        }
        return offset;
    }

    bool prepare_averages() {
        if (averages_.storage)
            return true;
        try {
            const unsigned parameters = layout_.parameters;
            auto averages = buffer((classes + 1) * parameters, value_bytes(),
                                   D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
            const UINT clear[4]{};
            context_->ClearUnorderedAccessViewUint(averages.write.get(), clear);
            std::vector<std::uint32_t> flags((parameters + 31) / 32);
            mark_shared_parameters(flags, size_);
            auto shared = buffer(static_cast<unsigned>(flags.size()), sizeof(std::uint32_t), D3D11_BIND_SHADER_RESOURCE);
            upload(shared, std::as_bytes(std::span(flags)));
            averages_ = std::move(averages);
            shared_flags_ = std::move(shared);
        } catch (const std::bad_alloc &) {
            return false;
        } catch (const std::runtime_error &) {
            return false;
        }
        return true;
    }

    bool submit_batch(std::span<const float> online, std::span<const float> target, std::span<const Sequence> batch,
                      float scale, bool grokfast, std::span<const float> average,
                      unsigned role = classes, bool shared = false, std::uint64_t online_revision = 0) {
        if (!backprop_ || batch.empty() || batch.size() > training_batch || online.size() != layout_.weight_words() ||
            target.size() != online.size() || (!average.empty() && average.size() != online.size()))
            return false;
        const unsigned parameters = layout_.parameters, bytes_per_bank = parameters * value_bytes();
        Batch constants{static_cast<unsigned>(batch.size()), training_examples(batch), training_rate(batch) * scale,
                              grokfast ? (average.empty() ? 1u : 2u) : 0u};
        if (!constants.examples)
            return false;
        const bool resident_average = wide_ && grokfast && role < classes;
        constants.ema_role = role;
        constants.ema_shared = shared ? 1u : 0u;
        if (wide_ && (resident_average || shared) && !prepare_averages())
            return false;
        if (resident_average) {
            // The shared history applies across classes. A new class starts
            // with zero private history once there is a shared average.
            constants.grokfast_mode = (shared ? shared_averaged_ : class_averaged_[role]) ? 4u : 3u;
        }
        // Full Complex commits the accepted weights to inference in both layouts.
        const bool resident_online = layout_.full_complex && role < classes && role < resident_roles_ &&
                                     online_revision && role_revisions_[role] == online_revision;
        if (resident_online) {
            const unsigned offset = role * bytes_per_bank;
            const D3D11_BOX row{offset, 0, 0, offset + bytes_per_bank, 1, 1};
            const D3D11_BOX packed{offset, 0, 0, offset + layout_.output_offset * value_bytes(), 1, 1};
            context_->CopySubresourceRegion(train_weights_.storage.get(), 0, 0, 0, 0, models_.storage.get(), 0, &row);
            context_->CopySubresourceRegion(train_forward_.storage.get(), 0, 0, 0, 0, models_forward_.storage.get(), 0,
                                            &packed);
        } else {
            upload(train_weights_, std::as_bytes(online));
            if (wide_)
                pack_forward(train_weights_, train_forward_, 0);
        }
        if (wide_)
            constants.weight_offset = resident_target(target);
        else
            upload(train_weights_, std::as_bytes(target), bytes_per_bank);
        if (!average.empty())
            upload(train_weights_, std::as_bytes(average), (wide_ ? 1 : 2) * bytes_per_bank);
        upload(replay_, std::as_bytes(batch));
        set_constants(constants);
        if (wide_) {
            const unsigned frames = 2 * constants.count * sequence_steps;
            dispatch(prepare_.get(), frames,
                     {train_weights_.read.get(), nullptr, replay_.read.get(), nullptr, train_forward_.read.get()},
                     {nullptr, nullptr, prepared_.write.get()});
            const std::array<ID3D11ShaderResourceView *, 10> inputs{
                train_weights_.read.get(), nullptr, replay_.read.get(), nullptr, train_forward_.read.get(),
                nullptr, prepared_.read.get()};
            const std::array<ID3D11UnorderedAccessView *, 6> outputs{
                nullptr, nullptr, history_.write.get(), rollouts_.write.get()};
            dispatch(rollout_replay_.get(), 6 * constants.count, inputs, outputs);
            dispatch(score_replay_.get(), constants.count * (2 * learn_steps + 1), inputs, outputs);
        }
        dispatch(backprop_.get(), constants.count,
                 {train_weights_.read.get(), nullptr, replay_.read.get(), nullptr, train_forward_.read.get(),
                  nullptr, nullptr, rollouts_.read.get()},
                 {nullptr, gradient_.write.get(), history_.write.get()});
        if (wide_)
            dispatch(encode_backward_.get(), constants.count * learn_steps,
                     {train_weights_.read.get(), nullptr, replay_.read.get()}, {nullptr, nullptr, history_.write.get()});
        dispatch(update_.get(), (parameters + 127) / 128,
                 {train_weights_.read.get(), nullptr, nullptr, gradient_.read.get(), nullptr, history_.read.get(),
                  nullptr, nullptr, averages_.read.get(), shared_flags_.read.get()},
                 {nullptr, updated_.write.get()});
        pending_update_ = constants;
        const auto bytes = bytes_per_bank * (grokfast && !resident_average ? 2u : 1u);
        const D3D11_BOX slice{0, 0, 0, static_cast<unsigned>(bytes), 1, 1};
        context_->CopySubresourceRegion(updated_read_.get(), 0, 0, 0, 0, updated_.storage.get(), 0, &slice);
        context_->End(training_done_.get());
        context_->Flush();
        return true;
    }

  public:
    std::string_view device() const override { return name_; }
    bool sight_available() const override { return sight_shader_ != nullptr; }
    std::string_view sight_error() const override { return sight_error_; }

    bool submit_sight(const SightScene &scene, std::span<const SightRay> rays) override {
        const auto &terrain = scene.terrain;
        if (!sight_available() || rays.empty() || rays.size() > max_sight_rays ||
            scene.structures.size() > max_sight_nodes || !terrain.side || terrain.side > 1024 ||
            terrain.heights.size() != terrain.side * terrain.side || !(terrain.x_step > 0 && terrain.z_step > 0))
            return false;
        if (sight_busy_) {
            const auto status = context_->GetData(sight_done_.get(), nullptr, 0, D3D11_ASYNC_GETDATA_DONOTFLUSH);
            if (status == S_FALSE)
                return false;
            if (FAILED(status)) {
                sight_shader_.reset();
                sight_error_ = "DirectCompute sight dispatch failed";
                return false;
            }
            sight_busy_ = false;
        }
        if (scene.world != sight_world_ || terrain.heights.size() != sight_cells_) {
            try {
                if (terrain.heights.size() != sight_cells_)
                    sight_terrain_ = buffer(static_cast<unsigned>(terrain.heights.size()), sizeof(terrain.heights[0]),
                                            D3D11_BIND_SHADER_RESOURCE);
                context_->UpdateSubresource(sight_terrain_.storage.get(), 0, nullptr, terrain.heights.data(), 0, 0);
                sight_cells_ = terrain.heights.size();
            } catch (const std::exception &failure) {
                sight_error_ = failure.what();
                sight_shader_.reset();
                return false;
            }
        }
        if (!scene.structures.empty() && (scene.world != sight_world_ || scene.revision != sight_revision_))
            upload(sight_nodes_, std::as_bytes(scene.structures));
        sight_world_ = scene.world;
        sight_revision_ = scene.revision;
        sight_count_ = rays.size();
        const SightConstants constants{static_cast<unsigned>(rays.size()), terrain.side,
                                       static_cast<unsigned>(scene.structures.size()), 0,
                                       terrain.x_min, terrain.z_min, 1 / terrain.x_step, 1 / terrain.z_step};
        context_->UpdateSubresource(sight_constants_.get(), 0, nullptr, &constants, 0, 0);
        auto *cb = sight_constants_.get();
        context_->CSSetConstantBuffers(0, 1, &cb);
        upload(sight_rays_, std::as_bytes(rays));
        dispatch(sight_shader_.get(), (constants.count + sight_group_size - 1) / sight_group_size,
                 {sight_rays_.read.get(), sight_terrain_.read.get(), sight_nodes_.read.get()},
                 {sight_verdicts_.write.get(), nullptr});
        const D3D11_BOX used{0, 0, 0, constants.count * static_cast<unsigned>(sizeof(SightVerdict)), 1, 1};
        context_->CopySubresourceRegion(sight_read_.get(), 0, 0, 0, 0, sight_verdicts_.storage.get(), 0, &used);
        context_->End(sight_done_.get());
        context_->Flush();
        sight_busy_ = true;
        return true;
    }

    Poll read_sight(std::span<SightVerdict> result) override {
        if (!sight_busy_ || result.size() != sight_count_)
            return Poll::Failed;
        const auto status = read(sight_done_.get(), sight_read_.get(), std::as_writable_bytes(result));
        sight_busy_ = status == Poll::Busy;
        if (status == Poll::Failed) {
            sight_shader_.reset();
            sight_error_ = "DirectCompute sight readback failed";
        }
        return status;
    }

  private:
    std::string adapter_name() {
        IDXGIDevice *raw = nullptr;
        if (FAILED(device_->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void **>(&raw))))
            return "DirectCompute";
        Com<IDXGIDevice> dxgi(raw);
        IDXGIAdapter *adapter = nullptr;
        if (FAILED(dxgi->GetAdapter(&adapter)))
            return "DirectCompute";
        Com<IDXGIAdapter> owner(adapter);
        DXGI_ADAPTER_DESC description{};
        char name[256]{};
        if (FAILED(adapter->GetDesc(&description)) ||
            !WideCharToMultiByte(CP_UTF8, 0, description.Description, -1, name, sizeof(name), nullptr, nullptr))
            return "DirectCompute";
        return std::string("DirectCompute · ") + name;
    }

    Com<ID3D11ComputeShader> compile(const char *entry) {
        // Match the cs_5_0 training shader's groupshared storage, including the
        // single state before the trainable suffix and four gate values per cell.
        constexpr auto shared_words = features + encoded_features + 4 * width + 6 * memory_width +
            score_count + sense_rows + sense_actions + focus_rows + focus_actions + 6 * sequence_steps + 1 +
            learn_steps * (width + 2) + (6 * learn_steps + 2) * memory_width + learn_steps * aim_choices +
            retention_rows + 2 * (search_values + observed_contact_count);
        static_assert(shared_words <= D3D11_CS_TGSM_REGISTER_COUNT);
        static_assert(sense_rows <= memory_width &&
                      focus_actions <= memory_width && score_count <= memory_width);
        const auto &layout = layout_;
        const std::array values{features, layout.width, actions, layout.parameters, layout.lstm_offset,
                                layout.decide_offset, layout.output_offset,
                                sequence_steps, burn_in, scalar_features, contact_features, contacts_per_side,
                                contact_width, layout.contact_encoder_offset, layout.encoded_features,
                                static_cast<unsigned>(EffectFeatures), observed_effects_per_side, effect_width,
                                layout.effect_encoder_offset, PositiveEffects, static_cast<unsigned>(EffectStacks), effect_groups,
                                layout.memory_width, layout.extra_width, layout.extra_lstm_offset,
                                sense_actions, sense_key_features, layout.sense_offset,
                                static_cast<unsigned>(sense_contact_features[0]), static_cast<unsigned>(sense_contact_features[1]),
                                static_cast<unsigned>(sense_contact_features[2]), static_cast<unsigned>(sense_contact_features[3]),
                                static_cast<unsigned>(sense_contact_features[4]), static_cast<unsigned>(sense_contact_features[5]),
                                static_cast<unsigned>(sense_contact_features[6]), static_cast<unsigned>(sense_contact_features[7]),
                                static_cast<unsigned>(sense_contact_features[8]), layout.focus_offset, layout.aim_offset, aim_choices,
                                static_cast<unsigned>(TargetYawError), static_cast<unsigned>(TargetPitchError),
                                static_cast<unsigned>(AimObjective::Combat), static_cast<unsigned>(AimObjective::Alignment),
                                static_cast<unsigned>(wide_), static_cast<unsigned>(layout.complex_input),
                                layout.base_parameters, static_cast<unsigned>(VelocityRight), static_cast<unsigned>(VelocityForward),
                                classes, static_cast<unsigned>(layout.full_complex), layout.residual_width,
                                layout.residual_offset, layout.residual_projection_offset,
                                LifeSeed, LifeSeedImaginary, NeutralContacts, neutral_contacts,
                                static_cast<unsigned>(SenseReplySlot), SenseReplyGroup,
                                static_cast<unsigned>(TargetBearingCos), static_cast<unsigned>(TargetBearingSin),
                                static_cast<unsigned>(TargetVelocityForward), static_cast<unsigned>(TargetVelocityRight),
                                static_cast<unsigned>(TargetRange), static_cast<unsigned>(Facing), static_cast<unsigned>(FacingSide),
                                complex_contact_features, static_cast<unsigned>(layout.duel),
                                static_cast<unsigned>(OwnWindupLeft), timing_features, layout.attention_parameters,
                                attention_query_inputs, attention_key_inputs,
                                static_cast<unsigned>(AimForward), static_cast<unsigned>(AimRight),
                                static_cast<unsigned>(ProjectileForward), static_cast<unsigned>(ProjectileRight),
                                static_cast<unsigned>(ObjectiveForward), static_cast<unsigned>(ObjectiveRight),
                                static_cast<unsigned>(ChannelForward), static_cast<unsigned>(ChannelRight),
                                static_cast<unsigned>(DestinationForward), static_cast<unsigned>(DestinationRight),
                                static_cast<unsigned>(FirstGroundEffect), static_cast<unsigned>(GroundEffectFeatures),
                                static_cast<unsigned>(GroundForward), static_cast<unsigned>(GroundRight), observed_ground_effects,
                                static_cast<unsigned>(Windup), static_cast<unsigned>(Recovery),
                                static_cast<unsigned>(layout.gated_residual), layout.residual_gate_offset,
                                layout.life_seed_column(), layout.combat_column(), static_cast<unsigned>(OwnCombat),
                                static_cast<unsigned>(layout.complex_aim), layout.complex_aim_offset,
                                layout.complex_aim_column(), static_cast<unsigned>(ComplexAimHeads),
                                static_cast<unsigned>(CoarseSensitivity), static_cast<unsigned>(FineSensitivity),
                                static_cast<unsigned>(PositiveDirection), static_cast<unsigned>(NegativeDirection),
                                static_cast<unsigned>(SteeringYawError), static_cast<unsigned>(SteeringYawMotion),
                                static_cast<unsigned>(SteeringTurnBudget), static_cast<unsigned>(AimObjective::Complex),
                                static_cast<unsigned>(layout.terrain_sensing), layout.terrain_column(), terrain_input_columns,
                                static_cast<unsigned>(MapX), layout.terrain_sense_offset, first_terrain_request, terrain_targets,
                                static_cast<unsigned>(TerrainTargets), static_cast<unsigned>(PointFeatures),
                                static_cast<unsigned>(CanProbeTerrain), layout.perception_column(), layout.search_offset,
                                layout.retention_offset, search_values, search_context_features, observed_contact_count,
                                static_cast<unsigned>(TargetYawCos), static_cast<unsigned>(LookYawCos),
                                static_cast<unsigned>(AimYawError), static_cast<unsigned>(SearchNearReal),
                                static_cast<unsigned>(PitchLock), static_cast<unsigned>(Relation), static_cast<unsigned>(KnownDead),
                                layout.water_column(), static_cast<unsigned>(OwnWaterReal), static_cast<unsigned>(OwnWaterImaginary),
                                layout.count_column(), static_cast<unsigned>(SearchFriendlyCount)};
        constexpr std::array names{"FEATURES", "WIDTH", "ACTIONS", "PARAMETERS", "LSTM_OFFSET", "DECIDE_OFFSET",
                                   "OUTPUT_OFFSET", "SEQUENCE", "BURN_IN", "SCALARS", "CONTACT_FEATURES", "CONTACTS",
                                   "CONTACT_WIDTH", "CONTACT_OFFSET", "ENCODED_FEATURES", "EFFECT_FEATURES", "EFFECTS",
                                   "EFFECT_WIDTH", "EFFECT_OFFSET", "EFFECT_OBSERVATIONS", "EFFECT_STACKS", "EFFECT_GROUPS",
                                   "MEMORY_WIDTH", "MEMORY_BLOCK", "EXTRA_LSTM_OFFSET", "SENSE_ACTIONS", "SENSE_KEYS", "SENSE_OFFSET",
                                   "SENSE_TARGET", "SENSE_RANGE", "SENSE_RIGHT", "SENSE_FORWARD", "SENSE_HEALTH",
                                   "SENSE_GUARD", "SENSE_VISIBLE", "SENSE_RANGED", "SENSE_SUMMONED", "FOCUS_OFFSET",
                                   "AIM_OFFSET", "AIM_CHOICES", "TARGET_YAW", "TARGET_PITCH",
                                   "AIM_COMBAT", "AIM_ALIGNMENT", "WIDE", "COMPLEX_KIND", "BASE_PARAMETERS",
                                   "VELOCITY_RIGHT", "VELOCITY_FORWARD", "CLASSES", "FULL_COMPLEX", "RESIDUAL_WIDTH",
                                   "RESIDUAL_OFFSET", "RESIDUAL_PROJECTION_OFFSET", "LIFE_SEED", "LIFE_SEED_IMAGINARY",
                                   "NEUTRAL_OBSERVATIONS", "NEUTRAL_CONTACTS", "SENSE_REPLY_SLOT", "SENSE_REPLY_GROUP",
                                   "TARGET_BEARING_COS", "TARGET_BEARING_SIN", "TARGET_VELOCITY_FORWARD", "TARGET_VELOCITY_RIGHT",
                                   "TARGET_RANGE", "CONTACT_FACING", "CONTACT_FACING_SIDE",
                                   "CONTACT_GEOMETRY_FEATURES", "DUEL", "TIMING_OBSERVATIONS", "TIMING_FEATURES",
                                   "ATTENTION_PARAMETERS", "QUERY_INPUTS", "KEY_INPUTS", "AIM_FORWARD", "AIM_RIGHT",
                                   "PROJECTILE_FORWARD", "PROJECTILE_RIGHT", "OBJECTIVE_FORWARD", "OBJECTIVE_RIGHT",
                                   "CHANNEL_FORWARD", "CHANNEL_RIGHT", "DESTINATION_FORWARD", "DESTINATION_RIGHT",
                                   "FIRST_GROUND_EFFECT", "GROUND_EFFECT_STRIDE", "GROUND_FORWARD", "GROUND_RIGHT",
                                   "GROUND_EFFECTS", "CONTACT_WINDUP", "CONTACT_RECOVERY", "GATED_RESIDUAL", "RESIDUAL_GATE_OFFSET",
                                   "LIFE_SEED_COLUMN", "COMBAT_COLUMN", "OWN_COMBAT",
                                   "COMPLEX_AIM", "STEERING_OFFSET", "STEERING_COLUMN", "STEERING_HEADS",
                                   "COARSE_SENSITIVITY", "FINE_SENSITIVITY", "POSITIVE_DIRECTION", "NEGATIVE_DIRECTION",
                                   "STEERING_YAW_ERROR", "STEERING_YAW_MOTION", "STEERING_TURN_BUDGET", "AIM_COMPLEX",
                                   "TERRAIN_SENSING", "TERRAIN_COLUMN", "TERRAIN_COLUMNS", "TERRAIN_OBSERVATION",
                                   "TERRAIN_SENSE_OFFSET", "FIRST_TERRAIN_REQUEST", "TERRAIN_TARGET_COUNT",
                                   "TERRAIN_TARGET_OFFSET", "TERRAIN_POINT_FEATURES", "TERRAIN_READY",
                                   "PERCEPTION_COLUMN", "SEARCH_OFFSET", "RETENTION_OFFSET", "SEARCH_VALUES", "SEARCH_CONTEXT_FEATURES",
                                   "OBSERVED_CONTACTS", "TARGET_YAW_COS", "LOOK_YAW_COS", "LOOK_YAW_ERROR", "SEARCH_CONTEXT",
                                   "PITCH_LOCK", "CONTACT_RELATION", "CONTACT_DEAD", "WATER_COLUMN", "WATER_REAL", "WATER_IMAGINARY",
                                   "COUNT_COLUMN", "SEARCH_COUNTS"};
        static_assert(values.size() == names.size());
        std::array<std::string, values.size()> numbers;
        std::array<D3D_SHADER_MACRO, values.size() + 2> macros{};
        for (unsigned i = 0; i < values.size(); ++i) {
            numbers[i] = std::to_string(values[i]);
            macros[i] = {names[i], numbers[i].c_str()};
        }
        const auto fine_step = std::to_string(fine_aim_step);
        macros[values.size()] = {"AIM_FINE_STEP", fine_step.c_str()};
        static const std::string source = std::string(binary_loss_shader) + combat_gpu_shader;
        return compile_shader(source.c_str(), "combat_gpu.hlsl", entry, macros.data());
    }

    Com<ID3D11ComputeShader> compile_shader(const char *source, const char *file, const char *entry,
                                          const D3D_SHADER_MACRO *macros) {
        using Key = std::pair<NetworkSize, std::string_view>;
        const Key key{std::string_view(entry) == "sight" ? NetworkSize::Compact : size_, entry};
        // The programs depend only on the native source and layout. Keep the
        // bytecode across matches, with each learner owning its device state.
        static std::mutex mutex;
        static std::map<Key, std::vector<std::byte>> cache;
        const auto &bytes = [&]() -> const std::vector<std::byte> & {
            const std::lock_guard lock(mutex);
            const auto found = cache.find(key);
            if (found != cache.end())
                return found->second;
            const auto compile = compiler_.load<decltype(&D3DCompile)>("D3DCompile");
            ID3DBlob *binary = nullptr, *errors = nullptr;
            const auto result = compile(source, std::strlen(source), file, macros,
                                        nullptr, entry, "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &binary, &errors);
            const Com<ID3DBlob> bytecode(binary), messages(errors);
            if (FAILED(result))
                throw std::runtime_error(std::string("DirectCompute shader ") + entry + ": " +
                    (errors ? static_cast<const char *>(errors->GetBufferPointer()) : "compile failed"));
            const auto *begin = static_cast<const std::byte *>(binary->GetBufferPointer());
            return cache.emplace(key, std::vector(begin, begin + binary->GetBufferSize())).first->second;
        }();
        ID3D11ComputeShader *shader = nullptr;
        check(device_->CreateComputeShader(bytes.data(), bytes.size(), nullptr, &shader),
              "Could not create combat compute shader");
        return Com<ID3D11ComputeShader>(shader);
    }

    Buffer buffer(unsigned count, unsigned stride, unsigned flags) {
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = count * stride;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = flags;
        if (flags != D3D11_BIND_CONSTANT_BUFFER) {
            desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
            desc.StructureByteStride = stride;
        }
        ID3D11Buffer *storage = nullptr;
        check(device_->CreateBuffer(&desc, nullptr, &storage), "Could not allocate combat compute buffer");
        Buffer result;
        result.storage.reset(storage);
        if (flags & D3D11_BIND_SHADER_RESOURCE) {
            D3D11_SHADER_RESOURCE_VIEW_DESC view{};
            view.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
            view.Buffer.NumElements = count;
            ID3D11ShaderResourceView *read = nullptr;
            check(device_->CreateShaderResourceView(storage, &view, &read), "Could not bind combat compute input");
            result.read.reset(read);
        }
        if (flags & D3D11_BIND_UNORDERED_ACCESS) {
            D3D11_UNORDERED_ACCESS_VIEW_DESC view{};
            view.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
            view.Buffer.NumElements = count;
            ID3D11UnorderedAccessView *write = nullptr;
            check(device_->CreateUnorderedAccessView(storage, &view, &write), "Could not bind combat compute output");
            result.write.reset(write);
        }
        return result;
    }

    Com<ID3D11Buffer> staging(unsigned bytes) {
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = bytes;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ID3D11Buffer *staging = nullptr;
        check(device_->CreateBuffer(&desc, nullptr, &staging), "Could not allocate compute readback buffer");
        return Com<ID3D11Buffer>(staging);
    }

    Com<ID3D11Query> query() {
        const D3D11_QUERY_DESC desc{D3D11_QUERY_EVENT, 0};
        ID3D11Query *query = nullptr;
        check(device_->CreateQuery(&desc, &query), "Could not allocate compute completion query");
        return Com<ID3D11Query>(query);
    }

    void upload(const Buffer &buffer, std::span<const std::byte> bytes, unsigned offset = 0) {
        const D3D11_BOX box{offset, 0, 0, offset + static_cast<unsigned>(bytes.size()), 1, 1};
        context_->UpdateSubresource(buffer.storage.get(), 0, &box, bytes.data(), 0, 0);
    }

    void dispatch(ID3D11ComputeShader *shader, unsigned groups, std::array<ID3D11ShaderResourceView *, 10> inputs,
                  std::array<ID3D11UnorderedAccessView *, 6> outputs) {
        context_->CSSetShader(shader, nullptr, 0);
        context_->CSSetShaderResources(0, inputs.size(), inputs.data());
        context_->CSSetUnorderedAccessViews(0, outputs.size(), outputs.data(), nullptr);
        context_->Dispatch(groups, 1, 1);
        inputs.fill(nullptr);
        outputs.fill(nullptr);
        context_->CSSetUnorderedAccessViews(0, outputs.size(), outputs.data(), nullptr);
        context_->CSSetShaderResources(0, inputs.size(), inputs.data());
    }

    Poll read(ID3D11Query *event, ID3D11Buffer *buffer, std::span<std::byte> output,
              std::span<std::byte> tail = {}) {
        const auto result = context_->GetData(event, nullptr, 0, D3D11_ASYNC_GETDATA_DONOTFLUSH);
        if (result == S_FALSE)
            return Poll::Busy;
        if (FAILED(result))
            return Poll::Failed;
        D3D11_MAPPED_SUBRESOURCE mapped{};
        const auto status = context_->Map(buffer, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
        if (status == DXGI_ERROR_WAS_STILL_DRAWING)
            return Poll::Busy;
        if (FAILED(status))
            return Poll::Failed;
        std::memcpy(output.data(), mapped.pData, output.size());
        if (!tail.empty())
            std::memcpy(tail.data(), static_cast<const std::byte *>(mapped.pData) + output.size(), tail.size());
        context_->Unmap(buffer, 0);
        return Poll::Ready;
    }

    const NetworkSize size_;
    const NetworkLayout layout_;
    const bool wide_;
    Library d3d_{L"d3d11.dll"}, compiler_{L"d3dcompiler_47.dll"};
    Com<ID3D11Device> device_;
    Com<ID3D11DeviceContext> context_;
    Com<ID3D11ComputeShader> inference_, backprop_, update_, pack_, prepare_, rollout_replay_, score_replay_, encode_backward_;
    Com<ID3D11ComputeShader> commit_update_;
    Buffer models_, input_, output_, train_weights_, replay_, gradient_, updated_;
    Buffer models_forward_, train_forward_, history_, prepared_, rollouts_;
    Buffer averages_, shared_flags_;
    Buffer inference_trace_;
    Com<ID3D11Buffer> output_read_, updated_read_, trace_read_, constants_;
    Com<ID3D11Query> inference_done_, training_done_;
    std::string name_;
    std::array<std::uint64_t, inference_banks> revisions_{};
    unsigned resident_roles_ = 0;
    std::array<std::uint64_t, inference_banks * classes> role_revisions_{};
    std::vector<std::uint32_t> wide_input_;
    std::array<TargetUpload, classes> targets_;
    unsigned next_target_slot_ = 0;
    Batch pending_update_{.count = 0, .examples = 0, .ema_role = classes};
    std::array<bool, classes> class_averaged_{};
    bool shared_averaged_ = false;
    Com<ID3D11ComputeShader> sight_shader_;
    Buffer sight_rays_, sight_nodes_, sight_terrain_, sight_verdicts_;
    Com<ID3D11Buffer> sight_read_, sight_constants_;
    Com<ID3D11Query> sight_done_;
    std::string sight_error_;
    std::uint64_t sight_revision_ = 0;
    std::size_t sight_cells_ = 0;
    std::size_t sight_count_ = 0;
    std::uint32_t sight_world_ = 0;
    bool sight_busy_ = false;
};
} // namespace
#endif

std::unique_ptr<combat_ai::Compute> make_combat_gpu(std::string &error, bool sight, combat_ai::NetworkSize size,
                                                  bool training) {
    if(size == combat_ai::NetworkSize::AutonomousTypedClocked)
        return make_typed_gpu(error,training);
    if(size == combat_ai::NetworkSize::AutonomousComplex)
        return make_autonomous_gpu(error,training);
#ifdef _WIN32
    try {
        if (size != combat_ai::NetworkSize::Compact && combat_ai::network_layout(size).memory_width != 384)
            throw std::runtime_error("No DirectCompute shader for this combat model");
        return std::make_unique<DirectCompute>(sight, size, training);
    } catch (const std::exception &failure) {
        error = failure.what();
    }
#else
    (void)sight;
    (void)size;
    (void)training;
    error = "DirectCompute is unavailable on this platform";
#endif
    return {};
}
} // namespace curved
