#include "content/pack_inputs.hpp"
#include "core/path.hpp"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace curved {
namespace fs = std::filesystem;
namespace {
constexpr std::size_t input_budget = 256 * 1024 * 1024;
constexpr std::size_t input_file_budget = 4096;

std::string relative_path(std::string_view relative) {
    if (relative.empty() || relative.size() > 1024 || relative.find('\0') != relative.npos ||
        relative.find(':') != relative.npos)
        throw std::runtime_error("Invalid pack-relative input path");
    std::string portable(relative);
    std::replace(portable.begin(), portable.end(), '\\', '/');
    const fs::path path = fs::path(std::u8string(portable.begin(), portable.end()));
    if (path.has_root_path())
        throw std::runtime_error("Absolute/rooted pack input path forbidden: " + portable);
    for (const auto &component : path) {
        if (component == "..")
            throw std::runtime_error("Pack input path escapes pack: " + portable);
        const auto name = utf8_path(component);
        if (name.empty() || name == ".")
            continue;
        if (name.back() == '.' || name.back() == ' ' || name.find_first_of("<>\"|?*") != name.npos ||
            std::any_of(name.begin(), name.end(), [](unsigned char ch) { return ch < 32; }))
            throw std::runtime_error("Nonportable pack input path forbidden: " + portable);
        auto device = name.substr(0, name.find('.'));
        std::transform(device.begin(), device.end(), device.begin(), [](unsigned char ch) {
            return static_cast<char>(std::tolower(ch));
        });
        if (device == "con" || device == "prn" || device == "aux" || device == "nul" ||
            (device.size() == 4 && (device.starts_with("com") || device.starts_with("lpt")) &&
             device[3] >= '1' && device[3] <= '9'))
            throw std::runtime_error("Device pack input path forbidden: " + portable);
    }
    const auto normalized = path.lexically_normal();
    if (normalized.empty() || normalized == ".")
        throw std::runtime_error("Pack input must name a file: " + portable);
    const auto generic = normalized.generic_u8string();
    return {reinterpret_cast<const char *>(generic.data()), generic.size()};
}

fs::path contained(const fs::path &root, const std::string &relative) {
    const auto path = fs::weakly_canonical(root / fs::path(std::u8string(relative.begin(), relative.end())));
    const auto from_root = path.lexically_relative(root);
    if (from_root.empty() || from_root == "." || from_root.has_root_path() || *from_root.begin() == "..")
        throw std::runtime_error("Pack input path escapes pack (including links): " + relative);
    return path;
}

// Length framing keeps different file/name boundaries distinct. This digest is
// a deterministic content identity, not an authenticity/security signature.
struct Fingerprint {
    std::uint64_t value = 14695981039346656037ULL;
    void byte(unsigned char ch) {
        value ^= ch;
        value *= 1099511628211ULL;
    }
    void size(std::uint64_t count) {
        for (unsigned i = 0; i < 8; ++i) {
            byte(static_cast<unsigned char>(count));
            count >>= 8;
        }
    }
    void field(std::string_view text) {
        size(text.size());
        for (const unsigned char ch : text)
            byte(ch);
    }
    std::string str() const {
        std::ostringstream out;
        out << std::hex << std::setfill('0') << std::setw(16) << value;
        return out.str();
    }
};
} // namespace

struct PackInputs::Impl {
    struct Source {
        PackSource pack;
        fs::path canonical_root;
        std::map<std::string, std::optional<std::string>> files;
    };
    std::vector<Source> sources;
    std::size_t bytes = 0, files = 0;

    Source &source(const PackSource &pack) {
        const auto root = fs::weakly_canonical(fs::absolute(pack.root));
        const auto found = std::find_if(sources.begin(), sources.end(), [&](const auto &entry) {
            return entry.pack.id == pack.id;
        });
        if (found != sources.end()) {
            if (found->canonical_root != root || found->pack.replace != pack.replace)
                throw std::runtime_error(pack.id + ": conflicting pack input identity");
            return *found;
        }
        if (pack.id.empty() || pack.id.size() > 128 || pack.root.empty() || sources.size() >= 32 ||
            !fs::is_directory(filesystem_io_path(root)))
            throw std::runtime_error(pack.id + ": missing/invalid pack input root");
        sources.push_back({pack, root, {}});
        return sources.back();
    }
};

