#include "content/prepared_lua.hpp"
extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}
#include <array>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace curved {
namespace {
constexpr std::size_t source_limit = 65536, bytecode_limit = 256 * 1024;
std::string lua_error_message(lua_State *state) {
    // Do not coerce an arbitrary error object: coercion can itself allocate.
    const char *message = lua_type(state, -1) == LUA_TSTRING ? lua_tostring(state, -1) : nullptr;
    return message ? message : "Lua budget/allocation error";
}
std::string source_hash(std::string_view source) {
    std::uint64_t hash = 14695981039346656037ULL;
    const auto add = [&](std::string_view bytes) {
        for (const unsigned char byte : bytes) {
            hash ^= byte;
            hash *= 1099511628211ULL;
        }
    };
    add("curved-prepared-lua:1/lua:" LUA_VERSION_MAJOR "." LUA_VERSION_MINOR "." LUA_VERSION_RELEASE "/native-api:1/");
    add(source);
    std::ostringstream out;
    out << std::hex << std::setfill('0') << std::setw(16) << hash;
    return out.str();
}
} // namespace

struct PreparedLua::Data {
    std::string bytecode, origin, source_fingerprint;
};
PreparedLua::operator bool() const noexcept { return static_cast<bool>(data_); }
std::string_view PreparedLua::origin() const noexcept { return data_ ? data_->origin : std::string_view{}; }
std::string_view PreparedLua::source_fingerprint() const noexcept {
    return data_ ? data_->source_fingerprint : std::string_view{};
}
std::size_t PreparedLua::bytecode_size() const noexcept { return data_ ? data_->bytecode.size() : 0; }

struct PreparedLuaVm::Impl {
    // The Lua allocator supplies the exact old size on release. Keep only
    // short, aligned blocks with an exact size match. No Lua object or
    // reference survives release. No shared pool between scripts.
    struct Blocks {
        static constexpr std::size_t cap = 96 * 1024;
        std::array<void *, 257> bins{};
        std::size_t bytes = 0;
        bool eligible(std::size_t size) const noexcept {
            return size >= sizeof(void *) && size % 8 == 0 && size / 8 < bins.size();
        }
        bool retain(void *pointer, std::size_t size) noexcept {
            if (!eligible(size) || bytes + size > cap) return false;
            auto &head = bins[size / 8];
            std::memcpy(pointer, &head, sizeof(head));
            head = pointer;
            bytes += size;
            return true;
        }
        void *take(std::size_t size) noexcept {
            if (!eligible(size)) return nullptr;
            auto &head = bins[size / 8];
            void *result = head;
            if (result) {
                std::memcpy(&head, result, sizeof(head));
                bytes -= size;
            }
            return result;
        }
        void clear() noexcept {
            for (std::size_t i = 1; i < bins.size(); ++i)
                while (auto *block = take(i * 8)) std::free(block);
        }
        ~Blocks() { clear(); }
    };
    std::unique_ptr<Blocks> blocks;
    lua_State *state = nullptr;
    std::size_t bytes = 0;
    int instructions = 0;
    std::string origin;
    static constexpr std::size_t limit = 2 * 1024 * 1024;
    static void *allocate(void *context, void *pointer, std::size_t old_size, std::size_t new_size) {
        auto &me = *static_cast<Impl *>(context);
        if (!pointer)
            old_size = 0;
        if (new_size == 0) {
            if (pointer && me.blocks && me.blocks->retain(pointer, old_size))
                return nullptr;
            std::free(pointer);
            me.bytes -= old_size;
            return nullptr;
        }
        if (new_size > limit)
            return nullptr;
        if (me.blocks) {
            if (!pointer)
                if (auto *block = me.blocks->take(new_size)) return block;
            if (me.bytes - old_size > limit - new_size && me.blocks->bytes) {
                me.bytes -= me.blocks->bytes;
                me.blocks->clear();
            }
        }
        if (me.bytes - old_size > limit - new_size) return nullptr;
        void *result = std::realloc(pointer, new_size);
        if (result)
            me.bytes = me.bytes - old_size + new_size;
        return result;
    }
    static void hook(lua_State *state, lua_Debug *) {
        auto &me = **static_cast<Impl **>(lua_getextraspace(state));
        me.instructions += 100;
        if (me.instructions > 20000)
            luaL_error(state, "instruction budget (20000) exceeded");
    }
    static int open_libraries(lua_State *state) {
        luaL_requiref(state, "_G", luaopen_base, 1);
        lua_pop(state, 1);
        luaL_requiref(state, LUA_TABLIBNAME, luaopen_table, 1);
        lua_pop(state, 1);
        luaL_requiref(state, LUA_MATHLIBNAME, luaopen_math, 1);
        lua_pop(state, 1);
        luaL_requiref(state, LUA_STRLIBNAME, luaopen_string, 1);
        lua_pop(state, 1);
        for (const char *key : {"dofile", "loadfile", "load", "collectgarbage", "print", "warn", "pcall", "xpcall"}) {
            lua_pushnil(state);
            lua_setglobal(state, key);
        }
        lua_getglobal(state, "math");
        for (const char *key : {"random", "randomseed"}) {
            lua_pushnil(state);
            lua_setfield(state, -2, key);
        }
        lua_pop(state, 1);
        lua_getglobal(state, "string");
        for (const char *key : {"find", "match", "gmatch", "gsub", "dump"}) {
            lua_pushnil(state);
            lua_setfield(state, -2, key);
        }
        lua_pop(state, 1);
        return 0;
    }
    ~Impl() {
        if (blocks) {
            bytes -= blocks->bytes;
            blocks.reset();
        }
        if (state)
            lua_close(state);
    }
};

