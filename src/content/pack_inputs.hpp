#pragma once
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace curved {
struct PackSource {
    std::string id;
    std::filesystem::path root;
    bool replace = false;
};

// Preparation-only, binary-safe input set. Reads are contained within their
// pack, bounded individually and in aggregate, and snapshotted on first use.
// The fingerprint includes ordered pack identities/replacement permissions and
// selected relative paths/bytes, independent of the order domains read them.
class PackInputs {
  public:
    PackInputs();
    explicit PackInputs(std::span<const PackSource> sources);
    ~PackInputs();
    PackInputs(PackInputs &&) noexcept;
    PackInputs &operator=(PackInputs &&) noexcept;
    PackInputs(const PackInputs &) = delete;
    PackInputs &operator=(const PackInputs &) = delete;

    void add_source(const PackSource &source);
    std::optional<std::string> read_optional(const PackSource &source, std::string_view relative,
                                           std::size_t max_bytes);
    std::string read_required(const PackSource &source, std::string_view relative, std::size_t max_bytes);
    std::string fingerprint() const;
    std::size_t selected_bytes() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

struct Catalog;
struct CombatContent;
struct MatchesContent;
struct LandscapeContent;
struct VisualsContent;
struct AudioContent;
void prepare_combat_content(Catalog &, PackInputs &);
void prepare_matches_content(Catalog &, PackInputs &);
void prepare_landscape_content(Catalog &, PackInputs &);
void prepare_visuals_content(Catalog &, PackInputs &);
void prepare_audio_content(Catalog &, PackInputs &);
} // namespace curved
