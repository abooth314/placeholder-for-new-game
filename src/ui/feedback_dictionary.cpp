// Adapted from the Mandelrift V2 feedback interface and offline spelling editor.
#include "ui/feedback_dictionary.hpp"
#include "app/feedback_report.hpp"
#include "core/path.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <limits>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace curved::spelling {
namespace {

constexpr std::size_t MaximumPersonalWords = 10'000, MaximumWordBytes = 256;
constexpr std::size_t MaximumDraftCharacters = feedback_draft_limit;
constexpr std::size_t MaximumTextBytes = MaximumDraftCharacters * 4;
constexpr std::size_t MaximumLexiconBytes = 4 * 1024 * 1024;
constexpr std::size_t MaximumPersonalBytes = 3 * 1024 * 1024;
constexpr std::size_t MaximumSuggestedWordBytes = 32;
constexpr std::array<std::string_view, 39> GameTerms = {
    "Asterhallow", "hyperboloid", "Fermi",      "Rimegate", "Coppermere", "Swordsman", "Oathkeeper", "Infiltrator",
    "Arcanist",    "Shield",      "Weapon",     "Cleric",   "Mend",       "Radiance",  "Ragdoll",    "noclip",
    "waystation",  "OpenGL",      "Canvas",     "HUD",      "FPS",        "LAN",       "gamepad",    "loadout",
    "minimap",     "cooldown",    "respawn",    "despawn",  "hitbox",     "debuff",    "buff",       "hitscan",
    "coop",        "Greenmarch",  "Hollowmoor", "Sunward",  "MinGW",      "Ninja",     "RmlUi"};
constexpr std::array<std::pair<std::string_view, std::string_view>, 12> Preferred = {{{"teh", "the"},
                                                                                      {"adn", "and"},
                                                                                      {"wiht", "with"},
                                                                                      {"sheild", "Shield"},
                                                                                      {"wepon", "weapon"},
                                                                                      {"freind", "friend"},
                                                                                      {"curvatre", "curvature"},
                                                                                      {"swordsamn", "Swordsman"},
                                                                                      {"definately", "definitely"},
                                                                                      {"becuase", "because"},
                                                                                      {"recieve", "receive"},
                                                                                      {"thier", "their"}}};

struct Rune {
    std::uint32_t code = 0;
    std::size_t begin = 0, end = 0;
    bool valid = false;
};
Rune Next(std::string_view text, std::size_t at) {
    Rune result;
    result.begin = at;
    result.end = at + 1;
    const auto first = static_cast<unsigned char>(text[at]);
    if (first < 128) {
        result.code = first;
        result.valid = true;
        return result;
    }
    const std::size_t length = first >= 0xc2 && first <= 0xdf   ? 2
                               : first >= 0xe0 && first <= 0xef ? 3
                               : first >= 0xf0 && first <= 0xf4 ? 4
                                                                : 0;
    if (!length || length > text.size() - at)
        return result;
    std::uint32_t code = first & ((1u << (7 - length)) - 1);
    for (std::size_t i = 1; i < length; ++i) {
        const auto byte = static_cast<unsigned char>(text[at + i]);
        if ((byte & 0xc0) != 0x80)
            return result;
        code = (code << 6) | (byte & 0x3f);
    }
    const std::uint32_t minimum = length == 2 ? 0x80u : length == 3 ? 0x800u : 0x10000u;
    if (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff))
        return result;
    result.code = code;
    result.end = at + length;
    result.valid = true;
    return result;
}
bool ValidUtf8(std::string_view text) {
    for (std::size_t at = 0; at < text.size();) {
        const auto rune = Next(text, at);
        if (!rune.valid)
            return false;
        at = rune.end;
    }
    return true;
}
bool AsciiLetter(std::uint32_t code) {
    return (code >= 'A' && code <= 'Z') || (code >= 'a' && code <= 'z');
}
bool Letter(std::uint32_t code) {
    return AsciiLetter(code) || code == 0xaa || code == 0xba ||
           (code >= 0xc0 && code <= 0x2af && code != 0xd7 && code != 0xf7) || (code >= 0x370 && code <= 0x1fff) ||
           (code >= 0x2c00 && code <= 0xd7ff) || (code >= 0xf900 && code <= 0xfdcf) ||
           (code >= 0x10000 && code <= 0x1efff) || (code >= 0x20000 && code <= 0x3134f);
}
bool Combining(std::uint32_t code) {
    return (code >= 0x300 && code <= 0x36f) || (code >= 0x1ab0 && code <= 0x1aff) ||
           (code >= 0x1dc0 && code <= 0x1dff) || (code >= 0x20d0 && code <= 0x20ff) ||
           (code >= 0xfe20 && code <= 0xfe2f) || code == 0x200c || code == 0x200d;
}
bool Apostrophe(std::uint32_t code) {
    return code == '\'' || code == 0x2019;
}
struct Token {
    Issue issue;
    bool english = true;
};
template <class Visit> void VisitTokens(std::string_view text, Visit visit) {
    for (std::size_t at = 0; at < text.size();) {
        auto rune = Next(text, at);
        if (!rune.valid || !Letter(rune.code)) {
            at = rune.end;
            continue;
        }
        const auto begin = at;
        bool english = true;
        while (at < text.size()) {
            rune = Next(text, at);
            if (!rune.valid)
                break;
            if (Letter(rune.code) || Combining(rune.code)) {
                english = english && AsciiLetter(rune.code);
                at = rune.end;
                continue;
            }
            if (Apostrophe(rune.code) && rune.end < text.size()) {
                const auto following = Next(text, rune.end);
                if (following.valid && Letter(following.code)) {
                    at = rune.end;
                    continue;
                }
            }
            break;
        }
        visit(text.substr(begin, at - begin), begin, at, english);
    }
}
std::vector<Token> Tokens(std::string_view text) {
    std::vector<Token> tokens;
    VisitTokens(text, [&](std::string_view word, std::size_t begin, std::size_t end, bool english) {
        tokens.push_back({{std::string(word), begin, end}, english});
    });
    return tokens;
}
std::string Key(std::string_view word) {
    std::string result;
    result.reserve(word.size());
    for (std::size_t at = 0; at < word.size();) {
        const auto rune = Next(word, at);
        if (rune.valid && rune.code == 0x2019)
            result += '\'';
        else if (rune.valid && rune.code >= 'A' && rune.code <= 'Z')
            result += static_cast<char>(rune.code + 'a' - 'A');
        else
            result.append(word.substr(at, rune.end - at));
        at = rune.end;
    }
    return result;
}
bool PersonalWord(std::string_view word) {
    if (word.empty() || word.size() > MaximumWordBytes)
        return false;
    const auto tokens = Tokens(word);
    if (tokens.size() != 1 || tokens[0].issue.begin || tokens[0].issue.end != word.size())
        return false;
    std::size_t letters = 0;
    for (std::size_t at = 0; at < word.size();) {
        const auto rune = Next(word, at);
        at = rune.end;
        if (++letters > 64)
            return false;
    }
    return true;
}
bool ReadWords(const std::filesystem::path &path, std::size_t maximum_bytes, std::size_t maximum_words,
               bool personal, std::unordered_set<std::string> &output, std::string &error) {
    const auto input = filesystem_io_path(path);
    std::error_code code;
    const auto size = std::filesystem::file_size(input, code);
    if (code) {
        error = "Cannot read spelling dictionary: " + code.message();
        return false;
    }
    if (size > maximum_bytes) {
        error = "Spelling dictionary exceeds its size limit.";
        return false;
    }
    std::ifstream file(input, std::ios::binary);
    if (!file) {
        error = "Cannot open spelling dictionary.";
        return false;
    }
    std::unordered_set<std::string> words;
    std::size_t line_number = 0;
    for (std::string line; std::getline(file, line);) {
        ++line_number;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty())
            continue;
        if (!ValidUtf8(line)) {
            error = "Spelling dictionary " + path.filename().generic_string() +
                    " contains invalid UTF-8 on line " + std::to_string(line_number) +
                    ". Replace it with a valid UTF-8 word list.";
            return false;
        }
        if (line.size() > MaximumWordBytes || (personal && !PersonalWord(line)) ||
            std::any_of(line.begin(), line.end(), [](unsigned char c) { return c < 32 || c == 127; })) {
            error = "Spelling dictionary contains an invalid word.";
            return false;
        }
        words.insert(Key(line));
        if (words.size() > maximum_words) {
            error = "Spelling dictionary exceeds its word limit.";
            return false;
        }
    }
    if (file.bad()) {
        error = "Spelling dictionary could not be read completely.";
        return false;
    }
    output = std::move(words);
    return true;
}

