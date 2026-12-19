#include "ai/combat_checkpoints.hpp"
#include "app/combat_model_library.hpp"
#include "app/settings.hpp"
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <stdexcept>

int main(int argc,char **argv) {
    using namespace curved;using namespace combat_ai;namespace fs=std::filesystem;
    const auto require=[](bool ok,const char *message) {if(!ok) throw std::runtime_error(message);};
    try {
        require(argc==3,"Expected repository root and isolated fixture directory");
        const auto root=fs::weakly_canonical(fs::absolute(argv[1])),fixture=fs::weakly_canonical(fs::absolute(argv[2]));
        const auto relative=fixture.lexically_relative(root/"out");
        require(!relative.empty() && !relative.is_absolute() && std::ranges::none_of(relative,[](const auto &p){return p=="..";}),
            "Library fixture must stay under repository out");
        CombatModelLibrary library;library.use_profile(root/"assets",fixture);
        const auto profiles=load_profiles(root/"assets/core/combat_ai.lua");
        require(library.entries().size()==weight_set_names.size()+1 && library.find(field_model_id()),
                "Picker/library omitted model families or the bundled Field roster");
        for(auto family:{WeightSet::AutonomousComplexIndependent,WeightSet::AutonomousComplexIndependentGrokfast,
                        WeightSet::AutonomousTypedClocked}) {
            const CombatModelId id{family,{}};
            require(library.find(id) && weight_set_from_name(weight_set_name(family))==family,"Model identity did not round-trip");
            require(combat_checkpoint(fixture,id)!=combat_checkpoint(fixture,{WeightSet::AutonomousComplex,{}}) &&
                combat_test_directory(fixture,id)!=combat_test_directory(fixture,{WeightSet::AutonomousComplex,{}}),
                "Family checkpoint contexts alias baseline");
            const auto &spec=combat_model(family);
            auto bank=std::make_unique<ModelWeights>(spec);initialize_model_weights(family,*bank);
            const auto digest=model_digest(*bank);
            const auto checkpoints=library.checkpoints(id);require(!checkpoints.empty(),"Family has no checkpoint context");
            const auto context=checkpoints.front();
            CheckpointProgress progress{.trained=2};progress.updates[1]=23;
            save_model_checkpoint(context.destination,profiles,family,*bank,progress);
            const auto copy=library.duplicate(id,context,"Independent family copy");
            require(copy.weights==family && !copy.copy.empty() && library.find(copy),"Copy lost family behavior/identity");
            Settings settings;Input input;
            settings.combat_ai_model=copy;
            settings.save(fixture/"settings.json",input);
            Settings restored_settings;restored_settings.load(fixture/"settings.json",input);
            require(restored_settings.error.empty() && restored_settings.combat_ai_model==copy,
                "Saved picker selection lost independent family or copy identity");
            auto loaded=read_model_checkpoint(combat_checkpoint(fixture,copy),profiles,family,*bank);
            require(loaded && loaded->progress.updates==progress.updates && model_digest(*bank)==digest,"Copy lost weights/progress");
            library.back_up(id,context);
            const auto backups=library.backups(context);require(!backups.empty(),"Family backup missing");
            (*bank)[1][17]+=.01f;save_model_checkpoint(context.destination,profiles,family,*bank,{});
            library.restore(id,context,backups.front());
            loaded=read_model_checkpoint(context.destination,profiles,family,*bank);
            require(loaded && loaded->progress.updates==progress.updates && model_digest(*bank)==digest,"Backup restore lost family checkpoint");
            const auto other=family==WeightSet::AutonomousComplexIndependent?WeightSet::AutonomousComplexIndependentGrokfast:
                WeightSet::AutonomousComplexIndependent;
            bool rejected=false;
            try {library.import(other,context.destination,"Wrong family");} catch(const std::exception &) {rejected=true;}
            require(rejected,"Library imported weights from the other independent family");
            std::cout<<"PASS "<<weight_set_name(family)<<" picker, paths, copy identity, progress, backup/restore and incompatible import\n";
        }
        return 0;
    } catch(const std::exception &error) {std::cerr<<error.what()<<'\n';return 1;}
}
