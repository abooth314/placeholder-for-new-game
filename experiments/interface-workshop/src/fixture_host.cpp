#include "fixture_host.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curved::interface_ui {
namespace {
const Json &find(const Json &list, std::string_view id) {
    for (const auto &entry : list) if (entry.at("id") == id) return entry;
    throw std::runtime_error("Request references an unavailable identity");
}
std::string text(const Json &request, const char *key, std::size_t maximum, bool empty = false) {
    auto value = request.at(key).get<std::string>();
    if (value.size() > maximum || (!empty && value.find_first_not_of(" \t\r\n") == std::string::npos) || value.find('\0') != std::string::npos)
        throw std::runtime_error(std::string("Invalid request field: ") + key);
    return value;
}
void apply(Json &state, const Json &request) {
    const auto type = request.at("type").get<std::string>();
    if (request.at("epoch") != state.at("epoch")) throw std::runtime_error("Request belongs to a stale session");
    if (request.at("revision") != state.at("revision")) throw std::runtime_error("Request belongs to a stale snapshot");
    const auto &capabilities = state.at("capabilities");
    if (std::find(capabilities.begin(), capabilities.end(), type) == capabilities.end()) throw std::runtime_error("Request capability is unavailable");
    if (type == "settings.apply") {
        const auto &values = request.at("values");
        if (!values.is_object() || values.empty()) throw std::runtime_error("Settings patch is empty");
        for (const auto &[key, value] : values.items()) {
            const auto &definition = find(state.at("setting_definitions"), key);
            if (definition.at("kind") == "number") {
                if (!value.is_number() || !std::isfinite(value.get<double>()) || value < definition.at("min") || value > definition.at("max"))
                    throw std::runtime_error("Setting is outside native bounds");
            } else if (definition.at("kind") == "bool") {
                if (!value.is_boolean()) throw std::runtime_error("Setting requires a boolean");
            } else if (std::find(definition.at("choices").begin(), definition.at("choices").end(), value) == definition.at("choices").end())
                throw std::runtime_error("Setting choice is unavailable");
            state["settings"][key] = value;
        }
    } else if (type == "session.launch") {
        const auto &session = find(state.at("sessions"), text(request, "session", 80));
        const auto seed = request.at("seed").get<int>();
        if (seed < 0 || seed > 1000000) throw std::runtime_error("Seed is outside native bounds");
        state["session"] = {{"id", session.at("id")}, {"label", session.at("label")}, {"started", false}, {"seed", seed}};
    } else if (type == "actor.possess") {
        const auto &actor = find(state.at("actors"), text(request, "actor", 80));
        if (!actor.value("possessable", false)) throw std::runtime_error("Actor cannot be possessed");
        state["hud"]["name"] = actor.at("label"); state["hud"]["role"] = actor.at("role"); state["session"]["started"] = true;
    } else if (type == "session.resume" || type == "session.watch") state["session"]["started"] = true;
    else if (type == "session.leave" || type == "session.restart") state["session"]["started"] = false;
    else if (type == "chat.send") {
        auto &lines = state["chat"];
        lines.push_back({{"id", "chat-" + std::to_string(lines.size())}, {"sender", "You"}, {"text", text(request, "text", 240)}});
        if (lines.size() > 32) lines.erase(lines.begin());
    } else if (type == "console.submit") {
        const auto command = text(request, "text", 4095);
        state["console"].push_back({{"text", "Preview request recorded: " + command}});
        if (state["console"].size() > 32) state["console"].erase(state["console"].begin());
    } else if (type == "training.pause") {
        if (!request.at("paused").is_boolean()) throw std::runtime_error("Invalid pause value");
        state["training"]["paused"] = request.at("paused");
    } else if (type == "training.speed") {
        const auto speed = request.at("speed").get<double>();
        if (speed != 1 && speed != 5 && speed != 20) throw std::runtime_error("Invalid training speed");
        state["training"]["speed"] = speed;
    } else if (type == "model.select") {
        const auto id = text(request, "model", 80); (void)find(state.at("models"), id); state["selected_model"] = id;
    } else if (type == "lobby.host" || type == "lobby.join") {
        if (type == "lobby.join") {
            const auto address = text(request, "address", 64);
            if (address.find_first_not_of("0123456789.") != std::string::npos) throw std::runtime_error("Preview address requires IPv4 notation");
        }
        state["lobby"]["status"] = "Preview room";
    } else if (type == "lobby.ready") state["lobby"]["ready"] = !state["lobby"].at("ready").get<bool>();
    else if (type == "lobby.leave") state["lobby"]["status"] = "Offline";
    else if (type == "feedback.save") {
        (void)text(request, "details", 12000); (void)text(request, "summary", 240, true);
        if (request.at("kind") != "bug" && request.at("kind") != "suggestion") throw std::runtime_error("Invalid report kind");
        if (!request.at("screenshot").is_boolean() || !request.at("diagnostics").is_boolean()) throw std::runtime_error("Invalid attachment selection");
        state["last_report"] = "Preview report recorded";
    } else if (type == "controls.bind") {
        const auto action = text(request, "action", 80), key = text(request, "key", 32);
        (void)find(state.at("bindings"), action);
        if (key == "Escape" || key == "F10" || key == "F5") throw std::runtime_error("Key is reserved");
        std::string previous;
        for (auto &binding : state["bindings"]) if (binding.at("id") == action) previous = binding.at("key");
        for (auto &binding : state["bindings"]) if (binding.at("key") == key) binding["key"] = previous;
        for (auto &binding : state["bindings"]) if (binding.at("id") == action) binding["key"] = key;
    } else if (type == "teams.update") {
        const auto team = text(request, "team", 80), mode = text(request, "mode", 32);
        if (mode != "Off" && mode != "Learn" && mode != "Frozen") throw std::runtime_error("Unknown combat policy mode");
        (void)find(state.at("teams"), team);
        for (auto &entry : state["teams"]) if (entry.at("id") == team) entry["mode"] = mode;
    } else throw std::runtime_error("Unknown native request type");
}
} // namespace
FixtureHost::FixtureHost(Json snapshot) : snapshot_(std::move(snapshot)) { validate_json(snapshot_, 131072); }
Json FixtureHost::dispatch(const Json &requests) {
    Json response = {{"accepted", false}};
    try {
        validate_json(requests, 32768);
        if (!requests.is_array() || requests.empty() || requests.size() > 8) throw std::runtime_error("Request batch must contain 1..8 requests");
        Json candidate = snapshot_;
        for (const auto &request : requests) apply(candidate, request);
        candidate["revision"] = snapshot_.at("revision").get<unsigned>() + 1;
        snapshot_ = std::move(candidate);
        response["accepted"] = true;
        response["message"] = "Preview request accepted";
    } catch (const std::exception &error) { response["message"] = error.what(); }
    response["requests"] = requests;
    receipts_.push_back(response);
    return response;
}
} // namespace curved::interface_ui
