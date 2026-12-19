#pragma once
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

struct lua_State;

namespace curved {
// Process-local bytecode compiled from bounded editable text with the pinned
// Lua VM. Pack-supplied bytecode is never accepted. Copies share immutable data.
class PreparedLua {
  public:
    PreparedLua() = default;
    explicit operator bool() const noexcept;
    std::string_view origin() const noexcept;
    std::string_view source_fingerprint() const noexcept;
    std::size_t bytecode_size() const noexcept;

  private:
    struct Data;
    std::shared_ptr<const Data> data_;
    friend PreparedLua prepare_lua(std::string_view source, std::string_view origin);
    friend class PreparedLuaVm;
};

PreparedLua prepare_lua(std::string_view source, std::string_view origin);

// Restricted base/table/math/string libraries, 2 MiB allocator and a fresh
// 20,000-instruction budget per protected operation. Bind APIs and invoke them
// through lua_pcall (or call()), including allocation-heavy native bindings.
class PreparedLuaVm {
  public:
    PreparedLuaVm();
    ~PreparedLuaVm();
    PreparedLuaVm(const PreparedLuaVm &) = delete;
    PreparedLuaVm &operator=(const PreparedLuaVm &) = delete;
    lua_State *state() const noexcept;
    // High-frequency observation tables can reuse released storage inside
    // this VM only. Both live and cached allocations count toward 2 MiB.
    void enable_block_reuse();
    void reset_budget() noexcept;
    // Leaves exactly one executable chunk on the stack on success. Does not
    // execute it; the domain installs bindings and calls it under protection.
    void push_chunk(const PreparedLua &chunk);
    void call(int arguments, int results);
    std::size_t memory_bytes() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace curved