std::string MatchCase(std::string_view original, std::string candidate) {
    const bool uppercase =
        std::all_of(original.begin(), original.end(), [](unsigned char c) { return c < 'a' || c > 'z'; });
    if (uppercase)
        for (auto &c : candidate) {
            if (c >= 'a' && c <= 'z')
                c = static_cast<char>(c + 'A' - 'a');
        }
    else if (!original.empty() && original.front() >= 'A' && original.front() <= 'Z' && !candidate.empty() &&
             candidate.front() >= 'a' && candidate.front() <= 'z')
        candidate.front() = static_cast<char>(candidate.front() + 'A' - 'a');
    return candidate;
}
int Distance(std::string_view left, std::string_view right) {
    constexpr int limit = 2;
    if (left.size() > MaximumSuggestedWordBytes || right.size() > MaximumSuggestedWordBytes + limit ||
        (left.size() > right.size() ? left.size() - right.size() : right.size() - left.size()) > limit)
        return limit + 1;
    std::array<int, MaximumSuggestedWordBytes + limit + 1> previous{}, before_previous{}, current{};
    for (std::size_t j = 0; j <= right.size(); ++j)
        previous[j] = static_cast<int>(j);
    for (std::size_t i = 1; i <= left.size(); ++i) {
        current[0] = static_cast<int>(i);
        int minimum = current[0];
        for (std::size_t j = 1; j <= right.size(); ++j) {
            current[j] = std::min(
                {current[j - 1] + 1, previous[j] + 1, previous[j - 1] + (left[i - 1] == right[j - 1] ? 0 : 1)});
            if (i > 1 && j > 1 && left[i - 1] == right[j - 2] && left[i - 2] == right[j - 1])
                current[j] = std::min(current[j], before_previous[j - 2] + 1);
            minimum = std::min(minimum, current[j]);
        }
        if (minimum > limit)
            return limit + 1;
        before_previous = previous;
        previous = current;
    }
    return previous[right.size()];
}

