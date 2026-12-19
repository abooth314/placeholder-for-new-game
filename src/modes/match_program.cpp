#include "modes/match_program.hpp"
#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <stdexcept>
extern "C" {
#include <lauxlib.h>
#include <lua.h>
}

namespace curved {
struct MatchProgram::Impl {
    enum class Kind { Score, Penalty, Owner, Timer, Value, Finish };
    struct Operation {
        Kind kind;
        int index = -1;
        std::int64_t value = 0;
        std::array<char, 65> key{};
    };
    PreparedLuaVm vm;
    int function = LUA_NOREF;
    std::array<Operation, 64> operations{};
    std::size_t count = 0;
    const MatchProgramState *input = nullptr;
    const MatchProgramEvent *event = nullptr;
    std::string error;

    static Impl &self(lua_State *state) {
        return *static_cast<Impl *>(lua_touserdata(state, lua_upvalueindex(1)));
    }
    static Operation &append(lua_State *state, Kind kind) {
        auto &context = self(state);
        if (!context.input || context.count == context.operations.size())
            luaL_error(state, "Match operation budget exceeded");
        auto &operation = context.operations[context.count++];
        operation = {kind};
        return operation;
    }
    static void key(lua_State *state, int argument, Operation &operation) {
        std::size_t length = 0;
        const auto *text = luaL_checklstring(state, argument, &length);
        if (!length || length > 64)
            luaL_error(state, "Match key must be 1..64 bytes");
        for (std::size_t i = 0; i < length; ++i)
            if (!(text[i] >= 'a' && text[i] <= 'z') && !(text[i] >= '0' && text[i] <= '9') &&
                text[i] != '_' && text[i] != '-' && text[i] != ':')
                luaL_error(state, "Invalid match key");
        std::memcpy(operation.key.data(), text, length);
    }
    static int score(lua_State *state) {
        auto &operation = append(state, Kind::Score);
        const auto team = luaL_checkinteger(state, 1), points = luaL_checkinteger(state, 2);
        if (team < 0 || team >= lua_Integer(self(state).input->scores.size()) || points < 0 ||
            points > 1000000)
            return luaL_error(state, "Invalid score award");
        operation.index = int(team);
        operation.value = points;
        return 0;
    }
    static int penalty(lua_State *state) {
        score(state);
        self(state).operations[self(state).count - 1].kind = Kind::Penalty;
        return 0;
    }
    static int owner(lua_State *state) {
        auto &operation = append(state, Kind::Owner);
        const auto objective = luaL_checkinteger(state, 1), team = luaL_checkinteger(state, 2);
        if (objective < 0 || objective >= lua_Integer(self(state).input->owners.size()) || team < -1 ||
            team >= lua_Integer(self(state).input->scores.size()))
            return luaL_error(state, "Invalid objective owner");
        operation.index = int(objective);
        operation.value = team;
        return 0;
    }
    static int timer(lua_State *state) {
        auto &operation = append(state, Kind::Timer);
        key(state, 1, operation);
        const auto ticks = luaL_checkinteger(state, 2);
        if (ticks < 1 || ticks > 1080000)
            return luaL_error(state, "Invalid timer deadline");
        operation.value = ticks;
        return 0;
    }
    static int value(lua_State *state) {
        auto &operation = append(state, Kind::Value);
        key(state, 1, operation);
        const auto value = luaL_checkinteger(state, 2);
        if (value < -1000000000 || value > 1000000000)
            return luaL_error(state, "Invalid match state value");
        operation.value = value;
        return 0;
    }
    static int finish(lua_State *state) {
        auto &operation = append(state, Kind::Finish);
        const auto winner = luaL_checkinteger(state, 1);
        if (winner < -1 || winner >= lua_Integer(self(state).input->scores.size()))
            return luaL_error(state, "Invalid match winner");
        operation.index = int(winner);
        key(state, 2, operation);
        return 0;
    }
    static void integer(lua_State *state, const char *name, lua_Integer value) {
        lua_pushinteger(state, value);
        lua_setfield(state, -2, name);
    }
    static void text(lua_State *state, const char *name, std::string_view value) {
        lua_pushlstring(state, value.data(), value.size());
        lua_setfield(state, -2, name);
    }
    static int bind(lua_State *state) {
        auto &context = self(state);
        lua_newtable(state);
        for (const auto &[name, callback] :
             std::array<std::pair<const char *, lua_CFunction>, 6>{{{"score", score},
                                                                    {"penalty", penalty},
                                                                    {"owner", owner},
                                                                    {"timer", timer},
                                                                    {"set", value},
                                                                    {"finish", finish}}}) {
            lua_pushlightuserdata(state, &context);
            lua_pushcclosure(state, callback, 1);
            lua_setfield(state, -2, name);
        }
        lua_setglobal(state, "native");
        return 0;
    }
    static int invoke(lua_State *state) {
        auto &context = self(state);
        lua_rawgeti(state, LUA_REGISTRYINDEX, context.function);
        lua_newtable(state);
        text(state, "kind", context.event->kind);
        text(state, "key", context.event->key);
        integer(state, "team", context.event->team);
        integer(state, "objective", context.event->objective);
        integer(state, "amount", context.event->amount);
        integer(state, "tick", lua_Integer(context.input->tick));
        lua_newtable(state);
        lua_newtable(state);
        for (std::size_t i = 0; i < context.input->scores.size(); ++i) {
            lua_pushinteger(state, context.input->scores[i]);
            lua_rawseti(state, -2, lua_Integer(i));
        }
        lua_setfield(state, -2, "scores");
        lua_newtable(state);
        for (std::size_t i = 0; i < context.input->owners.size(); ++i) {
            lua_pushinteger(state, context.input->owners[i]);
            lua_rawseti(state, -2, lua_Integer(i));
        }
        lua_setfield(state, -2, "owners");
        lua_newtable(state);
        for (const auto &[name, number] : context.input->values)
            integer(state, name.c_str(), number);
        lua_setfield(state, -2, "values");
        lua_newtable(state);
        for (const auto &[name, number] : context.input->observed)
            integer(state, name.c_str(), number);
        lua_setfield(state, -2, "observed");
        lua_newtable(state);
        for (const auto &[name, number] : context.input->parameters) {
            lua_pushnumber(state, number);
            lua_setfield(state, -2, name.c_str());
        }
        lua_setfield(state, -2, "parameters");
        lua_call(state, 2, 0);
        return 0;
    }
    explicit Impl(const PreparedLua &program) {
        auto *state = vm.state();
        lua_pushlightuserdata(state, this);
        lua_pushcclosure(state, bind, 1);
        vm.call(0, 0);
        vm.push_chunk(program);
        vm.call(0, 1);
        if (!lua_isfunction(state, -1))
            throw std::runtime_error(std::string(program.origin()) + ": match script must return a function");
        function = luaL_ref(state, LUA_REGISTRYINDEX);
    }
};
MatchProgram::MatchProgram(const PreparedLua &program) : impl_(std::make_unique<Impl>(program)) {}
MatchProgram::~MatchProgram() = default;
const std::string &MatchProgram::error() const {
    return impl_->error;
}
bool MatchProgram::dispatch(const MatchProgramEvent &event, MatchProgramState &state) {
    if (state.complete)
        return false;
    auto &context = *impl_;
    context.input = &state;
    context.event = &event;
    context.count = 0;
    auto *lua = context.vm.state();
    const int top = lua_gettop(lua);
    try {
        context.vm.reset_budget();
        lua_pushlightuserdata(lua, &context);
        lua_pushcclosure(lua, Impl::invoke, 1);
        context.vm.call(0, 0);
        auto candidate = state;
        for (std::size_t i = 0; i < context.count; ++i) {
            const auto &operation = context.operations[i];
            if (candidate.complete)
                throw std::runtime_error("No actions may follow match.finish");
            const std::string key(operation.key.data());
            switch (operation.kind) {
            case Impl::Kind::Score:
                candidate.scores.at(operation.index) =
                    std::min(1000000U, candidate.scores.at(operation.index) + unsigned(operation.value));
                break;
            case Impl::Kind::Penalty:
                candidate.scores.at(operation.index) -=
                    std::min(candidate.scores.at(operation.index), unsigned(operation.value));
                break;
            case Impl::Kind::Owner:
                candidate.owners.at(operation.index) = int(operation.value);
                break;
            case Impl::Kind::Timer:
                if (candidate.timers.size() >= 64 && !candidate.timers.contains(key))
                    throw std::runtime_error("Timer budget exceeded");
                if (candidate.tick > std::numeric_limits<MatchTick>::max() - MatchTick(operation.value))
                    throw std::runtime_error("Timer overflow");
                candidate.timers[key] = candidate.tick + MatchTick(operation.value);
                break;
            case Impl::Kind::Value:
                if (candidate.values.size() >= 64 && !candidate.values.contains(key))
                    throw std::runtime_error("Match state budget exceeded");
                candidate.values[key] = operation.value;
                break;
            case Impl::Kind::Finish:
                candidate.complete = true;
                candidate.winner = operation.index;
                candidate.reason = key;
                break;
            }
        }
        state = std::move(candidate);
        context.error.clear();
        context.input = nullptr;
        return true;
    } catch (const std::exception &error) {
        lua_settop(lua, top);
        context.input = nullptr;
        context.error = error.what();
        return false;
    }
}
} // namespace curved
