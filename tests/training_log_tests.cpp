#include "app/training_log.hpp"
#include "app/training_metrics.hpp"
#include "core/path.hpp"
#include "ai/combat_learner.hpp"
#include "sim/combat_drill.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <set>
#include <stdexcept>
#include <thread>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
using namespace curved;
using namespace curved::combat_ai;
namespace fs=std::filesystem;
using Json=nlohmann::json;
namespace {
unsigned checks=0;
void require(bool condition,const char *message) {++checks;if(!condition) throw std::runtime_error(message);}
Json read_json(const fs::path &path) {std::ifstream stream(path);Json value;stream>>value;return value;}
std::vector<Json> records(const fs::path &directory) {
    std::vector<fs::path> files;for(const auto &entry:fs::directory_iterator(directory))
        if(entry.path().extension()==".jsonl") files.push_back(entry.path());
    std::ranges::sort(files);std::vector<Json> result;
    for(const auto &file:files) {std::ifstream input(file);std::string line;while(std::getline(input,line)) result.push_back(Json::parse(line));}
    return result;
}
// Identical fixed raw controls and identity updates isolate the observer from
// policy quality. Real gradients are verified by autonomous_complex_gpu.
class FixedCompute final:public Compute {
    std::vector<AutonomousInput> inputs;
    std::vector<float> candidate;
    bool busy=false;
public:
    bool submit_inference(std::span<const ModelBank>,std::span<const NetworkInput>) override {return false;}
    Poll read_inference(std::span<NetworkOutput>) override {return Poll::Failed;}
    bool submit_training(const Weights &,const Weights &,std::span<const Sequence>) override {return false;}
    Poll read_training(Weights &) override {return Poll::Failed;}
    std::string_view device() const override {return "Training log fixed-control fixture";}
    bool submit_autonomous_inference(std::span<const ModelBank>,std::span<const AutonomousInput> batch) override {
        inputs.assign(batch.begin(),batch.end());return true;
    }
    Poll read_autonomous_inference(std::span<AutonomousOutput> output) override {
        for(auto &row:output) {
            row={};row.heads[0]={.12f,.7f};row.heads[1]={.05f,-.02f};
            row.heads[2+static_cast<unsigned>(Intent::Primary)]={20,0};
            row.heads[2+autonomous_weapons+AutoPrimary]={3,0};
        }
        return Poll::Ready;
    }
    bool submit_autonomous_training(std::span<const float> weights,const AutonomousSequence &,unsigned,std::uint64_t) override {
        candidate.assign(weights.begin(),weights.end());busy=true;return true;
    }
    Poll read_autonomous_training(std::span<float> output) override {
        if(!busy) return Poll::Failed;std::ranges::copy(candidate,output.begin());busy=false;return Poll::Ready;
    }
};
struct Outcome {std::vector<h3::Vec> positions;std::vector<double> pitch,yaw;Json totals;std::uint64_t digest=0;};
Outcome run(const fs::path &root,const fs::path &fixture,bool logged) {
    auto catalog=load_catalog(root/"assets",{},root/"assets/testingroom");author_combat_drill(catalog);
    CombatDrillOptions options;options.classes={"core:archer"};options.copies=1;
    options.targets=DrillTargets::Stationary;options.setup=DrillSetup::Behind;
    options.distractions=DrillDistractions::Contacts;
    auto recipe=combat_drill_recipe(catalog.factions.size(),options);const auto radius=recipe.curvature_radius;
    Terrain terrain(std::move(recipe),options.seed,radius);
    Learner learner(load_profiles(root/"assets/core/combat_ai.lua"),{},std::make_unique<FixedCompute>(),{.weights=WeightSet::AutonomousComplex});
    const auto digest=learner.digest();
    World world(catalog,terrain,false,16,combat_drill_props(terrain,options),false);
    FactionModes modes{};modes[0]=Mode::Frozen;world.attach_combat_ai(&learner,modes);
    world.set_fast_forward(true);world.start_combat_drill(options);
    const auto checkpoint=fixture/"model.bin";
    TrainingLogLimits limits;limits.minimum_free_bytes=0;
    std::unique_ptr<TrainingLog> log;
    if(logged) {log=std::make_unique<TrainingLog>(checkpoint,root/"assets","",limits);log->poll(world,learner);}
    Outcome outcome;
    for(unsigned tick=0;tick<340;++tick) {
        if(tick==90) {modes[0]=Mode::Learn;world.attach_combat_ai(&learner,modes);}
        world.step();if(log) log->poll(world,learner);
        const auto *body=world.inspect(world.combat_drill()->lanes().front().trainee);
        require(body!=nullptr,"Fixture unexpectedly lost its controlled body");
        outcome.positions.push_back(body->position);outcome.pitch.push_back(body->facing_pitch);outcome.yaw.push_back(body->yaw);
    }
    outcome.digest=learner.digest();outcome.totals=ai_test_cell_report(world);
    require(outcome.digest==digest,"Observer fixture changed model weights");
    const auto &stats=learner.stats();unsigned role=0;learner.profile("core:archer",role);
    require(stats.autonomous_controls[0][role].decisions>0 && stats.autonomous_controls[1][role].decisions>0,
        "Learn/Frozen control observations must remain separate");
    require(stats.autonomous_controls[0][role].pitch_limit_decisions>0 && stats.autonomous_controls[1][role].receipt_observations>0,
        "Pitch saturation and native command receipts must be observed");
    require(stats.autonomous_completed_batches[role].completed && stats.autonomous_completed_batches[role].accepted,
        "One-class batch completion disappeared behind its next submission");
    const auto ended=training_completed_round(world);
    require(ended.at("round")==1 && ended.at("end_tick").get<unsigned>()<=world.stats().ticks &&
        ended.at("lanes").at(0).at("outcomes").at("rounds")==1,"Completed-round snapshot includes a newly staged round");
    if(log) {
#ifdef _WIN32
        const auto locked=CreateFileW(filesystem_io_path(fixture/"training-totals-v1.json").c_str(),GENERIC_READ,
            FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        require(locked!=INVALID_HANDLE_VALUE,"Could not stage a real Windows replacement lock");
        std::jthread release([locked]{std::this_thread::sleep_for(std::chrono::milliseconds(20));CloseHandle(locked);});
        log->event("lock_retry_probe",Json::object());release.join();
        require(log->status().at("state")=="running" && log->status().at("atomic_replace_retries").get<unsigned>()>0,
            "A short Windows reader lock stopped logging instead of retrying the atomic replacement");
#endif
        log->checkpoint_saved(learner,false);
        log->poll(world,learner,true,true);
        const auto paused=log->status().at("time_played");
        std::this_thread::sleep_for(std::chrono::milliseconds(8));log->poll(world,learner,false,true);
        const auto after_pause=log->status().at("time_played");
        require(after_pause.at("session_wall_seconds").get<double>()>paused.at("session_wall_seconds").get<double>() &&
            after_pause.at("session_active_wall_seconds")==paused.at("session_active_wall_seconds"),"Paused wall time was counted as active play");
        require(std::abs(after_pause.at("session_simulated_seconds").get<double>()-340*curved::limits::step)<1e-9,
            "Simulated played time must count native ticks exactly");
        const fs::path directory=log->status().at("directory").get<std::string>();log->finish();
        require(read_json(directory/"status.json").at("state")=="closed","Clean exit did not close log status");
        const auto rows=records(directory);std::set<std::string> events;std::uint64_t sequence=0;
        for(const auto &row:rows) {require(row.at("sequence")==++sequence,"JSONL sequence is not contiguous");events.insert(row.at("event").get<std::string>());}
        for(const auto kind:{"session_start","world_context","snapshot","drill_round","batch_submitted","batch_completed","checkpoint","session_end","playback"})
            require(events.contains(kind),"Rich training event was omitted");
        const auto ledger=read_json(fixture/"training-totals-v1.json");
        TrainingLog resumed(checkpoint,root/"assets","",limits);resumed.poll(world,learner);
        require(resumed.status().at("time_played").at("total_simulated_seconds")==ledger.at("simulated_seconds"),
            "Reopening double-counted the current world's already recorded time");
        world.step();resumed.poll(world,learner);resumed.finish();
        require(std::abs(read_json(fixture/"training-totals-v1.json").at("simulated_seconds").get<double>()-341*curved::limits::step)<1e-9,
            "Cumulative simulated play time did not survive reopening");
        // Rotation/cap failures preserve every valid segment and never affect simulation.
        TrainingLogLimits cap;cap.minimum_free_bytes=0;cap.segment_bytes=256*1024;cap.segments=2;
        TrainingLog bounded(fixture/"bounded/model.bin",root/"assets","",cap);bounded.poll(world,learner);
        const auto bounded_directory=bounded.status().at("directory").get<std::string>();
        const auto before=world.stats().ticks;
        for(unsigned i=0;i<20 && bounded.status().at("state")=="running";++i) {bounded.event("large_fixture",{{"text",std::string(100*1024,'x')}});world.step();bounded.poll(world,learner);}
        require(bounded.status().at("state")=="stopped" && world.stats().ticks>before,"Log cap must stop logging while simulation continues");
        require(records(bounded_directory).size()>0,"Rotation removed its previous valid records");
        unsigned segments=0;for(const auto &entry:fs::directory_iterator(bounded_directory)) if(entry.path().extension()==".jsonl") {
            ++segments;require(fs::file_size(entry.path())<=cap.segment_bytes,"A rotated segment exceeded its cap");}
        require(segments==2,"Expected bounded log rotation across two preserved files");bounded.finish();
        // A blocked log path and corrupt time ledger are visible, nonfatal, and preserved.
        fs::create_directories(fixture/"blocked");{std::ofstream file(fixture/"blocked/training-logs");file<<"fixture";}
        TrainingLog blocked(fixture/"blocked/model.bin",root/"assets","",limits);blocked.poll(world,learner);
        require(blocked.status().at("state")=="stopped" && !blocked.status().at("error").get<std::string>().empty(),"Filesystem log failure was hidden");
        fs::create_directories(fixture/"invalid");const std::string invalid="{\"schema\":999}";
        {std::ofstream file(fixture/"invalid/training-totals-v1.json");file<<invalid;}
        TrainingLog bad(fixture/"invalid/model.bin",root/"assets","",limits);bad.poll(world,learner);bad.finish();
        require(bad.status().at("state")=="stopped" && read_json(fixture/"invalid/training-totals-v1.json").at("schema")==999,
            "An unsupported time ledger must be preserved for inspection");
    }
    return outcome;
}
}
int main(int argc,char **argv) {
    try {
        require(argc==3,"Expected repository root and new task-owned fixture directory");
        const auto root=fs::weakly_canonical(fs::absolute(argv[1]));
        const auto fixture=fs::weakly_canonical(fs::absolute(argv[2]))/std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        const auto relative=fixture.lexically_relative(root/"out");
        require(!relative.empty() && !relative.is_absolute() && std::ranges::none_of(relative,[](const auto &part){return part=="..";}),"Fixture must remain under repository out");
        require(!fs::exists(fixture),"Use a new fixture directory so prior evidence is preserved");fs::create_directories(fixture);
        const auto plain=run(root,fixture/"plain",false),logged=run(root,fixture/"logged",true);
        require(plain.digest==logged.digest && plain.totals==logged.totals,"Logging changed native outcomes or model weights");
        require(std::equal(plain.positions.begin(),plain.positions.end(),logged.positions.begin(),[](auto a,auto b){
            return a.t==b.t && a.x==b.x && a.y==b.y && a.z==b.z;
        }) && plain.yaw==logged.yaw && plain.pitch==logged.pitch,"Logging changed raw-control native trajectories");
        std::cout<<"Training log: "<<checks<<" assertions passed; observer parity, exact rounds, batches, pause/time persistence, rotation and nonfatal I/O failures\n"
            <<"fixture="<<fixture.string()<<'\n';
        return 0;
    } catch(const std::exception &error) {std::cerr<<"Training log: "<<error.what()<<'\n';return 1;}
}
