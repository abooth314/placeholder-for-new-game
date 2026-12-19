// Included after the compute fixture in combat_learning_tests.cpp.
class MountReplay final : public ForcedActions {
  public:
    std::array<float, actions> lowest_reward{};
    bool submit_training(const Weights &, const Weights &, std::span<const Sequence> batch) override {
        for (const auto &sequence : batch)
            for (const auto &step : sequence)
                if (step.mask && step.action < actions)
                    lowest_reward[step.action] = std::min(lowest_reward[step.action], step.reward);
        return false;
    }
};

void mount_learning_rewards(const fs::path &root, const Profiles &profiles) {
    const auto catalog = load_catalog(root / "assets", {});
    auto recipe = catalog.maps.front();
    recipe.radius = 94;
    recipe.relief = 0;
    recipe.rolling_hills = true;
    const Terrain terrain(recipe, 16309);
    const auto &space = terrain.space();
    const auto at = [&](double north) { return terrain.surface(space.from_fermi(0, north)); };
    const auto setup = [&](Learner &learner) {
        auto world = std::make_unique<World>(catalog, terrain, false, 4, std::span<const PropPlacement>{}, false);
        world->reinforce_rate = 0;
        require(world->set_relation(0, 1, -1, true), "mount interruption fixture needs hostile attribution");
        world->attach_combat_ai(&learner);
        const auto bot = world->spawn("core:swordsman", 0, at(0));
        require(bot && world->teleport(bot, at(0)) &&
                    world->set_tactical_order(bot, at(84), 0, 0, false, TacticalOrder::Combat::Adaptive),
                "could not stage a learned objective trip");
        world->set_combat_objective(bot, {.point = at(84), .duty = CombatDuty::Assault, .owner = -1});
        return std::pair{std::move(world), bot};
    };
    for (const unsigned scenario : {0U, 1U, 2U, 3U}) {
        const bool under_attack = scenario == 2, forced_rule = scenario == 3;
        auto backend = std::make_unique<MountReplay>();
        auto *forced = backend.get();
        forced->action = mount_action;
        Learner learner(profiles, {}, std::move(backend));
        learner.mode(Mode::Learn);
        auto [world, bot] = setup(learner);
        if (scenario == 0)
            world->set_combat_objective(bot, {});
        for (unsigned i = 0; i < 90 && !world->inspect(bot)->mount.casting(); ++i)
            world->step();
        require(world->inspect(bot)->mount.casting(), "learned mount fixture never started a cast");
        if (under_attack)
            require(world->damage_actor(bot, 1, 1), "could not signal a hostile interruption");
        if (forced_rule)
            world->set_mount_admission([](Handle) { return false; });
        forced->action = action_for(profiles.front(), Intent::Left);
        for (unsigned i = 0; i < 12 && world->inspect(bot)->mount.casting(); ++i)
            world->step();
        require(!world->inspect(bot)->mount.traveling() && world->stats().mount_reward == 0,
                "a cancelled cast earned riding credit");
        const auto &mounts = world->stats().neural_mounts;
        require(mounts.cancellations == 1 && ((under_attack || forced_rule) ?
                    mounts.cancellation_cost == 0 : mounts.cancellation_cost >= .024),
                "safe voluntary cancellation needs a small penalty; hostile interruptions must be exempt");
        if (scenario == 0) {
            const auto action = action_for(profiles.front(), learner.last_choice(bot.ref)->intent);
            require(action < actions && action != mount_action, "expected a separate action to end the cast");
            forced->action = 0;
            for (unsigned i = 0; i < 360 && forced->lowest_reward[action] > -.024f; ++i)
                world->step();
            require(forced->lowest_reward[action] <= -.024f && forced->lowest_reward[mount_action] == 0,
                    "cancellation replay must charge the interrupting action instead of the mount start");
        }
    }
    {
        auto backend = std::make_unique<ForcedActions>();
        auto *forced = backend.get();
        forced->action = mount_action;
        Learner learner(profiles, {}, std::move(backend));
        learner.mode(Mode::Learn);
        auto [world, bot] = setup(learner);
        bool rode = false;
        for (unsigned i = 0; i < 1800 && world->stats().mount_reward == 0; ++i) {
            const auto *actor = world->inspect(bot);
            forced->action = actor->mount.traveling() ? 0 : mount_action;
            world->step();
            rode |= world->inspect(bot)->mount.riding();
        }
        const auto &stats = world->stats();
        if (!(rode && stats.mount_reward > 0))
            std::cerr << "Useful ride debug rode " << rode << " progress " << stats.objective_progress_metres
                      << " reward " << stats.travel_reward << " mount reward " << stats.mount_reward
                      << " saved " << stats.mount_time_saved << " time " << world->time() << " distance "
                      << space.dist(world->inspect(bot)->position, at(84)) << '\n';
        require(rode && stats.objective_progress_metres > 20 && stats.travel_reward > 0 && stats.mount_reward > 0 &&
                    stats.mount_time_saved > 0 && stats.travel_reward <= .351 && stats.mount_reward <= .181,
                "useful riding must repay cast time and receive bounded progress and delayed mount credit");
        const auto paid = stats.travel_reward;
        forced->action = action_for(profiles.front(), Intent::Wait);
        require(world->teleport(bot, at(83.5)), "could not stage an administrative shortcut");
        world->step();
        require(world->stats().travel_reward <= paid + .001, "teleporting toward a post farmed travel credit");
        const auto closest = world->inspect(bot)->combat_travel.closest;
        require(world->teleport(bot, at(0)), "could not stage a repeated approach");
        for (unsigned i = 0; i < 30; ++i)
            world->step();
        require(world->inspect(bot)->combat_travel.closest <= closest + .001 &&
                    world->stats().travel_reward <= paid + .001,
                "revisiting already rewarded ground paid again");
        std::cout << "Mount learning progress " << stats.objective_progress_metres << " m, saved "
                  << stats.mount_time_saved << " s, reward " << stats.mount_reward << '\n';
    }
    const auto cancellations = [&](bool quiet, bool choose_cancel) {
        auto backend = std::make_unique<ForcedActions>();
        backend->action = choose_cancel ? action_for(profiles.front(), Intent::Left) : 0;
        Learner learner(profiles, {}, std::move(backend));
        learner.mode(Mode::Learn);
        Sample sample;
        sample.actor = 42;
        sample.faction = 0;
        sample.quiet_mount = quiet;
        sample.input.observation[OwnMountCasting] = 1;
        sample.mask = 1U | (1U << action_for(profiles.front(), Intent::Left));
        unsigned count = 0;
        for (unsigned i = 0; i < 600; ++i) {
            const auto tick = i * decision_ticks + 1;
            learner.tick(tick, std::span{&sample, 1});
            learner.tick(tick + 1, {});
            if (const auto *choice = learner.last_choice(sample.actor))
                count += choice->intent == Intent::Left;
        }
        return count;
    };
    const auto ordinary = cancellations(false, false), quiet = cancellations(true, false);
    require(ordinary > 25 && quiet < 15 && cancellations(true, true) > 570,
            "quiet casting must reduce random interruption while preserving policy-chosen cancellation");
}
