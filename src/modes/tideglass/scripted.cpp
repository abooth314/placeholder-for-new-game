#include "modes/tideglass/match.hpp"
#include "bots/runtime.hpp"

namespace curved::tideglass {

void Match::install_scripted_observations() {
    const auto &package = world_.catalog().bot_content;
    if (!package) return;
    world_.set_actor_control_source(std::make_shared<bots::Runtime>(
        world_.catalog(), field_.terrain, package, [this](const World &world, Handle pilot) {
            auto facts = bots::Json::object();
            if (const auto *soldier = entry(pilot)) {
                const auto &team = teams_[world.inspect(pilot)->faction];
                // A replacement body rejoins its original roster position.
                // Lua decides what duties that position should take on.
                facts["roster_slot"] = 1 + (soldier - team.data());
                const auto &rules = rules_.content();
                const auto rate = [&](std::size_t posts) {
                    const auto interval = rules.clock == IncomeClock::Periodic ? rules.income_period : rules.intervals[posts];
                    return interval ? static_cast<double>(rules.income[posts]) / interval : 0.;
                };
                facts["one_post_rate"] = rate(1);
                facts["two_post_rate"] = rate(2);
                auto &challengers = facts["post_challengers"] = bots::Json::array();
                for (const auto &post : rules_.sites()) challengers.push_back(post.challenger);
            }
            return facts;
        }));
}

} // namespace curved::tideglass
