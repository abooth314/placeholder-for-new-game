#include "lua_vm.hpp"
extern "C" {
#include <lua.h>
#include <lauxlib.h>
}
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>

namespace curved::bots {
namespace {
void push_json(lua_State *L, const Json &value) {
    if (value.is_null()) lua_pushnil(L);
    else if (value.is_boolean()) lua_pushboolean(L, value.get<bool>());
    else if (value.is_number_unsigned()) {
        const auto n = value.get<std::uint64_t>();
        if (n > static_cast<std::uint64_t>(LUA_MAXINTEGER)) luaL_error(L, "Integer outside exact Lua range");
        lua_pushinteger(L, static_cast<lua_Integer>(n));
    } else if (value.is_number_integer()) lua_pushinteger(L, value.get<lua_Integer>());
    else if (value.is_number()) lua_pushnumber(L, value.get<double>());
    else if (value.is_string()) {
        const auto &s = value.get_ref<const std::string &>(); lua_pushlstring(L, s.data(), s.size());
    } else if (value.is_array()) {
        lua_createtable(L, static_cast<int>(value.size()), 0);
        for (std::size_t i = 0; i < value.size(); ++i) { push_json(L, value[i]); lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1)); }
    } else {
        lua_createtable(L, 0, static_cast<int>(value.size()));
        for (const auto &key : value.items()) {
            lua_pushlstring(L, key.key().data(), key.key().size()); push_json(L, key.value()); lua_rawset(L, -3);
        }
    }
}
// Only raw, allocation-free Lua reads occur here. C++ validation can throw
// normally; no lua_error crosses a C++ object owning memory.
Json read_json(lua_State *L, int index, unsigned depth, unsigned &nodes, std::set<const void *> &ancestors) {
    if (depth > 8 || ++nodes > 1024) throw std::runtime_error("Policy result depth/node budget exceeded");
    index = lua_absindex(L, index);
    switch (lua_type(L, index)) {
    case LUA_TNIL: return nullptr;
    case LUA_TBOOLEAN: return lua_toboolean(L, index) != 0;
    case LUA_TNUMBER:
        if (lua_isinteger(L, index)) return lua_tointeger(L, index);
        if (!std::isfinite(lua_tonumber(L, index))) throw std::runtime_error("Non-finite policy result");
        return lua_tonumber(L, index);
    case LUA_TSTRING: {
        std::size_t n = 0; const auto *s = lua_tolstring(L, index, &n);
        if (n > 4096) throw std::runtime_error("Policy string budget exceeded");
        return std::string(s, n);
    }
    case LUA_TTABLE: {
        if (lua_getmetatable(L, index)) { lua_pop(L, 1); throw std::runtime_error("Result metatables are not accepted"); }
        const auto *pointer = lua_topointer(L, index);
        if (!ancestors.insert(pointer).second) throw std::runtime_error("Cyclic policy result");
        Json object = Json::object(), array = Json::array();
        std::map<lua_Integer, Json> numbered;
        lua_pushnil(L);
        while (lua_next(L, index)) {
            auto value = read_json(L, -1, depth + 1, nodes, ancestors);
            if (lua_type(L, -2) == LUA_TSTRING) {
                std::size_t n = 0; const auto *key = lua_tolstring(L, -2, &n);
                if (n > 128) throw std::runtime_error("Policy key budget exceeded");
                object[std::string(key, n)] = std::move(value);
            } else if (lua_isinteger(L, -2) && lua_tointeger(L, -2) > 0 && lua_tointeger(L, -2) <= 256) {
                numbered[lua_tointeger(L, -2)] = std::move(value);
            } else throw std::runtime_error("Policy keys must be strings or bounded positive integers");
            lua_pop(L, 1);
        }
        ancestors.erase(pointer);
        if (!numbered.empty()) {
            if (!object.empty()) throw std::runtime_error("Mixed array/object result");
            for (auto &[key, value] : numbered) {
                if (key != static_cast<lua_Integer>(array.size() + 1)) throw std::runtime_error("Sparse result array");
                array.push_back(std::move(value));
            }
            return array;
        }
        return object;
    }
    default: throw std::runtime_error("Policy results must contain copied values only");
    }
}
}
struct PolicyVm::Impl {
    PreparedLuaVm vm;
    const Package &package;
    const Policy &policy;
    const h3::Space *space = nullptr;
    const Json *snapshot = nullptr, *memory = nullptr;
    int entry = LUA_NOREF;
    std::map<std::string, int, std::less<>> loaded;
    std::set<std::string, std::less<>> loading;
    std::string error;
    static Impl &self(lua_State *L) { return *static_cast<Impl *>(lua_touserdata(L, lua_upvalueindex(1))); }
    static h3::Vec point(lua_State *L, int index) {
        h3::Vec p;
        double *out[] = {&p.t, &p.x, &p.y, &p.z};
        luaL_checktype(L, index, LUA_TTABLE);
        for (unsigned i = 0; i < 4; ++i) {
            lua_rawgeti(L, index, i + 1); *out[i] = luaL_checknumber(L, -1); lua_pop(L, 1);
            if (!std::isfinite(*out[i])) luaL_error(L, "Non-finite native point");
        }
        return p;
    }
    static void push_point(lua_State *L, h3::Vec p) {
        lua_createtable(L, 4, 0);
        const double values[] = {p.t, p.x, p.y, p.z};
        for (unsigned i = 0; i < 4; ++i) { lua_pushnumber(L, values[i]); lua_rawseti(L, -2, i + 1); }
    }
    static int geometry(lua_State *L) {
        auto &me = self(L);
        const int operation = static_cast<int>(lua_tointeger(L, lua_upvalueindex(2)));
        if (!me.space) return luaL_error(L, "Geometry outside a policy call");
        // All locals in Lua-error paths are trivial. Exceptions are converted
        // only after their owning catch frame has returned.
        bool failed = false;
        try {
            const auto p = point(L, 1);
            if (operation == 0) { lua_pushnumber(L, me.space->dist(p, point(L, 2))); return 1; }
            if (operation == 1) {
                const auto x = luaL_checknumber(L, 2), y = luaL_checknumber(L, 3), z = luaL_checknumber(L, 4);
                const auto yaw = luaL_optnumber(L, 5, 0);
                if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || !std::isfinite(yaw) ||
                    std::hypot(x, y, z) > 240) return luaL_error(L, "Offset exceeds physical query bounds");
                push_point(L, me.space->offset(p, x, y, z, yaw)); return 1;
            }
            const auto q = point(L, 2);
            if (operation == 2) {
                const auto metres = luaL_checknumber(L, 3);
                if (!std::isfinite(metres) || std::abs(metres) > 120) return luaL_error(L, "Step exceeds query bounds");
                const auto tangent = me.space->log(p, q);
                const auto distance = me.space->norm(tangent);
                push_point(L, distance > 1e-8 ? me.space->exp(p, tangent * (metres / distance)) : p); return 1;
            }
            const auto f = me.space->frame(p);
            const auto delta = me.space->log(p, q);
            lua_createtable(L, 3, 0);
            const double values[] = {me.space->dot(delta, f.east), me.space->dot(delta, f.up), me.space->dot(delta, f.north)};
            for (unsigned i = 0; i < 3; ++i) { lua_pushnumber(L, values[i]); lua_rawseti(L, -2, i + 1); }
            return 1;
        } catch (const std::exception &e) { me.error = e.what(); failed = true; }
        if (failed) return luaL_error(L, "%s", me.error.c_str());
        return 0;
    }
    static int require_module(lua_State *L) {
        auto &me = self(L);
        const char *id = luaL_checkstring(L, 1);
        if (const auto found = me.loaded.find(id); found != me.loaded.end()) { lua_rawgeti(L, LUA_REGISTRYINDEX, found->second); return 1; }
        const auto found = me.package.modules.find(id);
        if (found == me.package.modules.end()) return luaL_error(L, "Undeclared module: %s", id);
        if (!me.loading.insert(id).second) return luaL_error(L, "Cyclic module: %s", id);
        bool failed = false;
        try { me.vm.push_chunk(found->second); }
        catch (const std::exception &e) { me.error = e.what(); failed = true; }
        if (failed) return luaL_error(L, "%s", me.error.c_str());
        if (lua_pcall(L, 0, 1, 0) != LUA_OK) return lua_error(L);
        if (lua_isnil(L, -1)) return luaL_error(L, "Module returned nil: %s", id);
        lua_pushvalue(L, -1);
        me.loaded[id] = luaL_ref(L, LUA_REGISTRYINDEX);
        me.loading.erase(id);
        return 1;
    }
    static int initialize(lua_State *L) {
        auto &me = *static_cast<Impl *>(lua_touserdata(L, 1));
        lua_pushlightuserdata(L, &me); lua_pushcclosure(L, require_module, 1); lua_setglobal(L, "require");
        lua_createtable(L, 0, 4);
        const char *names[] = {"distance", "offset", "step", "delta"};
        for (unsigned i = 0; i < 4; ++i) {
            lua_pushlightuserdata(L, &me); lua_pushinteger(L, i); lua_pushcclosure(L, geometry, 2); lua_setfield(L, -2, names[i]);
        }
        lua_setglobal(L, "geometry");
        bool failed = false;
        try { me.vm.push_chunk(me.policy.entry); }
        catch (const std::exception &e) { me.error = e.what(); failed = true; }
        if (failed) return luaL_error(L, "%s", me.error.c_str());
        lua_call(L, 0, 1);
        if (!lua_isfunction(L, -1)) return luaL_error(L, "Policy entry must return a function");
        me.entry = luaL_ref(L, LUA_REGISTRYINDEX);
        return 0;
    }
    static int invoke_call(lua_State *L) {
        auto &me = *static_cast<Impl *>(lua_touserdata(L, 1));
        if (!lua_checkstack(L, 64)) return luaL_error(L, "Policy stack budget exceeded");
        lua_rawgeti(L, LUA_REGISTRYINDEX, me.entry);
        push_json(L, *me.snapshot); push_json(L, *me.memory);
        lua_call(L, 2, 1);
        return 1;
    }
    Impl(const Package &p, const Policy &selected) : package(p), policy(selected) {
        auto *L = vm.state();
        vm.reset_budget(); lua_pushcfunction(L, initialize); lua_pushlightuserdata(L, this);
        if (lua_pcall(L, 1, 0, 0) != LUA_OK) fail();
    }
    [[noreturn]] void fail() {
        auto *L = vm.state(); std::size_t bytes = 0;
        const char *message = lua_type(L, -1) == LUA_TSTRING ? lua_tolstring(L, -1, &bytes) : nullptr;
        auto result = std::string(policy.entry.origin()) + ": ";
        if (message) result.append(message, std::min<std::size_t>(bytes, 2048));
        else result += "Lua allocation/budget failure or non-string error";
        lua_settop(L, 0); throw std::runtime_error(result);
    }
};
PolicyVm::PolicyVm(const Package &p, const Policy &selected) : impl_(std::make_unique<Impl>(p, selected)) {}
PolicyVm::~PolicyVm() = default;
std::size_t PolicyVm::memory_bytes() const { return impl_->vm.memory_bytes(); }
Json PolicyVm::invoke(const Json &snapshot, const Json &memory, const h3::Space &space) {
    auto &me = *impl_; auto *L = me.vm.state();
    me.snapshot = &snapshot; me.memory = &memory; me.space = &space;
    me.vm.reset_budget(); lua_pushcfunction(L, Impl::invoke_call); lua_pushlightuserdata(L, &me);
    if (lua_pcall(L, 1, 1, 0) != LUA_OK) { me.space = nullptr; me.fail(); }
    me.space = nullptr;
    try {
        unsigned nodes = 0; std::set<const void *> ancestors;
        auto result = read_json(L, -1, 0, nodes, ancestors);
        lua_settop(L, 0);
        return result;
    } catch (...) { lua_settop(L, 0); throw; }
}
} // namespace curved::bots
