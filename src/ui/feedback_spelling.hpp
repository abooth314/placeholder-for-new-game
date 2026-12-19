// Adapted from the Mandelrift V2 feedback interface and offline spelling editor.
#pragma once

#include <RmlUi/Core/Input.h>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <array>

namespace Rml {
class Context;
class ElementDocument;
} // namespace Rml

namespace curved {

// Annotations and editing affordances for the two existing native form fields.
// Text remains in RmlUi's editor; rendered line fragments supply mark geometry.
class FeedbackSpelling final {
  public:
    FeedbackSpelling(Rml::Context &context, Rml::ElementDocument &document, const std::filesystem::path &assets,
                     const std::filesystem::path &personal_dictionary,
                     std::array<std::string,2> fields={"feedbackTitle","feedbackDescription"});
    ~FeedbackSpelling();
    FeedbackSpelling(const FeedbackSpelling &) = delete;
    FeedbackSpelling &operator=(const FeedbackSpelling &) = delete;
    void BeginReport();
    void Close();
    void Update(double elapsed);
    void SetVocabulary(std::span<const std::string> terms);

    // Call around native edits, including the report's on-screen keyboard, to
    // retain caret/selection/scroll in the bounded report-local undo history.
    void BeforeEdit();
    void AfterEdit();
    void SetVirtualEditor(const std::string &field_id);
    bool HandleKey(Rml::Input::KeyIdentifier key, bool down, int modifiers, bool repeat = false);
    bool PointerButton(int button, bool down, int context_x, int context_y);
    bool Move(int direction);
    bool Activate();
    bool Back();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace curved
