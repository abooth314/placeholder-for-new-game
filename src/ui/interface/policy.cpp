#include "policy.hpp"
#include <cstdlib>
#include <lua.hpp>
#include <stdexcept>
#include <vector>

namespace curved::interface_ui {
namespace {
constexpr std::size_t memory_limit = 2 * 1024 * 1024;
struct Budget { std::size_t bytes = 0; int instructions = 0; };
void *allocate(void *user, void *pointer, std::size_t old_size, std::size_t size) {
    auto &budget = *static_cast<Budget *>(user);
    if (!pointer) old_size = 0;
    if (!size) { budget.bytes -= old_size; std::free(pointer); return nullptr; }
    if (size > memory_limit || budget.bytes - old_size > memory_limit - size) return nullptr;
    void *next = std::realloc(pointer, size);
    if (next) budget.bytes = budget.bytes - old_size + size;
    return next;
}
void instruction_hook(lua_State *state, lua_Debug *) {
    void *user = nullptr;
    lua_getallocf(state, &user);
    auto &budget = *static_cast<Budget *>(user);
    budget.instructions -= 100;
    if (budget.instructions <= 0) luaL_error(state, "Interface instruction budget exhausted");
}
int literal_contains(lua_State *state) {
    std::size_t length=0,needle_length=0;
    const auto *value=luaL_checklstring(state,1,&length);const auto *needle=luaL_checklstring(state,2,&needle_length);
    if(length>16384 || needle_length>16384)return luaL_error(state,"Literal text search exceeds its byte budget");
    lua_pushboolean(state,std::string_view(value,length).find(std::string_view(needle,needle_length))!=std::string_view::npos);return 1;
}
int setup(lua_State *state) {
    luaL_requiref(state, "_G", luaopen_base, 1); lua_pop(state, 1);
    luaL_requiref(state, LUA_TABLIBNAME, luaopen_table, 1); lua_pop(state, 1);
    luaL_requiref(state, LUA_STRLIBNAME, luaopen_string, 1); lua_pop(state, 1);
    luaL_requiref(state, LUA_MATHLIBNAME, luaopen_math, 1); lua_pop(state, 1);
    luaL_requiref(state, LUA_UTF8LIBNAME, luaopen_utf8, 1); lua_pop(state, 1);
    for (const char *name : {"dofile", "loadfile", "load", "collectgarbage", "pcall", "xpcall", "print", "warn", "setmetatable", "getmetatable"}) {
        lua_pushnil(state); lua_setglobal(state, name);
    }
    lua_getglobal(state, "string");
    for (const char *name : {"dump", "find", "match", "gmatch", "gsub"}) { lua_pushnil(state); lua_setfield(state, -2, name); }
    lua_pushcfunction(state,literal_contains);lua_setfield(state,-2,"contains");
    lua_pop(state, 1);
    lua_getglobal(state, "math");
    for (const char *name : {"random", "randomseed"}) { lua_pushnil(state); lua_setfield(state, -2, name); }
    lua_pop(state, 1);
    return 0;
}
// Build C++ storage before entering Lua. Only trivial automatic values occur
// in push_wire, so Lua's allocation-error longjmp cannot skip C++ destructors.
struct Wire {
    enum Kind { Null, Boolean, Integer, Number, String, Array, Object } kind = Null;
    bool boolean = false;
    lua_Integer integer = 0;
    double number = 0;
    std::string text;
    std::vector<Wire> children;
    std::vector<std::string> keys;
};
Wire wire(const Json &value) {
    Wire result;
    if (value.is_boolean()) { result.kind = Wire::Boolean; result.boolean = value.get<bool>(); }
    else if (value.is_number_integer()) { result.kind = Wire::Integer; result.integer = value.get<lua_Integer>(); }
    else if (value.is_number()) { result.kind = Wire::Number; result.number = value.get<double>(); }
    else if (value.is_string()) { result.kind = Wire::String; result.text = value.get<std::string>(); }
    else if (value.is_array()) { result.kind = Wire::Array; result.children.reserve(value.size()); for (const auto &item : value) result.children.push_back(wire(item)); }
    else if (value.is_object()) {
        result.kind = Wire::Object;
        result.keys.reserve(value.size()); result.children.reserve(value.size());
        for (const auto &[key, item] : value.items()) { result.keys.push_back(key); result.children.push_back(wire(item)); }
    }
    return result;
}
void push_wire(lua_State *state, const Wire &value) {
    if (!lua_checkstack(state, 8)) luaL_error(state, "Cannot grow interface argument stack");
    switch (value.kind) {
    case Wire::Null: lua_pushnil(state); break;
    case Wire::Boolean: lua_pushboolean(state, value.boolean); break;
    case Wire::Integer: lua_pushinteger(state, value.integer); break;
    case Wire::Number: lua_pushnumber(state, value.number); break;
    case Wire::String: lua_pushlstring(state, value.text.data(), value.text.size()); break;
    case Wire::Array:
        lua_createtable(state, int(value.children.size()), 0);
        for (std::size_t i = 0; i < value.children.size(); ++i) { push_wire(state, value.children[i]); lua_rawseti(state, -2, lua_Integer(i + 1)); }
        break;
    case Wire::Object:
        lua_createtable(state, 0, int(value.children.size()));
        for (std::size_t i = 0; i < value.children.size(); ++i) { push_wire(state, value.children[i]); lua_setfield(state, -2, value.keys[i].c_str()); }
        break;
    }
}
Json read_json(lua_State *state, int index, unsigned depth = 0) {
    if (depth > 12) throw std::runtime_error("Presenter result nesting exceeds its budget");
    index = lua_absindex(state, index);
    switch (lua_type(state, index)) {
    case LUA_TNIL: return nullptr;
    case LUA_TBOOLEAN: return bool(lua_toboolean(state, index));
    case LUA_TNUMBER:
        if (lua_isinteger(state, index)) return lua_tointeger(state, index);
        return lua_tonumber(state, index);
    case LUA_TSTRING: {
        std::size_t length = 0;
        const char *text = lua_tolstring(state, index, &length);
        if (length > 65536) throw std::runtime_error("Presenter result string exceeds its budget");
        return std::string(text, length);
    }
    case LUA_TTABLE: {
        Json object = Json::object(), array = Json::array();
        const auto length = lua_rawlen(state, index);
        if (length > 256) throw std::runtime_error("Presenter result array exceeds its budget");
        bool numeric = false, named = false;
        unsigned count = 0;
        lua_pushnil(state);
        while (lua_next(state, index)) {
            if (++count > 256) throw std::runtime_error("Presenter result table exceeds its budget");
            if (lua_isinteger(state, -2)) {
                const auto key = lua_tointeger(state, -2);
                if (key < 1 || lua_Unsigned(key) > length) throw std::runtime_error("Sparse presenter array rejected");
                numeric = true;
            } else if (lua_type(state, -2) == LUA_TSTRING) {
                named = true;
                std::size_t size = 0; const char *key = lua_tolstring(state, -2, &size);
                if (size > 80) throw std::runtime_error("Presenter result key exceeds its budget");
                object[std::string(key, size)] = read_json(state, -1, depth + 1);
            } else throw std::runtime_error("Presenter result keys must be names or sequential indices");
            lua_pop(state, 1);
        }
        if (numeric && named) throw std::runtime_error("Mixed presenter arrays and objects rejected");
        if (!named) {
            for (std::size_t i = 1; i <= length; ++i) {
                lua_rawgeti(state, index, lua_Integer(i)); array.push_back(read_json(state, -1, depth + 1)); lua_pop(state, 1);
            }
            return array;
        }
        return object;
    }
    default: throw std::runtime_error("Presenter returned an unsupported value");
    }
}
struct Invocation { const Wire *snapshot, *event, *manifest; int function; };
int invoke(lua_State *state) {
    const auto *args = static_cast<Invocation *>(lua_touserdata(state, 1));
    lua_rawgeti(state, LUA_REGISTRYINDEX, args->function);
    push_wire(state, *args->snapshot); push_wire(state, *args->event); push_wire(state, *args->manifest);
    lua_call(state, 3, 1);
    if (!lua_checkstack(state, 128)) return luaL_error(state, "Cannot grow interface result stack");
    return 1;
}
struct Source { const char *text; std::size_t size; int function = LUA_NOREF; };
int load(lua_State *state) {
    auto *source = static_cast<Source *>(lua_touserdata(state, 1));
    if (luaL_loadbufferx(state, source->text, source->size, "interface-presenter", "t") != LUA_OK) return lua_error(state);
    lua_call(state, 0, 1);
    if (!lua_isfunction(state, -1)) return luaL_error(state, "Interface presenter must return a function");
    source->function = luaL_ref(state, LUA_REGISTRYINDEX);
    return 0;
}
} // namespace
struct Policy::Vm {
    Budget budget;
    lua_State *state = nullptr;
    int function = LUA_NOREF;
    Vm() {
        state = lua_newstate(allocate, &budget);
        if (!state) throw std::runtime_error("Cannot allocate interface VM");
        lua_sethook(state, instruction_hook, LUA_MASKCOUNT, 100);
    }
    ~Vm() { if (state) lua_close(state); }
    void call(int arguments, int results) {
        budget.instructions = 100000;
        if (lua_pcall(state, arguments, results, 0) != LUA_OK) {
            const char *message = lua_type(state, -1) == LUA_TSTRING ? lua_tostring(state, -1) : nullptr;
            const std::string error = message ? message : "Interface VM allocation failure";
            lua_settop(state, 0);
            throw std::runtime_error(error);
        }
    }
};
Policy::Policy(std::string_view source) : vm_(std::make_unique<Vm>()) {
    if (source.size() > 65536) throw std::runtime_error("Interface source exceeds its budget");
    lua_pushcfunction(vm_->state, setup); vm_->call(0, 0);
    Source input{source.data(), source.size()};
    lua_pushcfunction(vm_->state, load); lua_pushlightuserdata(vm_->state, &input); vm_->call(1, 0);
    vm_->function = input.function;
}
Policy::~Policy() = default;
Json Policy::present(const Json &snapshot, const Json &event, const Json &manifest) {
    validate_json(snapshot, 131072); validate_json(event, 32768);
    const auto snapshot_wire = wire(snapshot), event_wire = wire(event), manifest_wire = wire(manifest);
    Invocation input{&snapshot_wire, &event_wire, &manifest_wire, vm_->function};
    lua_pushcfunction(vm_->state, invoke); lua_pushlightuserdata(vm_->state, &input);
    vm_->call(1, 1);
    try {
        auto output = read_json(vm_->state, -1);
        lua_settop(vm_->state, 0);
        validate_json(output, 262144);
        return output;
    } catch (...) { lua_settop(vm_->state, 0); throw; }
}
std::size_t Policy::bytes() const { return vm_->budget.bytes; }
} // namespace curved::interface_ui
