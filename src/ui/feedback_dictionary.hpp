// Adapted from the Mandelrift V2 feedback interface and offline spelling editor.
#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace curved::spelling {

// UTF-8 byte offsets into the unmodified field text, never Rml codepoint offsets.
struct Issue {
    std::string word;
    std::size_t begin = 0, end = 0;
    bool operator==(const Issue &) const = default;
};

// Pure spelling/edit model. The initial lexicon and personal dictionary load
// lazily on the first nonempty text query, never when opening an empty report.
class Model final {
  public:
    explicit Model(std::filesystem::path dictionary_directory = {},
                   std::filesystem::path custom_dictionary_file = {});
    ~Model();
    Model(const Model &) = delete;
    Model &operator=(const Model &) = delete;

    const std::vector<Issue> &Update(std::string_view field, std::string_view text);
    const std::vector<Issue> &Issues(std::string_view field) const;
    std::vector<std::string> Suggestions(std::string_view word);
    bool IgnoreOnce(std::string_view field, const Issue &issue);
    // The word is accepted for this session even if persistence fails. False
    // returns that useful limitation through error; existing files are retained.
    bool AddWord(std::string_view word, std::string *error = nullptr);
    void SetVocabulary(std::span<const std::string> terms);
    void Reset(); // Clears report fields/occurrence ignores, retains vocabulary.
    const std::string &Diagnostic() const;

  private:
    class State;
    std::unique_ptr<State> state_;
};

} // namespace curved::spelling
