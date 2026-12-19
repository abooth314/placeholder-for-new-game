#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeindex>
#include <tuple>
#include <utility>
#include <vector>

namespace curved {
struct Catalog;
class PackInputs;
struct MapRecipe;
struct PackSource;

// An immutable, prepared numeric/record attachment. No file reader survives
// preparation. Records retain their strings for borrowed native recipe IDs.
struct LandscapeValue {
    enum class Kind { Number, String, Array } kind = Kind::Number;
    double number = 0;
    std::string string;
    std::vector<LandscapeValue> array;
};
struct LandscapeTableStorage {
    std::string id;
    unsigned scalar = 0; // 0 records, 1 u8, 2 u16, 3 i16, 4 i32, 5 f32, 6 f64
    std::size_t rows = 0;
    std::vector<std::byte> bytes;
    std::vector<LandscapeValue> records;
};
struct LandscapeContent {
    std::map<std::string, LandscapeTableStorage, std::less<>> tables;
    // Native batch evaluation caches belong to this immutable content set,
    // never to a mode/global world. They contain no file paths or loaders.
    mutable std::mutex cache_mutex;
    mutable std::map<std::pair<std::string, std::type_index>, std::shared_ptr<const void>> cache;
};

void prepare_landscape_content(Catalog &, PackInputs &);
void register_landscape_schema(std::string_view, std::type_index, void (*validate)(std::string_view));
void register_landscape_author(std::string_view, std::function<std::vector<LandscapeValue>()>);
std::map<std::string, std::vector<LandscapeValue>> author_landscape_tables();
void export_landscape_control_files(const std::filesystem::path &root);
std::vector<std::string> landscape_definition_files(const PackSource &, PackInputs &);
bool landscape_authoring();
class LandscapeAuthoring {
  public:
    LandscapeAuthoring();
    ~LandscapeAuthoring();
  private:
    bool previous_;
};
std::shared_ptr<const LandscapeContent> default_landscape_content();
std::shared_ptr<const LandscapeContent> current_landscape_content();
// Borrowed from the current evaluation frame (or the retained tool default).
// Lookup memos pair it with a weak owner to reject retired/reused addresses.
const LandscapeContent *current_landscape_identity();

// Scoped pure evaluator input, analogous to a native recipe evaluation frame.
// Every retained terrain callback installs its own content. Nested and concurrent
// evaluations restore their caller; no simulation/world state is kept here.
class LandscapeEvaluation {
  public:
    explicit LandscapeEvaluation(std::shared_ptr<const LandscapeContent> content);
    ~LandscapeEvaluation();
    LandscapeEvaluation(const LandscapeEvaluation &) = delete;
    LandscapeEvaluation &operator=(const LandscapeEvaluation &) = delete;
  private:
    std::shared_ptr<const LandscapeContent> previous_;
};
MapRecipe retain_landscape(MapRecipe recipe);
MapRecipe evaluate_landscape(const Catalog &, const std::function<MapRecipe()> &);
MapRecipe evaluate_landscape(std::shared_ptr<const LandscapeContent>, const std::function<MapRecipe()> &);

template<class Build> const auto &landscape_cached(std::string_view id, Build &&build) {
    using T = std::remove_cvref_t<std::invoke_result_t<Build>>;
    // Sampling calls these pure evaluators millions of times, including from
    // parallel navigation workers. A warm lookup must not allocate a key or
    // serialize those workers on the content cache's publication mutex.
    // The memo is non-owning: catalog retirement still releases every batch.
    struct Recent {
        std::string id;
        std::weak_ptr<const LandscapeContent> content;
        const LandscapeContent *identity = nullptr;
        const T *value = nullptr;
    };
    thread_local Recent recent;
    if (recent.value && recent.id == id && recent.identity == current_landscape_identity() &&
        !recent.content.expired())
        return *recent.value;
    const auto content = current_landscape_content();
    const auto key = std::pair{std::string(id), std::type_index(typeid(T))};
    const T *result = nullptr;
    {
        std::lock_guard lock(content->cache_mutex);
        const auto found = content->cache.find(key);
        if (found != content->cache.end()) result = static_cast<const T *>(found->second.get());
    }
    if (!result) {
        auto value = std::make_shared<const T>(std::forward<Build>(build)());
        std::lock_guard lock(content->cache_mutex);
        const auto [entry, inserted] = content->cache.emplace(key, std::move(value));
        result = static_cast<const T *>(entry->second.get());
    }
    recent = {std::string(id), content, content.get(), result};
    return *result;
}

namespace landscape_detail {
template<class T> struct Array : std::false_type {};
template<class T, std::size_t N> struct Array<std::array<T, N>> : std::true_type {};
struct Any { template<class T> operator T() const; };
template<class T, std::size_t... I> consteval bool aggregate(std::index_sequence<I...>) {
    return requires { T{(static_cast<void>(I), Any{})...}; };
}
template<class T, std::size_t N = 0> consteval std::size_t fields() {
    if constexpr (N == 16 || !aggregate<T>(std::make_index_sequence<N + 1>{})) return N;
    else return fields<T, N + 1>();
}
template<class T> void assign(T &, const LandscapeValue &);
template<class T> LandscapeValue observe(const T &);
template<class... T> LandscapeValue observed_members(const T &...members) {
    LandscapeValue value; value.kind = LandscapeValue::Kind::Array;
    (value.array.push_back(observe(members)), ...); return value;
}
template<class T> LandscapeValue observe(const T &v) {
    LandscapeValue value;
    if constexpr (std::is_arithmetic_v<T> || std::is_enum_v<T>) value.number = static_cast<double>(v);
    else if constexpr (std::is_same_v<T,const char *> || std::is_same_v<T,std::string> || std::is_same_v<T,std::string_view>) {
        value.kind = LandscapeValue::Kind::String; value.string = v;
    } else if constexpr (requires { v.begin(); v.end(); }) {
        value.kind = LandscapeValue::Kind::Array; for (const auto &member : v) value.array.push_back(observe(member));
    } else if constexpr (requires { landscape_observe(v); }) return landscape_observe(v);
    else {
        static_assert(std::is_aggregate_v<T>);
        constexpr auto n = fields<T>();
        if constexpr (n == 1) { const auto &[a] = v; return observed_members(a); }
        else if constexpr (n == 2) { const auto &[a,b] = v; return observed_members(a,b); }
        else if constexpr (n == 3) { const auto &[a,b,c] = v; return observed_members(a,b,c); }
        else if constexpr (n == 4) { const auto &[a,b,c,d] = v; return observed_members(a,b,c,d); }
        else if constexpr (n == 5) { const auto &[a,b,c,d,e] = v; return observed_members(a,b,c,d,e); }
        else if constexpr (n == 6) { const auto &[a,b,c,d,e,f] = v; return observed_members(a,b,c,d,e,f); }
        else if constexpr (n == 7) { const auto &[a,b,c,d,e,f,g] = v; return observed_members(a,b,c,d,e,f,g); }
        else if constexpr (n == 8) { const auto &[a,b,c,d,e,f,g,h] = v; return observed_members(a,b,c,d,e,f,g,h); }
        else if constexpr (n == 9) { const auto &[a,b,c,d,e,f,g,h,i] = v; return observed_members(a,b,c,d,e,f,g,h,i); }
        else if constexpr (n == 10) { const auto &[a,b,c,d,e,f,g,h,i,j] = v; return observed_members(a,b,c,d,e,f,g,h,i,j); }
        else if constexpr (n == 11) { const auto &[a,b,c,d,e,f,g,h,i,j,k] = v; return observed_members(a,b,c,d,e,f,g,h,i,j,k); }
        else if constexpr (n == 12) { const auto &[a,b,c,d,e,f,g,h,i,j,k,l] = v; return observed_members(a,b,c,d,e,f,g,h,i,j,k,l); }
        else if constexpr (n == 13) { const auto &[a,b,c,d,e,f,g,h,i,j,k,l,m] = v; return observed_members(a,b,c,d,e,f,g,h,i,j,k,l,m); }
        else if constexpr (n == 14) { const auto &[a,b,c,d,e,f,g,h,i,j,k,l,m,o] = v; return observed_members(a,b,c,d,e,f,g,h,i,j,k,l,m,o); }
        else static_assert(n > 0 && n < 15);
    }
    return value;
}
template<class T> T make(const LandscapeValue &v) {
    auto result = [&]() -> T {
        if constexpr (requires { landscape_record(std::type_identity<T>{}, v); })
            return landscape_record(std::type_identity<T>{}, v);
        else { T value{}; assign(value, v); return value; }
    }();
    if constexpr (requires { landscape_record(std::type_identity<T>{}, v); }) {
        if constexpr (requires { landscape_validate_record(result); }) landscape_validate_record(result);
        if constexpr (requires { result.landscape_valid(); })
            if(!result.landscape_valid())throw std::runtime_error("Landscape record outside evaluator bounds");
    }
    return result;
}
template<class... T> void members(const LandscapeValue &v, T &...members) {
    if (v.kind != LandscapeValue::Kind::Array || v.array.size() > sizeof...(T))
        throw std::runtime_error("Landscape record shape mismatch");
    std::size_t index = 0;
    const auto next = [&](auto &field) { if (index < v.array.size()) assign(field, v.array[index++]); };
    (next(members), ...);
}
template<class T> void assign(T &out, const LandscapeValue &v) {
    if constexpr (std::is_arithmetic_v<T> || std::is_enum_v<T>) {
        if (v.kind != LandscapeValue::Kind::Number || !std::isfinite(v.number))
            throw std::runtime_error("Landscape expected finite scalar");
        if constexpr (std::is_integral_v<T>) {
            if (std::trunc(v.number) != v.number || v.number < double(std::numeric_limits<T>::lowest()) ||
                v.number > double(std::numeric_limits<T>::max()))
                throw std::runtime_error("Landscape integer outside native range");
        }
        if constexpr (std::is_enum_v<T>) {
            using U = std::underlying_type_t<T>;
            if (std::trunc(v.number) != v.number || v.number < double(std::numeric_limits<U>::lowest()) ||
                v.number > double(std::numeric_limits<U>::max()))
                throw std::runtime_error("Landscape enum outside native range");
            if constexpr (requires { landscape_enum_limit(std::type_identity<T>{}); })
                if (v.number < 0 || v.number > landscape_enum_limit(std::type_identity<T>{}))
                    throw std::runtime_error("Landscape enum outside evaluator choices");
        }
        if constexpr (std::is_floating_point_v<T>) {
            if (v.number < -double(std::numeric_limits<T>::max()) || v.number > double(std::numeric_limits<T>::max()))
                throw std::runtime_error("Landscape scalar outside native range");
        }
        out = static_cast<T>(v.number);
    } else if constexpr (std::is_same_v<T, const char *>) {
        if (v.kind != LandscapeValue::Kind::String) throw std::runtime_error("Landscape expected string");
        out = v.string.c_str();
    } else if constexpr (std::is_same_v<T, std::string> || std::is_same_v<T, std::string_view>) {
        if (v.kind != LandscapeValue::Kind::String) throw std::runtime_error("Landscape expected string");
        out = v.string;
    } else if constexpr (Array<T>::value) {
        if (v.kind == LandscapeValue::Kind::Array && v.array.empty()) return; // Authored {} aggregate defaults.
        if (v.kind != LandscapeValue::Kind::Array || v.array.size() != out.size())
            throw std::runtime_error("Landscape array shape mismatch");
        for (std::size_t i = 0; i < out.size(); ++i) assign(out[i], v.array[i]);
    } else {
        static_assert(std::is_aggregate_v<T>, "Landscape records must be native aggregates");
        constexpr auto n = fields<T>();
        if constexpr (n == 1) { auto &[a] = out; members(v,a); }
        else if constexpr (n == 2) { auto &[a,b] = out; members(v,a,b); }
        else if constexpr (n == 3) { auto &[a,b,c] = out; members(v,a,b,c); }
        else if constexpr (n == 4) { auto &[a,b,c,d] = out; members(v,a,b,c,d); }
        else if constexpr (n == 5) { auto &[a,b,c,d,e] = out; members(v,a,b,c,d,e); }
        else if constexpr (n == 6) { auto &[a,b,c,d,e,f] = out; members(v,a,b,c,d,e,f); }
        else if constexpr (n == 7) { auto &[a,b,c,d,e,f,g] = out; members(v,a,b,c,d,e,f,g); }
        else if constexpr (n == 8) { auto &[a,b,c,d,e,f,g,h] = out; members(v,a,b,c,d,e,f,g,h); }
        else if constexpr (n == 9) { auto &[a,b,c,d,e,f,g,h,i] = out; members(v,a,b,c,d,e,f,g,h,i); }
        else if constexpr (n == 10) { auto &[a,b,c,d,e,f,g,h,i,j] = out; members(v,a,b,c,d,e,f,g,h,i,j); }
        else if constexpr (n == 11) { auto &[a,b,c,d,e,f,g,h,i,j,k] = out; members(v,a,b,c,d,e,f,g,h,i,j,k); }
        else if constexpr (n == 12) { auto &[a,b,c,d,e,f,g,h,i,j,k,l] = out; members(v,a,b,c,d,e,f,g,h,i,j,k,l); }
        else if constexpr (n == 13) { auto &[a,b,c,d,e,f,g,h,i,j,k,l,m] = out; members(v,a,b,c,d,e,f,g,h,i,j,k,l,m); }
        else if constexpr (n == 14) { auto &[a,b,c,d,e,f,g,h,i,j,k,l,m,o] = out; members(v,a,b,c,d,e,f,g,h,i,j,k,l,m,o); }
        else static_assert(n > 0 && n < 15, "Landscape record field budget");
    }
    if constexpr (requires { landscape_validate_record(out); }) landscape_validate_record(out);
    if constexpr (requires { out.landscape_valid(); })
        if(!out.landscape_valid())throw std::runtime_error("Landscape record outside evaluator bounds");
}
double scalar(const LandscapeTableStorage &, std::size_t &offset);
template<class T> void numeric(T &out, const LandscapeTableStorage &source, std::size_t &offset) {
    if constexpr (Array<T>::value) for (auto &v : out) numeric(v, source, offset);
    else if constexpr (requires(const LandscapeValue &v) { landscape_record(std::type_identity<T>{}, v); })
        throw std::runtime_error("Landscape numeric attachment cannot encode a named record");
    else {
        LandscapeValue v; v.number = scalar(source, offset); assign(out, v);
    }
}
} // namespace landscape_detail

// These tiny typed bindings replace compiled map tables. Data is evaluated in
// one bounded native batch and retained by the selected catalog's content set.
template<class T, std::size_t N = std::dynamic_extent> class LandscapeTable {
  public:
    using value_type = T;
    explicit LandscapeTable(std::string_view id) : id_(id) {
        register_landscape_schema(id, std::type_index(typeid(LandscapeTable)), [](std::string_view name) {
            LandscapeTable binding(name, Prepared{}); (void)binding.values();
        });
    }
    template<class Build> LandscapeTable(std::string_view id, Build build) : LandscapeTable(id) {
        factory_ = [build = std::move(build)] {
            const auto values = build(); return std::vector<T>(values.begin(),values.end());
        };
        register_landscape_author(id, [factory = factory_] {
            const auto values = factory(); std::vector<LandscapeValue> result; result.reserve(values.size());
            for (const auto &value : values) result.push_back(landscape_detail::observe(value));
            return result;
        });
    }
    static const std::vector<T> &evaluate(std::string_view id) {
        LandscapeTable binding(id, Prepared{}); return binding.values();
    }
    const std::vector<T> &values() const {
        if (landscape_authoring() && factory_) return landscape_cached("@author/" + std::string(id_),factory_);
        struct Recent {
            std::string id;
            std::weak_ptr<const LandscapeContent> content;
            const LandscapeContent *identity = nullptr;
            const std::vector<T> *value = nullptr;
        };
        thread_local Recent recent;
        if (recent.value && recent.id == id_ && recent.identity == current_landscape_identity() &&
            !recent.content.expired()) return *recent.value;
        const auto content = current_landscape_content();
        const auto &result = landscape_cached(id_, [&] {
            const auto content = current_landscape_content();
            const auto found = content->tables.find(id_);
            if (found == content->tables.end()) throw std::runtime_error("Missing landscape table " + std::string(id_));
            const auto &source = found->second;
            if constexpr (N != std::dynamic_extent)
                if (source.rows != N) throw std::runtime_error("Landscape fixed table shape mismatch " + std::string(id_));
            std::vector<T> result; result.reserve(source.rows);
            std::size_t offset = 0;
            for (std::size_t i = 0; i < source.rows; ++i) {
                if (source.scalar) {
                    if constexpr (std::is_default_constructible_v<T>) {
                        T value{}; landscape_detail::numeric(value, source, offset); result.push_back(value);
                    } else throw std::runtime_error("Landscape numeric record type mismatch");
                } else result.push_back(landscape_detail::make<T>(source.records.at(i)));
            }
            if (source.scalar && offset != source.bytes.size())
                throw std::runtime_error("Landscape scalar count mismatch " + std::string(id_));
            return result;
        });
        recent = {std::string(id_), content, content.get(), &result};
        return result;
    }
    const T *data() const { return values().data(); }
    constexpr std::size_t size() const {
        if constexpr (N != std::dynamic_extent) return N;
        else return values().size();
    }
    bool empty() const { return values().empty(); }
    const T *begin() const { return data(); }
    const T *end() const { return data() + size(); }
    const T &operator[](std::size_t i) const { return values().at(i); }
    const T &at(std::size_t i) const { return values().at(i); }
    const T &front() const { return values().front(); }
    const T &back() const { return values().back(); }
    operator std::span<const T>() const { return values(); }
  private:
    struct Prepared {};
    LandscapeTable(std::string_view id, Prepared) : id_(id) {}
    std::string_view id_;
    std::function<std::vector<T>()> factory_{};
};
template<class Build> auto authored_landscape_table(std::string_view id, Build build) {
    using Values = std::invoke_result_t<Build>;
    using T = typename Values::value_type;
    return LandscapeTable<T,std::tuple_size_v<Values>>(id,std::move(build));
}

// Compositions of named spans are resolved in the same content evaluation as
// their consumers, so a replacement pack never retains built-in span addresses.
template<class Build> class LandscapeComposition {
  public:
    using Container = std::invoke_result_t<Build>;
    using value_type = typename Container::value_type;
    LandscapeComposition(std::string_view id, Build build) : id_(id), build_(std::move(build)) {}
    const Container &values() const { return landscape_cached(id_, build_); }
    const value_type *data() const { return values().data(); }
    std::size_t size() const { return values().size(); }
    auto begin() const { return values().begin(); }
    auto end() const { return values().end(); }
    const value_type &operator[](std::size_t i) const { return values().at(i); }
    operator std::span<const value_type>() const { return {data(), size()}; }
  private:
    std::string_view id_;
    Build build_;
};
template<class Build> LandscapeComposition(std::string_view, Build) -> LandscapeComposition<Build>;
} // namespace curved
