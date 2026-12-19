#include "content/lua_policy.hpp"
#include "content/bot_profiles.hpp"
#include "ai/combat_profiles.hpp"
#include "content/catalog.hpp"
#include "content/pack_inputs.hpp"
#include "core/path.hpp"
extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curved {
struct LuaPolicy::Impl {
    PreparedLuaVm vm;
    int function = LUA_NOREF, commands = 0;
    const PolicyContext *context = nullptr;
    PolicyDecision decision;
    static inline const char owner_key = 0;

    static Impl &owner(lua_State *L) {
        lua_rawgetp(L, LUA_REGISTRYINDEX, &owner_key);
        auto *result = static_cast<Impl *>(lua_touserdata(L, -1));
        lua_pop(L, 1);
        return *result;
    }
    static int observe(lua_State *L) {
        auto &me = owner(L);
        const double r = luaL_checknumber(L, 1);
        if (!me.context || !std::isfinite(r) || r < 0 || r > 24)
            return luaL_error(L, "observe radius must be finite in [0,24]");
        lua_newtable(L);
        int i = 0;
        for (auto &o : me.context->nearby)
            if (o.distance <= r && i < 24) {
                lua_createtable(L, 0, 7);
                lua_pushinteger(L, static_cast<lua_Integer>(o.ref));
                lua_setfield(L, -2, "ref");
                lua_pushnumber(L, o.distance);
                lua_setfield(L, -2, "distance");
                lua_pushnumber(L, o.health);
                lua_setfield(L, -2, "health");
                lua_pushnumber(L, o.max_health);
                lua_setfield(L, -2, "max_health");
                lua_pushboolean(L, o.ally);
                lua_setfield(L, -2, "ally");
                lua_pushboolean(L, o.enemy);
                lua_setfield(L, -2, "enemy");
                lua_pushboolean(L, o.healer);
                lua_setfield(L, -2, "healer");
                lua_rawseti(L, -2, ++i);
            }
        return 1;
    }
    static int choose(lua_State *L) {
        auto &me = owner(L);
        if (!me.context || ++me.commands > 4)
            return luaL_error(L, "policy command budget exceeded");
        const auto intent = static_cast<PolicyIntent>(lua_tointeger(L, lua_upvalueindex(1)));
        std::uint64_t target = 0;
        if (intent == PolicyIntent::Guard) {
            if (!me.context->guard_capability)
                return luaL_error(L, "actor lacks guard capability");
            const auto n = luaL_checkinteger(L, 1);
            if (n <= 0)
                return luaL_error(L, "invalid RefId");
            target = static_cast<std::uint64_t>(n);
            auto it = std::find_if(me.context->nearby.begin(), me.context->nearby.end(),
                                   [&](auto &o) { return o.ref == target && o.ally && o.healer; });
            if (it == me.context->nearby.end())
                return luaL_error(L, "guard requires an observed allied support actor");
        }
        me.decision = {intent, target};
        lua_pushboolean(L, true);
        return 1;
    }
    static int install_api(lua_State *L) {
        lua_pushvalue(L, 1);
        lua_rawsetp(L, LUA_REGISTRYINDEX, &owner_key);
        lua_newtable(L);
        lua_pushcfunction(L, observe);
        lua_setfield(L, -2, "observe");
        for (auto [name, intent] : {std::pair{"guard", PolicyIntent::Guard},
                                    {"advance", PolicyIntent::Advance},
                                    {"flank", PolicyIntent::Flank},
                                    {"cancel", PolicyIntent::Hold}}) {
            lua_pushinteger(L, static_cast<int>(intent));
            lua_pushcclosure(L, choose, 1);
            lua_setfield(L, -2, name);
        }
        lua_setglobal(L, "native");
        return 0;
    }
    static int retain(lua_State *L) {
        auto &me = owner(L);
        lua_pushvalue(L, 1);
        me.function = luaL_ref(L, LUA_REGISTRYINDEX);
        return 0;
    }
    static int invoke(lua_State *L) {
        auto &me = owner(L);
        const auto &context = *me.context;
        lua_rawgeti(L, LUA_REGISTRYINDEX, me.function);
        lua_createtable(L, 0, 4);
        lua_pushinteger(L, static_cast<lua_Integer>(context.self));
        lua_setfield(L, -2, "ref");
        lua_pushnumber(L, context.health);
        lua_setfield(L, -2, "health");
        lua_pushnumber(L, context.max_health);
        lua_setfield(L, -2, "max_health");
        lua_pushboolean(L, context.ignore_injured);
        lua_setfield(L, -2, "ignore_injured");
        lua_call(L, 1, 0);
        return 0;
    }
};

LuaPolicy::LuaPolicy(const BehaviorDef &definition) : impl_(std::make_unique<Impl>()) {
    auto &me = *impl_;
    auto *state = me.vm.state();
    lua_pushcfunction(state, Impl::install_api);
    lua_pushlightuserdata(state, &me);
    me.vm.call(1, 0);
    me.vm.push_chunk(definition.prepared ? definition.prepared : prepare_lua(definition.source, definition.location));
    me.vm.call(0, 1);
    if (!lua_isfunction(state, -1))
        throw std::runtime_error(definition.id + ": policy file must return a function");
    lua_pushcfunction(state, Impl::retain);
    lua_insert(state, -2);
    me.vm.call(1, 0);
}
LuaPolicy::~LuaPolicy() = default;
PolicyDecision LuaPolicy::plan(const PolicyContext &context) {
    auto &me = *impl_;
    auto *L = me.vm.state();
    me.context = &context;
    me.commands = 0;
    me.decision = {};
    lua_pushcfunction(L, Impl::invoke);
    try {
        me.vm.call(0, 0);
    } catch (...) {
        me.context = nullptr;
        me.decision = {};
        throw;
    }
    me.context = nullptr;
    return me.decision;
}
std::size_t LuaPolicy::memory_bytes() const {
    return impl_->vm.memory_bytes();
}
void LuaPolicy::validate(const BehaviorDef &definition) {
    LuaPolicy policy(definition);
}
std::vector<std::optional<unsigned>> lua_deployment_plan(const ScriptSource &script,
                                                         std::span<const std::string> factions) {
    struct Deployment {
        PreparedLuaVm vm;
        std::span<const std::string> factions;
        static int run(lua_State *L) {
            const auto &me = *static_cast<Deployment *>(lua_touserdata(L, 1));
            lua_pushvalue(L, 2);
            lua_createtable(L, static_cast<int>(me.factions.size()), 0);
            for (std::size_t i = 0; i < me.factions.size(); ++i) {
                const auto &id = me.factions[i];
                lua_pushlstring(L, id.data(), id.size());
                lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
            }
            lua_call(L, 1, 1);
            return 1;
        }
    } lua;
    lua.factions = factions;
    auto *state = lua.vm.state();
    lua.vm.push_chunk(script.prepared ? script.prepared : prepare_lua(script.source, script.location));
    lua.vm.call(0, 1);
    if (!lua_isfunction(state, -1))
        throw std::runtime_error(script.id + ": deployment script must return a function");
    lua_pushcfunction(state, Deployment::run);
    lua_insert(state, -2);
    lua_pushlightuserdata(state, &lua);
    lua_insert(state, -2);
    lua.vm.call(2, 1);
    if (!lua_istable(state, -1))
        throw std::runtime_error(script.id + ": deployment must return a table of faction IDs and counts");
    std::vector<std::optional<unsigned>> counts(factions.size());
    lua_pushnil(state);
    while (lua_next(state, -2)) {
        if (lua_type(state, -2) != LUA_TSTRING || !lua_isinteger(state, -1))
            throw std::runtime_error(script.id + ": deployment requires faction IDs and integer counts");
        std::size_t length;
        const auto *key = lua_tolstring(state, -2, &length);
        const auto found = std::find(factions.begin(), factions.end(), std::string_view(key, length));
        const auto count = lua_tointeger(state, -1);
        if (found == factions.end() || count < 0 || count > 48)
            throw std::runtime_error(script.id + ": unknown faction or count outside 0..48");
        counts[static_cast<std::size_t>(found - factions.begin())] = static_cast<unsigned>(count);
        lua_pop(state, 1);
    }
    return counts;
}

combat_ai::Profiles combat_ai::load_profiles(const std::filesystem::path &file) {
    PackInputs inputs;
    const PackSource source{"@combat-setup", std::filesystem::absolute(file).parent_path(), false};
    const auto prepared = prepare_lua(inputs.read_required(source, utf8_path(file.filename()), 65536), utf8_path(file));
    return load_prepared_bot_profiles(prepared, utf8_path(file));
}

combat_ai::Profiles load_prepared_bot_profiles(const PreparedLua &prepared, std::string_view origin) {
    using namespace combat_ai;
    struct Setup {
        PreparedLuaVm vm;
        Profiles profiles;
        unsigned count = 0;
        static const void *owner_key() {
            static const char key = 0;
            return &key;
        }
        static Setup &owner(lua_State *state) {
            lua_rawgetp(state, LUA_REGISTRYINDEX, owner_key());
            auto *result = static_cast<Setup *>(lua_touserdata(state, -1));
            lua_pop(state, 1);
            return *result;
        }
        static int add(lua_State *state) {
            auto &me = owner(state);
            std::size_t length = 0;
            const auto *id = luaL_checklstring(state, 1, &length);
            luaL_checktype(state, 2, LUA_TTABLE);
            const auto size = lua_rawlen(state, 2);
            const std::string_view base(id, length);
            if (length > 32 || !base.starts_with("core:") || length <= 5 ||
                base.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_", 5) != std::string_view::npos ||
                size == 0 || size > mount_action || me.count >= classes ||
                std::any_of(me.profiles.begin(), me.profiles.end(), [&](const auto &p) { return p.base == base; }))
                return luaL_error(state, "invalid or duplicate combat profile");
            std::array<Intent, actions> intents{};
            unsigned seen = 0;
            for (unsigned i = 0; i < size; ++i) {
                lua_rawgeti(state, 2, i + 1);
                const auto *name = luaL_checklstring(state, -1, &length);
                const std::string_view intent(name, length);
                const auto found = intent == "native" ? intent_names.begin() :
                    std::find(intent_names.begin(), intent_names.end(), intent);
                if (found == intent_names.end())
                    return luaL_error(state, "unknown combat intent");
                const auto index = static_cast<unsigned>(found - intent_names.begin());
                if (index >= first_ability_action)
                    return luaL_error(state, "bumper and mount intents use fixed native slots");
                if ((seen & (1U << index)) || (!i && index != 0))
                    return luaL_error(state, "combat intents must be unique and begin with route");
                seen |= 1U << index;
                intents[i] = static_cast<Intent>(index);
                lua_pop(state, 1);
            }
            try {
                me.profiles[me.count++] = {std::string(base), intents, static_cast<unsigned>(size)};
            } catch (const std::exception &) {
                return luaL_error(state, "combat profile allocation failed");
            }
            return 0;
        }
        static int install(lua_State *state) {
            lua_pushvalue(state, 1);
            lua_rawsetp(state, LUA_REGISTRYINDEX, owner_key());
            lua_newtable(state);
            lua_pushcfunction(state, add);
            lua_setfield(state, -2, "combat_policy");
            lua_setglobal(state, "native");
            return 0;
        }
    } lua;
    auto *state = lua.vm.state();
    lua_pushcfunction(state, Setup::install);
    lua_pushlightuserdata(state, &lua);
    lua.vm.call(1, 0);
    lua.vm.push_chunk(prepared);
    lua.vm.call(0, 1);
    if (!lua_isfunction(state, -1))
        throw std::runtime_error("Combat policy setup must return a function");
    lua.vm.call(0, 0);
    if (lua.count != classes)
        throw std::runtime_error(std::string(origin) + ": Expected seven combat profiles");
    return std::move(lua.profiles);
}

bool combat_ai::sandbox_map(std::string_view id) {
    constexpr std::array<std::string_view, 5> maps{
        "core:green_march", "core:three_crossings", "core:hollow_moor", "core:sunward_basin", "arena:combat"};
    return std::find(maps.begin(), maps.end(), id) != maps.end();
}
} // namespace curved
