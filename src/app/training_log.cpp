#include "app/training_log.hpp"
#include "app/training_metrics.hpp"
#include "ai/combat_checkpoints.hpp"
#include "ai/combat_learner.hpp"
#include "core/path.hpp"
#include "sim/world.hpp"
#include "sim/combat_drill.hpp"
#include <atomic>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <nlohmann/json.hpp>
#include <sstream>
#include <stdexcept>
#include <thread>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace curved {
namespace {
namespace fs=std::filesystem;
using Json=nlohmann::json;
using Clock=std::chrono::steady_clock;
std::atomic_uint64_t next_log{0};
std::string utc(bool compact=false) {
    const auto now=std::chrono::system_clock::now();const auto time=std::chrono::system_clock::to_time_t(now);
    std::tm value{};
#ifdef _WIN32
    gmtime_s(&value,&time);
#else
    gmtime_r(&time,&value);
#endif
    std::ostringstream text;text<<std::put_time(&value,compact?"%Y%m%dT%H%M%SZ":"%Y-%m-%dT%H:%M:%SZ");return text.str();
}
unsigned process_id() {
#ifdef _WIN32
    return static_cast<unsigned>(_getpid());
#else
    return static_cast<unsigned>(getpid());
#endif
}
std::string duration_text(double seconds) {
    const auto value=static_cast<std::uint64_t>(std::max(0.,seconds));std::ostringstream text;
    if(value>=86400) text<<value/86400<<"d ";
    text<<(value/3600)%24<<"h "<<(value/60)%60<<"m "<<value%60<<"s";return text.str();
}
unsigned atomic_json(const fs::path &path,const Json &data) {
    auto temporary=path;temporary+=".tmp";
    std::ofstream stream(filesystem_io_path(temporary),std::ios::binary|std::ios::trunc);
    stream<<data.dump(2)<<'\n';stream.close();if(!stream) throw std::runtime_error("Could not write "+utf8_path(path));
    const auto source=filesystem_io_path(temporary),destination=filesystem_io_path(path);
    // Windows scanners/readers may briefly deny replacement. Keep the complete
    // temporary file and retry for at most 126 ms; permanent I/O errors still
    // stop this observer visibly without changing the simulation.
    std::error_code error;
    for(unsigned attempt=0;;++attempt) {
        fs::rename(source,destination,error);
        if(!error) return attempt;
        if(attempt==6 || (error!=std::errc::permission_denied && error!=std::errc::device_or_resource_busy))
            throw fs::filesystem_error("Training log atomic replacement failed",source,destination,error);
        std::this_thread::sleep_for(std::chrono::milliseconds(2U<<attempt));
    }
}
Json checkpoint_header(const fs::path &path) {
    std::ifstream stream(filesystem_io_path(path),std::ios::binary);
    const auto header=combat_ai::read_checkpoint_header(stream);
    if(!header) return {{"present",false}};
    return {{"present",true},{"version",std::to_string(header->version)},{"compatibility",std::to_string(header->compatibility)},
        {"payload_digest",std::to_string(header->digest)},{"trained_mask",header->progress.trained},{"updates",header->progress.updates},
        {"validation_scope","header only; full load/save validation belongs to the checkpoint owner"}};
}
}
struct TrainingLog::Impl {
    fs::path checkpoint,assets,root,directory;
    std::string copy,id,state="pending",error,last_event;
    TrainingLogLimits limits;
    std::ofstream stream;
    std::uint64_t bytes=0,segment_bytes=0,rows=0,world_epoch=0,last_round=0,last_rejected=0,last_missed=0,io_retries=0;
    unsigned segment=0;
    std::array<std::uint64_t,combat_ai::classes> submitted{},completed{};
    std::string last_status;
    Json context=Json::object();
    Clock::time_point began=Clock::now(),last_snapshot=began;
    Clock::time_point last_poll=began,last_heartbeat=began,last_anomaly=began;
    std::uint64_t time_epoch=0,time_tick=0;
    double base_wall=0,base_active_wall=0,base_simulation=0,wall_seconds=0,active_wall_seconds=0,simulation_seconds=0;
    bool last_paused=false,last_fast=false,time_initialized=false,totals_ready=false,finished=false;
    std::string historical_scope="since logging enabled",active_scope="since logging enabled";

