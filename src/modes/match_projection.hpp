#pragma once
#include "modes/pack_match.hpp"
#include <algorithm>
#include <span>

namespace curved {
// Pure projection shared by the individually styled shipped HUDs.
inline MatchHudView project_control_match(const Catalog &catalog, std::string_view id,
                                          const ControlMatch &rules, std::span<const h3::Vec> points,
                                          std::span<const char *const> labels, MatchTick now) {
    MatchHudView view;
    const auto *definition = bound_match_definition(catalog, id);
    view.title = definition ? std::string_view(definition->name) : id;
    view.score_label = match_label(catalog, id, "score", "Resources");
    view.cap = rules.definition().cap;
    view.complete = rules.end() != MatchEnd::None;
    view.winner = rules.winner();
    view.remaining = rules.end_at() > now ? rules.end_at() - now : 0;
    for (const auto &score : rules.scores())
        view.scores.push_back(score.resources);
    for (std::size_t i = 0; i < rules.sites().size(); ++i) {
        const auto &site = rules.sites()[i];
        const auto key = "site_" + std::to_string(i);
        MatchHudObjective objective{
            key,
            match_label(catalog, id, key, i < labels.size() ? labels[i] : "Objective"),
            i < points.size() ? points[i] : h3::origin(),
            site.owner,
            site.attacker,
            site.revision};
        // IDs must point at immutable content, never the temporary key string.
        objective.id = definition && i < definition->objectives.size()
                           ? std::string_view(definition->objectives[i].id)
                           : std::string_view{};
        if (site.attacker >= 0 && rules.definition().claim)
            objective.progress = std::clamp(
                1. - double(site.due > now ? site.due - now : 0) / rules.definition().claim, 0., 1.);
        view.objectives.push_back(objective);
    }
    return view;
}
} // namespace curved
