#pragma once
#include "app/arena_mode_library.hpp"
#include "app/combat_model_library.hpp"
#include "app/combat_session.hpp"
#include "app/settings.hpp"
#include "content/catalog.hpp"
#include "sim/combat_drill.hpp"
#include <array>
#include <stdexcept>
#include <string_view>

namespace curved {
// These console destinations reuse the regular play modes with temporary
// team settings. No arena preset is saved.
inline constexpr std::string_view fieldmere_id="core:fieldmere";
inline constexpr std::string_view fieldgulch_id="core:fieldgulch";
enum class FieldShowcase { None, Range, Skills, Duels, Arena, Posts, Longbow };
struct FieldLocation { const char *id,*name; FieldShowcase show; };
inline constexpr FieldLocation field_locations[]={
    {"core:fieldrange","Field Range",FieldShowcase::Range},
    {"core:fieldlong","Field Longbow",FieldShowcase::Longbow},
    {"core:fieldskills","Field Skills",FieldShowcase::Skills},
    {"core:fieldduels","Field Duels",FieldShowcase::Duels},
    {"core:fieldarena","Field Arena",FieldShowcase::Arena},
    {"core:fieldposts","Field Posts",FieldShowcase::Posts}
};

inline bool field_match(FieldShowcase show) {
    return show==FieldShowcase::Arena || show==FieldShowcase::Posts;
}

inline ArenaMode field_match_mode(FieldShowcase show) {
    const bool posts=show==FieldShowcase::Posts;
    auto rules=posts?ArenaRules::domination():ArenaRules::elimination();
    rules.fighters_per_team=6;
    rules.round_seconds=posts?180:90;
    rules.round_limit=5;
    if(posts)rules.score_limit=75;
    return {posts?"field-posts":"field-arena",posts?"Field Posts":"Field Arena",
            "Six per side. The trained team faces the scripted team.",rules};
}

inline void field_drill(FieldShowcase show, CombatDrillOptions &drill) {
    drill.copies=1;
    drill.shaped=false;
    drill.supervised_demonstration=false;
    drill.interactive_setup=true;
    drill.firing_line=show==FieldShowcase::Longbow;
    if(show==FieldShowcase::Range || drill.firing_line) {
        drill.classes={"core:archer"};
        drill.targets=DrillTargets::Moving;
        drill.distractions=drill.firing_line?DrillDistractions::Off:DrillDistractions::Contacts;
        if(drill.firing_line)drill.setup=DrillSetup::Level;
        drill.lesson_levels.assign(1,4);
    } else {
        drill.distractions=show==FieldShowcase::Duels?DrillDistractions::MirrorDuels:DrillDistractions::ClassAbilities;
        drill.lesson_levels.clear();
    }
}

// The match owns its two controller modes. Keep a requested roster without
// applying training or team overrides to the settings we save on exit.
inline CombatAiOptions field_battle_options(const CombatAiOptions &requested) {
    CombatAiOptions options;
    options.field_policy=requested.field_policy;
    return options;
}

inline void field_teams(Settings &settings,const Catalog &catalog) {
    if(catalog.factions.size()<2)throw std::runtime_error("The exhibition needs two arena teams");
    settings.combat_ai_model=field_model_id();
    settings.combat_ai_faction=0;
    settings.combat_ai_mode=combat_ai::Mode::Frozen;
    for(unsigned i=0;i<catalog.factions.size();++i) {
        auto &team=settings.teams[catalog.factions[i].id];
        team.mode=i==0?combat_ai::Mode::Frozen:combat_ai::Mode::Off;
        team.model.reset();
        team.classes=CombatDrillOptions{}.classes;
    }
}
inline void restore_field_teams(Settings &settings,const Settings &original) {
    settings.combat_ai_mode=original.combat_ai_mode;
    settings.combat_ai_model=original.combat_ai_model;
    settings.combat_ai_faction=original.combat_ai_faction;
    settings.teams=original.teams;
}
} // namespace curved