    Impl(fs::path path,fs::path content,std::string model_copy,TrainingLogLimits cap,double historical_simulation)
        :checkpoint(std::move(path)),assets(std::move(content)),root(checkpoint.parent_path()/"training-logs"),copy(std::move(model_copy)),limits(cap),
          base_simulation(historical_simulation) {
        if(historical_simulation>0) historical_scope="saved regimen simulation history plus logged sessions";
    }
    Json time_played() const {
        return {{"session_wall_seconds",wall_seconds},{"session_active_wall_seconds",active_wall_seconds},
            {"session_simulated_seconds",simulation_seconds},{"total_wall_seconds",base_wall+wall_seconds},
            {"total_active_wall_seconds",base_active_wall+active_wall_seconds},{"total_simulated_seconds",base_simulation+simulation_seconds},
            {"historical_scope",historical_scope},{"active_wall_scope",active_scope},{"paused",last_paused}};
    }
    void track_time(const World &world,bool paused) {
        const auto now=Clock::now();
        if(time_initialized) {
            const double elapsed=std::chrono::duration<double>(now-last_poll).count();wall_seconds+=elapsed;
            if(!last_paused) active_wall_seconds+=elapsed;
            if(time_epoch==world.epoch() && world.stats().ticks>=time_tick)
                simulation_seconds+=(world.stats().ticks-time_tick)*curved::limits::step;
            else simulation_seconds+=world.stats().ticks*curved::limits::step;
        } else time_initialized=true;
        time_epoch=world.epoch();time_tick=world.stats().ticks;last_poll=now;last_paused=paused;
    }
    Json status() const {
        return {{"schema",1},{"session_id",id},{"pid",process_id()},{"state",state},{"error",error},
            {"updated_utc",utc()},{"directory",utf8_path(directory)},{"rows",rows},{"bytes",bytes},{"segment",segment},
            {"atomic_replace_retries",io_retries},
            {"max_bytes",limits.segment_bytes*limits.segments},{"last_event",last_event},{"context",context},{"time_played",time_played()}};
    }
    void write_status() {
        if(directory.empty()) return;
        const auto data=status();io_retries+=atomic_json(directory/"status.json",data);io_retries+=atomic_json(root/"latest.json",data);
        if(totals_ready) io_retries+=atomic_json(checkpoint.parent_path()/"training-totals-v1.json",{{"schema",1},{"checkpoint",utf8_path(checkpoint)},
            {"wall_seconds",base_wall+wall_seconds},{"active_wall_seconds",base_active_wall+active_wall_seconds},
            {"simulated_seconds",base_simulation+simulation_seconds},{"historical_scope",historical_scope},{"active_wall_scope",active_scope},
            {"updated_utc",utc()},{"session_id",id}});
    }
    void stop(std::string reason) noexcept {
        state="stopped";error=std::move(reason);stream.close();
        std::cerr<<"Training log stopped: "<<error<<". Training continues.\n";
        try {write_status();} catch(...) {}
    }
    void next_segment() {
        if(segment>=limits.segments) throw std::runtime_error("Training log capacity reached; files were preserved");
        if(fs::space(filesystem_io_path(root)).available<limits.minimum_free_bytes)
            throw std::runtime_error("Training log minimum free-space reserve reached");
        std::ostringstream name;name<<"events-"<<std::setw(4)<<std::setfill('0')<<segment<<".jsonl";
        const auto path=directory/name.str();if(fs::exists(filesystem_io_path(path))) throw std::runtime_error("Training log segment already exists");
        stream.close();stream.open(filesystem_io_path(path),std::ios::binary|std::ios::out);
        if(!stream) throw std::runtime_error("Could not open "+utf8_path(path));
        ++segment;segment_bytes=0;
    }
    void append(std::string_view kind,const Json &data) {
        if(state!="running") return;
        Json row{{"schema",1},{"session_id",id},{"sequence",rows+1},{"event",kind},{"utc",utc()},
            {"wall_seconds",std::chrono::duration<double>(Clock::now()-began).count()},{"context",context},
            {"time_played",time_played()},{"data",data}};
        auto line=row.dump();line+='\n';
        if(line.size()>limits.segment_bytes) throw std::runtime_error("Training log record exceeds its segment limit");
        if(segment_bytes+line.size()>limits.segment_bytes) next_segment();
        stream.write(line.data(),static_cast<std::streamsize>(line.size()));stream.flush();
        if(!stream) throw std::runtime_error("Training log write/flush failed");
        segment_bytes+=line.size();bytes+=line.size();++rows;last_event=kind;write_status();
    }
    void open(const World &world,const combat_ai::Learner &learner) {
        if(!limits.segment_bytes || !limits.segments) throw std::runtime_error("Training log limits must be positive");
        fs::create_directories(filesystem_io_path(root));
        id=utc(true)+"-"+std::to_string(process_id())+"-"+std::to_string(++next_log);
        directory=root/id;
        if(!fs::create_directory(filesystem_io_path(directory))) throw std::runtime_error("Training log session directory already exists");
        const auto totals_path=checkpoint.parent_path()/"training-totals-v1.json";
        if(fs::is_regular_file(filesystem_io_path(totals_path))) {
            if(fs::file_size(filesystem_io_path(totals_path))>64*1024) throw std::runtime_error("Training time ledger is oversized; preserved for inspection");
            std::ifstream input(filesystem_io_path(totals_path));Json totals;input>>totals;
            if(totals.value("schema",0)!=1) throw std::runtime_error("Training time ledger schema is unsupported");
            base_wall=totals.at("wall_seconds").get<double>();base_active_wall=totals.at("active_wall_seconds").get<double>();
            base_simulation=totals.at("simulated_seconds").get<double>();
            if(!std::isfinite(base_wall) || !std::isfinite(base_active_wall) || !std::isfinite(base_simulation) ||
               base_wall<0 || base_active_wall<0 || base_simulation<0) throw std::runtime_error("Training time ledger has invalid totals");
            historical_scope=totals.value("historical_scope",historical_scope);active_scope=totals.value("active_wall_scope",active_scope);
        }
        totals_ready=true;
        Json runtime{{"manifest_available",false},{"assets",utf8_path(assets)}};
        const auto manifest=assets.parent_path()/"manifest.json";
        if(fs::is_regular_file(filesystem_io_path(manifest)) && fs::file_size(filesystem_io_path(manifest))<1024*1024) {
            std::ifstream input(filesystem_io_path(manifest));Json value;input>>value;
            for(const auto key:{"build_id","source_sha256","toolchain_sha256","runtime_sha256","executable_sha256"})
                if(value.contains(key)) runtime[key]=value.at(key);
            runtime["manifest_available"]=true;
        }
        Json classes=Json::array();for(const auto &profile:learner.profiles()) classes.push_back(profile.base);
        Json manifest_data{{"schema",1},{"session_id",id},{"pid",process_id()},{"started_utc",utc()},
            {"checkpoint",utf8_path(checkpoint)},{"model_copy",copy},{"family",combat_ai::weight_set_name(learner.weight_set())},
            {"backend",learner.device()},{"class_order",classes},{"initial_checkpoint",checkpoint_header(checkpoint)},
            {"initial_online_weights_digest",std::to_string(learner.digest())},{"runtime",runtime},
            {"initial_world",training_world_metrics(world)},
            {"limits",{{"segment_bytes",limits.segment_bytes},{"segments",limits.segments},
                {"minimum_free_bytes",limits.minimum_free_bytes},{"snapshot_interval_ms",limits.snapshot_interval.count()}}},
            {"control_law",{{"gaussian_stddev",.35},{"button_score","magnitude_squared"},
                {"button_threshold",combat_ai::autonomous_trigger_threshold_squared},{"button_slope",combat_ai::autonomous_trigger_slope}}},
            {"batch_rejection_codes",{{"0","accepted"},{"1","submission failed"},{"2","compute/readback failed"},
                {"3","candidate invalid or superseded by a mode/world change"}}},
            {"semantics",{{"hits","native damage events; periodic effects can contribute"},
                {"accuracy","projectile hits / resolved projectiles; unfinished shots excluded"},
                {"controls","observer aggregates split by Learn/Frozen; no aiming target or training assistance"},
                {"demonstrations","explicit episode labels use a distinct supervised pool; sampled-policy replay retains actual behavior probabilities"},
                {"native_receipts","previous command receipts observed at subsequent decisions; not all commands have a subsequent receipt"},
                {"checkpoint_digest","header payload digest; full tensors are not logged"}}}};
        if(combat_ai::combat_model(learner.weight_set()).typed_clocked()) {
            manifest_data["control_law"]["button_score"]="real_logit";
            manifest_data["control_law"]["button_threshold"]=0;manifest_data["control_law"]["button_slope"]=1;
            manifest_data["training_protocol"]={{"version",2},{"optimizer","centered core Adam after Grokfast"},{"learning_rate",.0005},
                {"beta1",.9},{"beta2",.999},{"epsilon",1.e-8},{"grokfast_decay",.98},{"grokfast_gain",2},
                {"core_feature_mean_decay",.95},{"core_bias_compensation",true},{"core_clock_warmup_updates",16},
                {"positive_request_label_weight",1},{"negative_request_label_weight",.125},
                {"optimizer_resume","per-class moments, feature means, Grokfast averages and replay restart on checkpoint reload"}};
        }
        io_retries+=atomic_json(directory/"manifest.json",manifest_data);state="running";next_segment();
        append("session_start",{{"checkpoint",utf8_path(checkpoint)},{"model_copy",copy}});
    }
    void record_batches(const combat_ai::Learner &learner) {
        const auto &stats=learner.stats();
        for(unsigned role=0;role<combat_ai::classes;++role) {
            const auto &batch=stats.autonomous_batches[role];
            if(batch.sequence!=submitted[role]) {
                append("batch_submitted",{{"class",learner.profiles()[role].base},{"batch",training_batch_metrics(batch)}});
                submitted[role]=batch.sequence;
            }
            const auto &finished=stats.autonomous_completed_batches[role];
            if(finished.completed && finished.sequence!=completed[role]) {
                append("batch_completed",{{"class",learner.profiles()[role].base},{"checkpoint_updates",learner.training_updates()},
                    {"class_updates",learner.training_progress().updates[role]},{"batch",training_batch_metrics(finished)}});
                completed[role]=finished.sequence;
            }
        }
    }
    void poll(const World &world,const combat_ai::Learner &learner,bool force,bool paused) {
        if(finished || state=="closed") return;
        const bool playback_changed=last_paused!=paused || last_fast!=world.fast_forward();
        track_time(world,paused);last_fast=world.fast_forward();
        if(state=="stopped") {
            if(Clock::now()-last_heartbeat>=std::chrono::seconds(30)) {write_status();last_heartbeat=Clock::now();}
            return;
        }
        context={{"world_epoch",world.epoch()},{"map",world.terrain().recipe().id},{"seed",world.terrain().seed()},
            {"simulation_tick",world.stats().ticks},{"simulation_seconds",world.time()},{"fast_forward",world.fast_forward()}};
        const bool initial=state=="pending";if(initial) open(world,learner);
        if(playback_changed) append("playback",{{"paused",paused},{"fast_forward",world.fast_forward()}});
        if(world_epoch!=world.epoch()) {
            world_epoch=world.epoch();last_round=0;append("world_context",training_world_metrics(world));force=true;
        }
        if(const auto *drill=world.combat_drill();drill && drill->last_completed_round()) {
            const auto round=drill->last_completed_round()->round;
            if(round!=last_round) {
                append("drill_round",training_completed_round(world));last_round=round;
            }
        }
        record_batches(learner);
        const auto &stats=learner.stats();
        const std::string current_status(learner.checkpoint_status());
        if(current_status!=last_status || ((stats.rejected_updates!=last_rejected || stats.missed!=last_missed) &&
            Clock::now()-last_anomaly>=std::chrono::seconds(1))) {
            append("learner_status",{{"status",current_status},{"rejected_updates",stats.rejected_updates},{"missed_inferences",stats.missed}});
            last_status=current_status;last_rejected=stats.rejected_updates;last_missed=stats.missed;
            last_anomaly=Clock::now();
        }
        if(initial || force || Clock::now()-last_snapshot>=limits.snapshot_interval) {
            append("snapshot",{{"world",training_world_metrics(world)},{"learner",training_learner_metrics(learner)}});
            last_snapshot=Clock::now();
        }
    }
};
TrainingLog::TrainingLog(fs::path checkpoint,fs::path assets,std::string copy,TrainingLogLimits limits,double historical_simulation)
    :impl_(std::make_unique<Impl>(std::move(checkpoint),std::move(assets),std::move(copy),limits,historical_simulation)) {}
