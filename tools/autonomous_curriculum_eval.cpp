#include "app/training_episode.hpp"
#include "app/combat_gpu.hpp"
#include "ai/combat_checkpoints.hpp"
#include "ai/combat_learner.hpp"
#include "ai/typed_policy.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>

// Bounded native inspection/initialization and assistance-free evaluation.
// Learning/checkpoint scheduling remains exclusively in TrainingRegimen.
int main(int argc,char **argv) {
    using namespace curved;namespace ai=combat_ai;namespace fs=std::filesystem;using Json=nlohmann::json;
    try {
        auto family=ai::WeightSet::AutonomousComplex;
        if(argc>=3 && std::string_view(argv[argc-2])=="--model") {
            const auto selected=ai::weight_set_from_name(argv[argc-1]);
            if(!selected || !ai::autonomous_family(*selected)) throw std::runtime_error("Expected an autonomous --model family");
            family=*selected;argc-=2;
        }
        if(argc<4) throw std::runtime_error("Usage: curved_autonomous_curriculum_eval ROOT inspect|initialize|evaluate CHECKPOINT [SEED] [EPISODES] [LEVEL]");
        const auto root=fs::absolute(argv[1]),checkpoint=fs::absolute(argv[3]);const std::string action=argv[2];
        const auto profiles=ai::load_profiles(root/"assets/core/combat_ai.lua");
        const auto &spec=ai::combat_model(family);
        const unsigned seed=argc>4?static_cast<unsigned>(std::stoul(argv[4])):12371U;
        if(action=="inspect" || action=="initialize") {
            auto weights=std::make_unique<ai::ModelWeights>(spec);ai::CheckpointProgress progress;
            if(action=="initialize") {
                if(fs::exists(checkpoint)) throw std::runtime_error("Initialization requires a new path; it never overwrites a checkpoint");
                ai::initialize_model_weights(family,*weights,seed);
                ai::save_model_checkpoint(checkpoint,profiles,family,*weights,progress);
            }
            const auto loaded=ai::read_model_checkpoint(checkpoint,profiles,family,*weights);
            if(!loaded) throw std::runtime_error("Native checkpoint validation failed");
            std::uint64_t updates=0;for(auto value:loaded->progress.updates) updates+=value;
            Json inspection{{"action",action},{"path",checkpoint.string()},{"valid",true},{"version",loaded->version},
                {"updates",updates},{"class_updates",loaded->progress.updates},{"payload_digest",ai::model_digest(*weights)},
                {"initialization_seed",action=="initialize"?Json(seed):Json(nullptr)}};
            if(spec.typed_clocked()) {
                auto peaks=Json::array();
                for(unsigned role=0;role<ai::classes;++role) {
                    const auto bank=(*weights)[role];auto matrices=Json::array();
                    for(const auto &matrix:ai::typed_graph.matrices) {
                        float coefficient=0,bias=0;
                        for(unsigned row=0;row<matrix.rows;++row) {
                            const auto start=2*(matrix.weights+row*(matrix.columns+1));
                            for(unsigned word=0;word<2*matrix.columns;++word)
                                coefficient=std::max(coefficient,std::abs(bank[start+word]));
                            bias=std::max({bias,std::abs(bank[start+2*matrix.columns]),std::abs(bank[start+2*matrix.columns+1])});
                        }
                        matrices.push_back({{"coefficient_max",coefficient},{"bias_max",bias}});
                    }
                    peaks.push_back({{"class_index",role},{"matrices",matrices}});
                }
                inspection["typed_parameter_peaks"]=std::move(peaks);
            }
            std::cout<<inspection.dump(2)<<std::endl;
            return 0;
        }
        if(action!="evaluate" || !fs::is_regular_file(checkpoint)) throw std::runtime_error("Evaluation needs an existing checkpoint");
        const unsigned episodes=argc>5?static_cast<unsigned>(std::stoul(argv[5])):8;
        const unsigned level=argc>6?static_cast<unsigned>(std::stoul(argv[6])):0;
        if(!episodes || episodes>128 || level>4) throw std::runtime_error("Evaluation is bounded to 1..128 episodes and levels 0..4");
        std::string error;auto compute=make_combat_gpu(error,false,ai::combat_model(family).size,true);
        if(!compute) throw std::runtime_error(error);
        ai::LearnerOptions options{.weights=family};options.seed_checkpoint=checkpoint;
        ai::Learner learner(profiles,{},std::move(compute),options);
        const auto digest=learner.digest();const auto updates=learner.training_updates();
        Json results=Json::array();
        for(unsigned index=0;index<episodes;++index) {
            TrainingEpisodeSpec episode_spec{TrainingLesson::SkillCombat,(seed+index)|0x80000000U,0,0,index};
            episode_spec.phase=TrainingPhase::Evaluation;episode_spec.class_levels.fill(level);episode_spec.demonstrations=false;
            const auto start=std::chrono::steady_clock::now();
            auto episode=make_training_episode(root/"assets",episode_spec,learner);episode->world().set_fast_forward(true);
            while(!episode->finished()) episode->step();
            if(!learner.settle() || learner.digest()!=digest || learner.training_updates()!=updates)
                throw std::runtime_error("Frozen evaluation changed weights or could not settle");
            auto result=episode->metrics();result["wall_seconds"]=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
            results.push_back(std::move(result));learner.end_world();
        }
        std::cout<<Json{{"action","evaluate"},{"checkpoint",checkpoint.string()},{"unchanged_digest",digest},
            {"assistance",false},{"first_seed",seed},{"level",level},{"episodes",results}}.dump(2)<<std::endl;
        return 0;
    } catch(const std::exception &error) {std::cerr<<error.what()<<std::endl;return 1;}
}
