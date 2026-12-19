#include "content/combat_lua.hpp"
extern "C" {
#include <lua.h>
#include <lauxlib.h>
}
#include <stdexcept>

namespace curved {
struct CombatScriptVm::Impl {
    PreparedLuaVm vm;
    const CombatAbility &ability;
    int function = LUA_NOREF;
    CombatScriptContext context;
    std::vector<CombatPlanEntry> entries;
    static Impl &owner(lua_State *L) {
        return *static_cast<Impl *>(lua_touserdata(L,lua_upvalueindex(1)));
    }
    static int action(lua_State *L) {
        auto &me=owner(L);
        const auto index=luaL_checkinteger(L,1);
        if(index<1 || static_cast<std::size_t>(index)>me.ability.operations.size() || me.entries.size()>=16)
            return luaL_error(L,"combat action index/budget exceeded");
        // Do not allow one physical action to be replayed or resource grants to be multiplied.
        for(const auto &entry:me.entries) if(entry.operation==static_cast<unsigned>(index-1))
            return luaL_error(L,"duplicate combat operation");
        me.entries.push_back({static_cast<unsigned>(index-1)});
        return 0;
    }
    static int invoke(lua_State *L) {
        auto &me=*static_cast<Impl *>(lua_touserdata(L,1));
        lua_rawgeti(L,LUA_REGISTRYINDEX,me.function);
        lua_createtable(L,0,4);
        lua_pushinteger(L,static_cast<lua_Integer>(me.context.source)); lua_setfield(L,-2,"source");
        lua_pushinteger(L,static_cast<lua_Integer>(me.context.target)); lua_setfield(L,-2,"target");
        lua_pushnumber(L,me.context.health); lua_setfield(L,-2,"health");
        lua_pushnumber(L,me.context.max_health); lua_setfield(L,-2,"max_health");
        lua_createtable(L,0,1);
        lua_pushlightuserdata(L,&me); lua_pushcclosure(L,action,1); lua_setfield(L,-2,"action");
        lua_call(L,2,0);
        return 0;
    }
    static int retain(lua_State *L) {
        auto &me=*static_cast<Impl *>(lua_touserdata(L,2));
        lua_pushvalue(L,1);
        lua_call(L,0,1);
        if(!lua_isfunction(L,-1)) return luaL_error(L,"combat script must return a function");
        me.function=luaL_ref(L,LUA_REGISTRYINDEX);
        return 0;
    }
    explicit Impl(const CombatAbility &p):ability(p) {
        if(!p.script) throw std::runtime_error(p.id+": missing prepared combat script");
        entries.reserve(16);
        auto *L=vm.state();
        vm.reset_budget();
        vm.push_chunk(*p.script);
        lua_pushcfunction(L,retain); lua_insert(L,-2);
        lua_pushlightuserdata(L,this);
        if(lua_pcall(L,2,0,0)!=LUA_OK) fail("load");
    }
    [[noreturn]] void fail(const char *phase) {
        auto *L=vm.state(); const char *error=lua_tostring(L,-1);
        const auto message=ability.id+": combat "+phase+": "+(error?error:"Lua budget/allocation error");
        lua_settop(L,0); entries.clear(); throw std::runtime_error(message);
    }
};
CombatScriptVm::CombatScriptVm(const CombatAbility &p):impl_(std::make_unique<Impl>(p)) {}
CombatScriptVm::~CombatScriptVm()=default;
std::vector<CombatPlanEntry> CombatScriptVm::plan(const CombatScriptContext &context) {
    auto &me=*impl_; me.context=context; me.entries.clear(); me.vm.reset_budget();
    auto *L=me.vm.state(); lua_settop(L,0);
    lua_pushcfunction(L,Impl::invoke); lua_pushlightuserdata(L,&me);
    if(lua_pcall(L,1,0,0)!=LUA_OK) me.fail("plan");
    return me.entries;
}
} // namespace curved