PreparedLuaVm::PreparedLuaVm() : impl_(std::make_unique<Impl>()) {
    auto &me = *impl_;
    me.state = lua_newstate(Impl::allocate, &me);
    if (!me.state)
        throw std::runtime_error("Lua allocation failed");
    *static_cast<Impl **>(lua_getextraspace(me.state)) = &me;
    lua_sethook(me.state, Impl::hook, LUA_MASKCOUNT, 100);
    lua_pushcfunction(me.state, Impl::open_libraries);
    call(0, 0);
}
PreparedLuaVm::~PreparedLuaVm() = default;
lua_State *PreparedLuaVm::state() const noexcept { return impl_->state; }
void PreparedLuaVm::enable_block_reuse() {
    if (!impl_->blocks) impl_->blocks = std::make_unique<Impl::Blocks>();
}
void PreparedLuaVm::reset_budget() noexcept { impl_->instructions = 0; }
std::size_t PreparedLuaVm::memory_bytes() const noexcept { return impl_->bytes; }
void PreparedLuaVm::push_chunk(const PreparedLua &chunk) {
    if (!chunk)
        throw std::runtime_error("Cannot load an unprepared Lua chunk");
    auto &me = *impl_;
    me.origin = chunk.data_->origin;
    reset_budget();
    const int top = lua_gettop(me.state);
    const auto &bytes = chunk.data_->bytecode;
    if (luaL_loadbufferx(me.state, bytes.data(), bytes.size(), me.origin.c_str(), "b") != LUA_OK) {
        const auto error = lua_error_message(me.state);
        lua_settop(me.state, top);
        throw std::runtime_error(me.origin + ": " + error);
    }
}
void PreparedLuaVm::call(int arguments, int results) {
    auto &me = *impl_;
    const int top = lua_gettop(me.state);
    if (arguments < 0 || results < LUA_MULTRET || arguments >= top)
        throw std::runtime_error(me.origin + ": invalid protected Lua call");
    const int base = top - arguments - 1;
    reset_budget();
    if (lua_pcall(me.state, arguments, results, 0) != LUA_OK) {
        const auto error = lua_error_message(me.state);
        lua_settop(me.state, base);
        throw std::runtime_error(me.origin + ": " + error);
    }
}

PreparedLua prepare_lua(std::string_view source, std::string_view origin) {
    const std::string location = origin.empty() ? "content Lua" : std::string(origin);
    if (source.size() > source_limit || location.size() > 4096 || location.find('\0') != location.npos)
        throw std::runtime_error(location.substr(0, 4096) + ": Lua source/origin budget exceeded");
    PreparedLuaVm compiler;
    auto *state = compiler.state();
    if (luaL_loadbufferx(state, source.data(), source.size(), location.c_str(), "t") != LUA_OK)
        throw std::runtime_error(location + ": " + lua_error_message(state));
    auto data = std::make_shared<PreparedLua::Data>();
    data->origin = location;
    data->source_fingerprint = source_hash(source);
    struct Output {
        std::string *bytes;
        static int write(lua_State *, const void *pointer, std::size_t size, void *context) noexcept {
            auto &out = *static_cast<Output *>(context);
            if (size > bytecode_limit - out.bytes->size())
                return 1;
            try {
                out.bytes->append(static_cast<const char *>(pointer), size);
                return 0;
            } catch (...) {
                return 1;
            }
        }
    } output{&data->bytecode};
    if (lua_dump(state, Output::write, &output, 0) != 0)
        throw std::runtime_error(location + ": prepared Lua bytecode budget/allocation exceeded");
    PreparedLua result;
    result.data_ = std::move(data);
    return result;
}
} // namespace curved