// Exclusive staging plus atomic replacement preserves the prior personal list
// if writing fails. Only the staging file successfully created here is removed.
bool PublishPersonal(const std::filesystem::path &target, std::string_view text, std::string &error) {
    if (target.empty()) {
        error = "The word is accepted for this session. Personal dictionary storage is unavailable.";
        return false;
    }
    const auto destination = filesystem_io_path(target);
    auto parent = destination.parent_path();
    if (parent.empty())
        parent = std::filesystem::current_path();
    std::filesystem::create_directories(parent);
    static std::atomic<std::uint64_t> serial{0};
    for (unsigned attempt = 0; attempt < 8; ++attempt) {
        auto candidate = destination;
        candidate += ".pending-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
                     "-" + std::to_string(serial.fetch_add(1, std::memory_order_relaxed));
        std::error_code failure;
#ifdef _WIN32
        HANDLE file = CreateFileW(candidate.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            const auto code = GetLastError();
            if (code == ERROR_FILE_EXISTS || code == ERROR_ALREADY_EXISTS)
                continue;
            error = "Cannot create personal dictionary: " + std::system_category().message(static_cast<int>(code));
            return false;
        }
        DWORD written = 0;
        if (!WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr))
            failure = std::error_code(static_cast<int>(GetLastError()), std::system_category());
        else if (written != text.size())
            failure = std::make_error_code(std::errc::io_error);
        else if (!FlushFileBuffers(file))
            failure = std::error_code(static_cast<int>(GetLastError()), std::system_category());
        if (!CloseHandle(file) && !failure)
            failure = std::error_code(static_cast<int>(GetLastError()), std::system_category());
        if (!failure &&
            !MoveFileExW(candidate.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            failure = std::error_code(static_cast<int>(GetLastError()), std::system_category());
#else
        const int file = open(candidate.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (file < 0) {
            if (errno == EEXIST)
                continue;
            error = "Cannot create personal dictionary: " + std::generic_category().message(errno);
            return false;
        }
        std::size_t offset = 0;
        while (offset < text.size()) {
            const auto written = write(file, text.data() + offset, text.size() - offset);
            if (written < 0 && errno == EINTR)
                continue;
            if (written <= 0) {
                failure = std::error_code(written < 0 ? errno : EIO, std::generic_category());
                break;
            }
            offset += static_cast<std::size_t>(written);
        }
        if (!failure && fsync(file) != 0)
            failure = std::error_code(errno, std::generic_category());
        if (close(file) != 0 && !failure)
            failure = std::error_code(errno, std::generic_category());
        if (!failure) {
            std::error_code rename_error;
            std::filesystem::rename(candidate, destination, rename_error);
            failure = rename_error;
        }
#endif
        if (failure) {
            std::error_code ignored;
            std::filesystem::remove(candidate, ignored);
            error = "The word is accepted for this session. Personal dictionary could not be saved: " +
                    failure.message();
            return false;
        }
        return true;
    }
    error = "The word is accepted for this session. Personal dictionary staging files are busy.";
    return false;
}

} // namespace

class Model::State {
  public:
    struct Field {
        std::string text;
        std::vector<Issue> ignored, issues;
    };
    std::filesystem::path dictionary_path, custom_path;
    std::unordered_set<std::string> words, no_suggest, custom, vocabulary;
    std::array<std::vector<std::string>, MaximumSuggestedWordBytes + 3> buckets;
    std::unordered_map<std::string, Field> fields;
    std::string diagnostic;
    bool attempted = false, ready = false, suggestions_ready = false, custom_loaded = false,
         custom_writable = true, bucketed = false;

    void LoadCustom() {
        if (custom_loaded)
            return;
        custom_loaded = true;
        if (custom_path.empty())
            return;
        std::error_code error;
        const bool exists = std::filesystem::exists(filesystem_io_path(custom_path), error);
        if (!error && !exists)
            return;
        if (error ||
            !ReadWords(custom_path, MaximumPersonalBytes, MaximumPersonalWords, true, custom, diagnostic)) {
            custom_writable = false;
            if (error)
                diagnostic = "Cannot inspect personal dictionary: " + error.message();
        }
    }
    bool Load() {
        LoadCustom();
        if (attempted)
            return ready;
        attempted = true;
        if (dictionary_path.empty()) {
            diagnostic = "The local spelling dictionary path is unavailable.";
            return false;
        }
        if (!ReadWords(dictionary_path / "english.words", MaximumLexiconBytes, 250'000, false, words,
                       diagnostic) ||
            words.empty()) {
            if (diagnostic.empty())
                diagnostic = "The local spelling dictionary is empty.";
            return false;
        }
        for (const auto term : GameTerms) {
            words.insert(Key(term));
            words.insert(Key(term) + "'s");
        }
        ready = true;
        suggestions_ready =
            ReadWords(dictionary_path / "no-suggest.words", 64 * 1024, 10'000, false, no_suggest, diagnostic);
        return true;
    }
    bool Known(std::string_view word) const {
        const auto key = Key(word);
        return words.contains(key) || custom.contains(key) || vocabulary.contains(key);
    }
    void Check(Field &field) {
        field.issues.clear();
        if (field.text.empty())
            return;
        bool checked_dictionary = false, available = false;
        // Keep spans into the retained field text while scanning. Ordinary
        // words need no owning token or temporary whole-draft token vector.
        VisitTokens(field.text, [&](std::string_view word, std::size_t begin, std::size_t end, bool english) {
            if (!english)
                return;
            if (!checked_dictionary) {
                available = Load();
                checked_dictionary = true;
            }
            if (!available || Known(word))
                return; // Missing assets never flag every word.
            const auto ignored = std::find_if(field.ignored.begin(), field.ignored.end(), [&](const Issue &issue) {
                return issue.begin == begin && issue.end == end && issue.word == word;
            });
            if (ignored == field.ignored.end())
                field.issues.push_back({std::string(word), begin, end});
        });
    }
    void Recheck() {
        for (auto &[name, field] : fields) {
            (void)name;
            Check(field);
        }
    }
};

Model::Model(std::filesystem::path dictionary_directory, std::filesystem::path custom_dictionary_file)
    : state_(std::make_unique<State>()) {
    state_->dictionary_path = std::move(dictionary_directory);
    state_->custom_path = std::move(custom_dictionary_file);
}
Model::~Model() = default;
const std::vector<Issue> &Model::Update(std::string_view name, std::string_view text) {
    auto &field = state_->fields[std::string(name)];
    const auto inspected = inspect_feedback_text(text, true, false);
    if (!inspected.valid || text.size() > MaximumTextBytes ||
        static_cast<std::size_t>(inspected.characters) > MaximumDraftCharacters) {
        field = {};
        state_->diagnostic = "Spelling text exceeds the supported report length.";
        return field.issues;
    }
    if (field.text != text) {
        std::size_t begin = 0;
        while (begin < field.text.size() && begin < text.size() && field.text[begin] == text[begin])
            ++begin;
        auto old_end = field.text.size(), new_end = text.size();
        while (old_end > begin && new_end > begin && field.text[old_end - 1] == text[new_end - 1]) {
            --old_end;
            --new_end;
        }
        std::vector<Issue> retained;
        for (auto issue : field.ignored) {
            if (issue.end <= begin) {
            } else if (issue.begin >= old_end) {
                issue.begin = issue.begin - old_end + new_end;
                issue.end = issue.end - old_end + new_end;
            } else
                continue;
            if (issue.begin <= issue.end && issue.end <= text.size() &&
                text.substr(issue.begin, issue.end - issue.begin) == issue.word)
                retained.push_back(std::move(issue));
        }
        field.ignored = std::move(retained);
        field.text = text;
    }
    state_->Check(field);
    return field.issues;
}
const std::vector<Issue> &Model::Issues(std::string_view field) const {
    static const std::vector<Issue> empty;
    const auto found = state_->fields.find(std::string(field));
    return found == state_->fields.end() ? empty : found->second.issues;
}
bool Model::IgnoreOnce(std::string_view name, const Issue &issue) {
    const auto found = state_->fields.find(std::string(name));
    if (found == state_->fields.end())
        return false;
    auto &field = found->second;
    const auto hit = std::find(field.issues.begin(), field.issues.end(), issue);
    if (hit == field.issues.end())
        return false;
    field.ignored.push_back(issue);
    field.issues.erase(hit);
    return true;
}
void Model::SetVocabulary(std::span<const std::string> terms) {
    state_->vocabulary.clear();
    for (const auto &term : terms)
        for (const auto &token : Tokens(term)) {
            if (state_->vocabulary.size() >= 30'000) {
                state_->diagnostic = "Spelling vocabulary limit reached.";
                break;
            }
            const auto key = Key(token.issue.word);
            state_->vocabulary.insert(key);
            state_->vocabulary.insert(key + "'s");
        }
    state_->Recheck();
}
bool Model::AddWord(std::string_view word, std::string *error) {
    const auto fail = [&](std::string message) {
        state_->diagnostic = std::move(message);
        if (error)
            *error = state_->diagnostic;
        return false;
    };
    if (!PersonalWord(word))
        return fail("Choose one word of at most 64 characters to add to the dictionary.");
    state_->LoadCustom();
    const auto key = Key(word);
    if (!state_->custom.contains(key) && state_->custom.size() >= MaximumPersonalWords)
        return fail("The personal dictionary is full.");
    state_->custom.insert(key);
    state_->Recheck();
    if (!state_->custom_writable)
        return fail("The word is accepted for this session. The existing personal dictionary could not be read "
                    "and was preserved.");
    std::vector<std::string> sorted(state_->custom.begin(), state_->custom.end());
    std::sort(sorted.begin(), sorted.end());
    std::string text;
    for (const auto &value : sorted) {
        text += value;
        text += '\n';
    }
    std::string diagnostic;
    try {
        if (!PublishPersonal(state_->custom_path, text, diagnostic))
            return fail(std::move(diagnostic));
    } catch (const std::exception &exception) {
        return fail("The word is accepted for this session. Personal dictionary could not be saved: " +
                    std::string(exception.what()));
    }
    if (error)
        error->clear();
    return true;
}
std::vector<std::string> Model::Suggestions(std::string_view word) {
    const auto tokens = Tokens(word);
    if (tokens.size() != 1 || !tokens[0].english || tokens[0].issue.begin || tokens[0].issue.end != word.size() ||
        word.size() > MaximumSuggestedWordBytes || !state_->Load() || !state_->suggestions_ready ||
        state_->Known(word))
        return {};
    const auto key = Key(word);
    if (!state_->bucketed) {
        for (const auto &value : state_->words)
            if (value.size() < state_->buckets.size() && !state_->no_suggest.contains(value))
                state_->buckets[value.size()].push_back(value);
        state_->bucketed = true;
    }
    struct Candidate {
        std::string word;
        int distance;
        std::size_t length_difference;
    };
    std::vector<Candidate> candidates;
    const auto add = [&](const std::string &value) {
        if (state_->no_suggest.contains(Key(value)))
            return;
        const int distance = Distance(key, value);
        if (distance <= 2)
            candidates.push_back(
                {value, distance,
                 value.size() > key.size() ? value.size() - key.size() : key.size() - value.size()});
    };
    const auto low = key.size() > 2 ? key.size() - 2 : 0;
    for (auto length = low; length <= key.size() + 2 && length < state_->buckets.size(); ++length)
        for (const auto &value : state_->buckets[length])
            add(value);
    for (const auto &value : state_->custom)
        add(value);
    for (const auto &value : state_->vocabulary)
        add(value);
    std::sort(candidates.begin(), candidates.end(), [](const auto &a, const auto &b) {
        if (a.distance != b.distance)
            return a.distance < b.distance;
        if (a.length_difference != b.length_difference)
            return a.length_difference < b.length_difference;
        return a.word < b.word;
    });
    std::vector<std::string> result;
    const auto append = [&](std::string value) {
        value = MatchCase(word, std::move(value));
        if (result.size() < 5 && std::find(result.begin(), result.end(), value) == result.end())
            result.push_back(std::move(value));
    };
    for (const auto &preferred : Preferred)
        if (preferred.first == key)
            append(std::string(preferred.second));
    for (const auto term : GameTerms)
        if (Distance(key, Key(term)) <= 2)
            append(std::string(term));
    for (const auto &candidate : candidates) {
        append(candidate.word);
        if (result.size() == 5)
            break;
    }
    return result;
}
void Model::Reset() {
    state_->fields.clear();
}
const std::string &Model::Diagnostic() const {
    return state_->diagnostic;
}

} // namespace curved::spelling