PackInputs::PackInputs() : impl_(std::make_unique<Impl>()) {}
PackInputs::PackInputs(std::span<const PackSource> sources) : PackInputs() {
    for (const auto &source : sources)
        add_source(source);
}
PackInputs::~PackInputs() = default;
PackInputs::PackInputs(PackInputs &&) noexcept = default;
PackInputs &PackInputs::operator=(PackInputs &&) noexcept = default;
void PackInputs::add_source(const PackSource &source) {
    (void)impl_->source(source);
}

std::optional<std::string> PackInputs::read_optional(const PackSource &source, std::string_view relative,
                                                   std::size_t max_bytes) {
    std::string context = source.id + "/" + std::string(relative);
    try {
        if (max_bytes == 0 || max_bytes > input_budget)
            throw std::runtime_error("Invalid per-file input bound");
        auto &pack = impl_->source(source);
        const auto name = relative_path(relative);
        // Recheck containment even for a cached read: links cannot silently
        // change a selected input's meaning during preparation.
        const auto path = contained(pack.canonical_root, name);
        context = utf8_path(path) + " [" + source.id + "]";
        if (const auto found = pack.files.find(name); found != pack.files.end()) {
            if (found->second && found->second->size() > max_bytes)
                throw std::runtime_error("Selected input exceeds requested bound");
            return found->second;
        }
        if (impl_->files >= input_file_budget)
            throw std::runtime_error("Pack input file budget exceeded");
        const auto io_path = filesystem_io_path(path);
        std::error_code status_error;
        const auto status = fs::status(io_path, status_error);
        if (status_error && status_error != std::errc::no_such_file_or_directory)
            throw fs::filesystem_error("Cannot inspect pack input", path, status_error);
        if (!fs::exists(status)) {
            pack.files.emplace(name, std::nullopt);
            ++impl_->files;
            return std::nullopt;
        }
        if (!fs::is_regular_file(status))
            throw std::runtime_error("Pack input is not a regular file");
        const auto count = fs::file_size(io_path);
        if (count > max_bytes || count > input_budget - impl_->bytes)
            throw std::runtime_error("Pack input size/aggregate budget exceeded");
        std::ifstream stream(io_path, std::ios::binary);
        if (!stream)
            throw std::runtime_error("Cannot open pack input");
        std::string bytes(static_cast<std::size_t>(count), '\0');
        stream.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (stream.gcount() != static_cast<std::streamsize>(bytes.size()) || stream.bad())
            throw std::runtime_error("Short/failed pack input read");
        char extra = 0;
        if (stream.get(extra) || !stream.eof())
            throw std::runtime_error("Pack input changed size while reading");
        if (contained(pack.canonical_root, name) != path)
            throw std::runtime_error("Pack input link changed while reading");
        impl_->bytes += bytes.size();
        ++impl_->files;
        pack.files.emplace(name, bytes);
        return bytes;
    } catch (const std::exception &error) {
        throw std::runtime_error(context + ": " + error.what());
    }
}
std::string PackInputs::read_required(const PackSource &source, std::string_view relative, std::size_t max_bytes) {
    auto bytes = read_optional(source, relative, max_bytes);
    if (!bytes)
        throw std::runtime_error(source.id + "/" + std::string(relative) + ": required pack input is missing");
    return std::move(*bytes);
}
std::string PackInputs::fingerprint() const {
    Fingerprint hash;
    hash.field("curved-pack-inputs:1/lua:5.4.9/native-api:1");
    hash.size(impl_->sources.size());
    for (const auto &source : impl_->sources) {
        hash.field(source.pack.id);
        hash.byte(source.pack.replace ? 1 : 0);
        hash.size(source.files.size());
        for (const auto &[name, bytes] : source.files) {
            hash.field(name);
            hash.byte(bytes ? 1 : 0);
            if (bytes)
                hash.field(*bytes);
        }
    }
    return hash.str();
}
std::size_t PackInputs::selected_bytes() const {
    return impl_->bytes;
}
} // namespace curved
