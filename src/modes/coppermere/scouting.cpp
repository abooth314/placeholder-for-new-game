#include "modes/coppermere/match.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>

namespace curved::coppermere {
namespace {
constexpr double sight_range = 225., approach_radius = 146., on_flag = 19.;
constexpr Tick scan_period = 24, warning_life = seconds(24), repeat_delay = seconds(15), new_incident = seconds(7);
constexpr std::array site_short_names{"st", "bs", "farm", "lm", "gm"};

std::string_view word(std::string_view &text) {
    const auto start = text.find_first_not_of(' ');
    if (start == std::string_view::npos) {
        text = {};
        return {};
    }
    text.remove_prefix(start);
    const auto next = text.find(' ');
    const auto token = text.substr(0, next);
    text.remove_prefix(token.size());
    return token;
}

bool toward_flag(const h3::Space &space, h3::Vec before, h3::Vec at, h3::Vec flag, double elapsed) {
    const auto traveled = space.log(at, before) * -1;
    const auto route = space.log(at, flag);
    const double distance = space.norm(traveled);
    return distance >= elapsed * 1.2 && distance <= elapsed * 17. &&
           space.dot(traveled, route) > .78 * distance * space.norm(route);
}
} // namespace

bool Match::can_defend(std::size_t team, std::size_t site) const {
    const auto &control = rules_.sites()[site];
    return control.owner == int(team) || control.attacker == int(team);
}

unsigned Match::incoming(int team, std::size_t site) const {
    if (team < 0 || team >= int(team_count) || site >= site_count || !can_defend(team, site))
        return 0;
    const auto &warning = warnings_[team][site];
    unsigned count = warning.expires > now() ? warning.count : 0;
    for (const auto &signal : world_.chat_signals(team))
        if (signal.site == chat_objectives[site] && signal.expires > now() &&
            (signal.kind == ChatKind::Incoming || signal.kind == ChatKind::Threat))
            count = std::max(count, signal.count ? signal.count->max : 1U);
    return count;
}

bool Match::report_incoming(Handle reporter, std::size_t site, unsigned count) {
    const auto *actor = world_.inspect(reporter);
    if (phase_ != Phase::Battle || !actor || actor->faction < 0 || actor->faction >= int(team_count) ||
        site >= site_count || !can_defend(actor->faction, site) || count == 0 || count > roster_size)
        return false;
    auto &warning = warnings_[actor->faction][site];
    const bool continuing = warning.count && now() - warning.last_seen < new_incident;
    const bool escalation = continuing && count >= warning.count + 2;
    if (now() < warning.next_call && (!escalation || now() - warning.changed_at < seconds(6)))
        return false;
    if (continuing && !escalation && now() - warning.changed_at < seconds(28))
        return false;
    // Player text was already delivered by player_chat. Scouts announce their
    // observation here once it passes the warning and chat cooldowns.
    if (actor->controller != Controller::Player &&
        !world_.send_team_chat(reporter, std::to_string(count) + " inc " + districts[site].name))
        return false;
    warning = {count, now() + warning_life, now() + repeat_delay, now(), now()};
    ++incoming_calls_;
    next_orders_ = now();
    return true;
}

ChatSendResult Match::player_chat(std::string_view text) {
    const auto body = world_.possessed();
    const auto sent = world_.submit_team_chat(body, text);
    if (sent != ChatSendResult::Sent || (world_.chat_model_enabled() && !world_.adaptive_combat(player_team_)))
        return sent;

    // Accept the count on either side of the site's short name.
    const auto first = word(text);
    if (first != "inc" && first != "/inc")
        return sent;
    auto name = word(text);
    auto amount = word(text);
    if (!name.empty() && name.front() >= '0' && name.front() <= '9')
        std::swap(name, amount);
    const auto site = std::find(site_short_names.begin(), site_short_names.end(), name);
    if (site == site_short_names.end() || !word(text).empty())
        return sent;
    unsigned count = 1;
    if (!amount.empty()) {
        const auto result = std::from_chars(amount.data(), amount.data() + amount.size(), count);
        if (result.ec != std::errc{} || result.ptr != amount.data() + amount.size())
            return sent;
    }
    report_incoming(body, static_cast<std::size_t>(site - site_short_names.begin()), count);
    return sent;
}

void Match::advance_scouting() {
    if (!world_.ai || !world_.combat || now() < gates_at_ + seconds(4))
        return;
    const auto &space = field_.terrain.space();
    for (std::size_t team = 0; team < team_count; ++team) {
        auto &roster = rosters_[team];
        std::array<bool, site_count> defendable{};
        for (std::size_t site = 0; site < site_count; ++site)
            defendable[site] = can_defend(team, site);
        if (std::none_of(defendable.begin(), defendable.end(), [](bool held) { return held; }))
            continue;
        for (std::size_t slot = 0; slot < roster.size(); ++slot) {
            auto &entry = roster[slot];
            if ((now() + slot + 8 * team) % scan_period != 0)
                continue;
            const auto *observer = world_.inspect(entry.body);
            if (!observer || !observer->ai || observer->controller == Controller::Player || entry.channel)
                continue;
            std::array<unsigned, site_count> counts{};
            std::array<bool, site_count> on_site{};
            for (std::size_t hostile = 0; hostile < roster_size; ++hostile) {
                const auto *enemy = world_.inspect(rosters_[1 - team][hostile].body);
                if (!enemy || world_.relation(observer->faction, enemy->faction) != -1 ||
                    !world_.spots_actor(*observer, *enemy, sight_range))
                    continue;
                auto &previous = entry.sightings[hostile];
                const auto at = enemy->position;
                const bool tracked = previous.body == enemy->handle && now() > previous.tick &&
                                     now() - previous.tick <= 2 * scan_period;
                std::size_t closest = site_count;
                double nearest = approach_radius;
                for (std::size_t site = 0; site < site_count; ++site) {
                    if (!defendable[site])
                        continue;
                    const auto flag = field_.objectives[site].flag;
                    const double distance = space.dist(at, flag);
                    if (distance >= nearest || std::abs(space.height(at) - space.height(flag)) > 9. + distance * .31)
                        continue;
                    if (distance <= on_flag || (tracked && toward_flag(space, previous.point, at, flag,
                                                                       (now() - previous.tick) * limits::step))) {
                        closest = site;
                        nearest = distance;
                    }
                }
                previous = {enemy->handle, at, now()};
                if (closest < site_count) {
                    ++counts[closest];
                    on_site[closest] |= nearest <= on_flag;
                }
            }
            const auto largest = std::max_element(counts.begin(), counts.end());
            const auto site = static_cast<std::size_t>(largest - counts.begin());
            if (*largest >= 2 || on_site[site]) {
                auto &warning = warnings_[team][site];
                if (!report_incoming(entry.body, site, *largest) && warning.expires > now()) {
                    warning.last_seen = now();
                    warning.expires = now() + warning_life;
                }
            }
        }
    }
}

void Match::assign_relief(std::size_t team) {
    auto &roster = rosters_[team];
    const auto &space = field_.terrain.space();
    std::array<unsigned, site_count> coverage{}, guard_reserve{};
    unsigned committed = 0;
    for (auto &entry : roster) {
        const auto *actor = world_.inspect(entry.body);
        const bool available = actor && actor->ai && actor->controller != Controller::Player &&
                               !world_.externally_controlled(entry.body);
        if (entry.relief_site && (!available || !can_defend(team, *entry.relief_site) ||
            (!incoming(int(team), *entry.relief_site) && now() >= entry.relief_until)))
            entry.relief_site.reset();
        if (!actor)
            continue;
        if (entry.relief_site)
            ++committed;
        const auto order = entry.relief_site.value_or(entry.order);
        if (available) {
            ++guard_reserve[order];
            coverage[order] += entry.relief_site.has_value() ||
                               space.dist(actor->position, field_.objectives[order].flag) <= 48.;
        } else if (actor->controller == Controller::Player) {
            for (std::size_t site = 0; site < site_count; ++site)
                coverage[site] += space.dist(actor->position, field_.objectives[site].flag) <= 23.;
        }
    }
    std::array<std::size_t, site_count> priority{0, 1, 2, 3, 4};
    std::stable_sort(priority.begin(), priority.end(), [&](auto a, auto b) {
        return incoming(int(team), a) > incoming(int(team), b);
    });
    for (const auto site : priority) {
        const unsigned count = incoming(int(team), site);
        if (!count)
            break;
        const unsigned requested = std::min(6U, count + 1);
        const auto flag = field_.objectives[site].flag;
        while (coverage[site] < requested && committed < 6) {
            Soldier *choice = nullptr;
            double nearest = 280.;
            for (auto &entry : roster) {
                const auto *actor = world_.inspect(entry.body);
                if (!actor || !actor->ai || actor->controller == Controller::Player ||
                    world_.externally_controlled(entry.body) || entry.channel ||
                    entry.relief_site || entry.order == site || actor->target || actor->hurt_until > world_.time())
                    continue;
                const bool holding = can_defend(team, entry.order);
                if (holding && (guard_reserve[entry.order] <= 2 || incoming(int(team), entry.order)))
                    continue;
                const double distance = space.dist(actor->position, flag) + (holding ? 24. : 0.);
                if (distance < nearest) {
                    choice = &entry;
                    nearest = distance;
                }
            }
            if (!choice)
                break;
            --guard_reserve[choice->order];
            choice->relief_site = site;
            choice->relief_until = now() + seconds(12);
            ++coverage[site];
            ++committed;
            ++relief_orders_;
        }
    }
}
} // namespace curved::coppermere