TrainingLog::~TrainingLog() {finish();}
void TrainingLog::poll(const World &world,const combat_ai::Learner &learner,bool force,bool paused) noexcept {
    try {impl_->poll(world,learner,force,paused);} catch(const std::exception &error) {impl_->stop(error.what());}
}
void TrainingLog::checkpoint_saved(const combat_ai::Learner &learner,bool success) noexcept {
    try {
        if(impl_->state=="running") impl_->record_batches(learner);
        event("checkpoint",{{"success",success},{"path",utf8_path(impl_->checkpoint)},{"status",learner.checkpoint_status()},
        {"updates",learner.training_updates()},{"header",checkpoint_header(impl_->checkpoint)}});}
    catch(const std::exception &error) {impl_->stop(error.what());}
}
void TrainingLog::event(std::string_view kind,const Json &data) noexcept {
    try {impl_->append(kind,data);} catch(const std::exception &error) {impl_->stop(error.what());}
}
void TrainingLog::finish() noexcept {
    if(!impl_ || impl_->finished || (impl_->state!="running" && impl_->state!="stopped")) return;
    impl_->finished=true;
    try {
        const auto now=Clock::now();const double elapsed=std::chrono::duration<double>(now-impl_->last_poll).count();
        if(impl_->time_initialized) {impl_->wall_seconds+=elapsed;if(!impl_->last_paused) impl_->active_wall_seconds+=elapsed;}
        impl_->last_poll=now;
        if(impl_->state=="running") {impl_->append("session_end",Json::object());impl_->state="closed";}
        impl_->stream.close();impl_->write_status();
    }
    catch(const std::exception &error) {impl_->stop(error.what());}
}
Json TrainingLog::status() const {return impl_->status();}
std::string TrainingLog::status_text() const {
    return "Training log: "+impl_->state+(impl_->error.empty()?std::string{}:" — "+impl_->error)+
        (impl_->directory.empty()?std::string{}:"\n"+utf8_path(impl_->directory))+"\nPlayed: "+
        duration_text(impl_->base_wall+impl_->wall_seconds)+" real | "+duration_text(impl_->base_simulation+impl_->simulation_seconds)+" simulated";
}
}
