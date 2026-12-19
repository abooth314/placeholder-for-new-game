#pragma once
#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

namespace curved::bots {
// Short lived, read-only input for one synchronous policy call. All numeric
// facts are copied after visibility. Text refers only to string literals or
// immutable catalog strings. Lua receives ordinary fresh, writable tables.
struct ContactValues {
    using Triple = std::array<double,3>;
    using Point = std::array<double,4>;
    struct Group { unsigned fields; bool array; };
    using Value = std::variant<bool, std::int64_t, std::uint64_t, double, std::string_view, Triple, Point, Group, std::string>;
    struct Item { const char *key; Value value; };
    std::vector<Item> items;
    // Only top-level snapshot keys can replace a JSON subtree. Mode
    // extensions, user parameters and policy memory always use their own
    // independent JSON, even if some of their keys have the same names.
    struct Section { std::string_view key; std::size_t first, end; };
    std::array<Section,7> sections{};
    unsigned count=0;
    // These are admission facts copied at the same time as the observation.
    // Scripts can change their own tables without changing any of these.
    Point origin{};
    std::vector<std::uint64_t> admitted;
    std::vector<std::string> usable;
    const Section *section(std::string_view key) const noexcept {
        for(unsigned i=0;i<count;++i)if(sections[i].key==key)return &sections[i];
        return nullptr;
    }

    // Flat prefix representation. Each Group introduces exactly 'fields'
    // immediately following values (subgroups count as one).
    struct Object {
        ContactValues &data;
        std::size_t index;
        Object(ContactValues &target, const char *key = nullptr, bool array=false) : data(target), index(data.items.size()) {
            data.items.push_back({key, Group{0,array}});
        }
        void count() { ++std::get<Group>(data.items[index].value).fields; }
        template<class T> void operator()(const char *name, const T &v) {
            count();
            if constexpr (std::is_same_v<T,bool>) data.items.push_back({name, v});
            else if constexpr (std::is_integral_v<T> && std::is_signed_v<T>) data.items.push_back({name, std::int64_t(v)});
            else if constexpr (std::is_integral_v<T>) data.items.push_back({name, std::uint64_t(v)});
            else if constexpr (std::is_floating_point_v<T>) data.items.push_back({name, double(v)});
            else if constexpr (std::is_convertible_v<const T&,std::string_view>) data.items.push_back({name, std::string_view(v)});
            else data.items.push_back({name,v});
        }
        Object group(const char *name) { count(); return {data, name}; }
        Object list(const char *name) { count(); return {data,name,true}; }
        Object row() { return group(nullptr); }
        void text(const char *key,std::string value) {
            count();data.items.push_back({key,std::move(value)});
        }
    };
    template<class F> void copy(const char *name,bool array,const F &writer) {
        if(count>=sections.size() || section(name))throw std::logic_error("Duplicate or excess observation section");
        const auto start=items.size();
        writer(Object{*this,name,array});
        sections[count++]={name,start,items.size()};
    }
};
} // namespace curved::bots
