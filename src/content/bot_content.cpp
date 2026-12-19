#include "content/bot_content.hpp"
#include "content/bot_profiles.hpp"
#include "content/catalog.hpp"
#include "bots/package.hpp"
#include "bots/runtime.hpp"
#include <stdexcept>

namespace curved {
void prepare_bot_content(Catalog &catalog, PackInputs &inputs) {
    // This is a domain manifest entry, like modules/combat.json. Every actual
    // policy, module, default selection and learning-setup path is authored.
    catalog.bot_content = bots::prepare_package(catalog.pack_sources, inputs, "modules/bots.json");
}
std::shared_ptr<ActorControlSource> make_scripted_controls(const Catalog &catalog, const Terrain &terrain) {
    auto content = catalog.bot_content;
    if (!content) content = std::make_shared<const bots::Package>();
    return std::make_shared<bots::Runtime>(catalog, terrain, std::move(content));
}
combat_ai::Profiles bot_learning_profiles(const Catalog &catalog) {
    if (!catalog.bot_content || !catalog.bot_content->learning_setup)
        throw std::runtime_error("No learned-controller setup is installed in the selected content.");
    const auto &script = catalog.bot_content->learning_setup;
    return load_prepared_bot_profiles(script, script.origin());
}
combat_ai::Profiles bot_learning_profiles(const std::filesystem::path &assets, const std::filesystem::path &user) {
    return bot_learning_profiles(load_catalog(assets, user));
}
} // namespace curved
