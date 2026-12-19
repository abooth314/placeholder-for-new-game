// Adapted from the Mandelrift V2 feedback interface and offline spelling editor.
#include "ui/feedback_spelling.hpp"
#include "ui/feedback_dictionary.hpp"
#include <functional>

#include <RmlUi/Core.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Elements/ElementFormControlTextArea.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace curved {
namespace {

constexpr std::size_t HistoryLimit = 96, VisibleMarkLimit = 256;

struct Mark {
    spelling::Issue issue;
    Rml::Rectanglef bounds;
    float baseline = 0;
    bool operator==(const Mark &) const = default;
};

class Underlines final : public Rml::Element {
  public:
    explicit Underlines(const Rml::String &tag) : Rml::Element(tag) {}
    void SetPrepare(std::function<void()> prepare) {
        prepare_ = std::move(prepare);
    }
    void SetMarks(std::vector<Mark> next, Rml::Element *owner) {
        field_ = owner;
        const auto color = GetComputedValues().color().ToPremultiplied();
        const float density = Rml::ElementUtilities::GetDensityIndependentPixelRatio(this);
        if (marks_ == next && color_ == color && density_ == density)
            return;
        marks_ = std::move(next);
        color_ = color;
        density_ = density;
        SetAttribute("data-visible-marks", std::to_string(marks_.size()));
        Rml::Mesh mesh;
        std::size_t segments = 0;
        for (const auto &mark : marks_) {
            const float begin = mark.bounds.Left(), end = mark.bounds.Right();
            const float step = std::max(1.f, 2.f * density), amplitude = std::max(.6f, density),
                        half_width = std::max(.45f, .55f * density);
            int index = 0;
            for (float x = begin; x < end && segments < 4096; x += step, ++index, ++segments) {
                const Rml::Vector2f first{x, mark.baseline + (index % 2 ? amplitude : -amplitude)};
                const Rml::Vector2f last{std::min(end, x + step),
                                         mark.baseline + (index % 2 ? -amplitude : amplitude)};
                const auto delta = last - first;
                const float length = std::sqrt(delta.x * delta.x + delta.y * delta.y);
                const Rml::Vector2f normal{-delta.y * half_width / length, delta.x * half_width / length};
                const int offset = int(mesh.vertices.size());
                for (const auto &position : {first + normal, last + normal, last - normal, first - normal})
                    mesh.vertices.push_back({position, color, {0, 0}});
                for (int vertex : {0, 1, 2, 0, 2, 3})
                    mesh.indices.push_back(offset + vertex);
            }
        }
        geometry_ = GetRenderManager()->MakeGeometry(std::move(mesh));
    }
    const std::vector<Mark> &Marks() const {
        return marks_;
    }

  protected:
    void OnRender() override {
        // The native widget may finish formatting inside its own OnRender.
        // As its last child, annotations now read those final line fragments.
        if (prepare_)
            prepare_();
        if (!field_ || marks_.empty())
            return;
        auto *manager = GetRenderManager();
        const auto previous = manager->GetState();
        Rml::ElementUtilities::SetClippingRegion(field_, true);
        geometry_.Render({0, 0});
        manager->SetState(previous);
    }

  private:
    Rml::Element *field_ = nullptr;
    std::vector<Mark> marks_;
    Rml::Geometry geometry_;
    std::function<void()> prepare_;
    Rml::ColourbPremultiplied color_{};
    float density_ = -1;
};

void RegisterUnderlines() {
    static Rml::ElementInstancerGeneric<Underlines> instancer;
    Rml::Factory::RegisterElementInstancer("feedback-spelling-marks", &instancer);
}

struct EditState {
    std::string text;
    int begin = 0, end = 0;
    float left = 0, top = 0;
};

struct MarkKey {
    std::uint64_t revision = 0;
    Rml::Vector2f position, dimensions;
    Rml::FontFaceHandle font = 0;
    int font_version = 0, begin = 0, end = 0;
    float scroll_left = 0, scroll_top = 0, density = 1;
    Rml::Colourb color{};
    std::optional<std::size_t> editing_caret;
    bool visible = false;
    bool operator==(const MarkKey &) const = default;
};

struct Field {
    const char *name = nullptr;
    Rml::Element *element = nullptr;
    Rml::ElementFormControlInput *input = nullptr;
    Rml::ElementFormControlTextArea *textarea = nullptr;
    Underlines *underlines = nullptr;
    std::vector<EditState> history;
    std::size_t history_index = 0;
    std::string text;
    std::uint64_t revision = 0;
    std::optional<MarkKey> mark_key;
    EditState Capture() const {
        EditState state;
        state.text = input ? input->GetValue() : textarea->GetValue();
        if (input)
            input->GetSelection(&state.begin, &state.end, nullptr);
        else
            textarea->GetSelection(&state.begin, &state.end, nullptr);
        state.left = element->GetScrollLeft();
        state.top = element->GetScrollTop();
        return state;
    }
    void Selection(int begin, int end) const {
        if (input)
            input->SetSelectionRange(begin, end);
        else
            textarea->SetSelectionRange(begin, end);
    }
    void Restore(const EditState &state) const {
        if (input)
            input->SetValue(state.text);
        else
            textarea->SetValue(state.text);
        element->Focus();
        Selection(state.begin, state.end);
        element->SetScrollLeft(state.left);
        element->SetScrollTop(state.top);
    }
    void CaptureLocation() {
        if (history.empty())
            return;
        auto &state = history[history_index];
        if (input)
            input->GetSelection(&state.begin, &state.end, nullptr);
        else
            textarea->GetSelection(&state.begin, &state.end, nullptr);
        state.left = element->GetScrollLeft();
        state.top = element->GetScrollTop();
    }
    MarkKey LayoutKey(bool active, bool focused, bool virtualEditing) const {
        MarkKey key;
        key.revision = revision;
        key.position = element->GetAbsoluteOffset();
        key.dimensions = {element->GetClientWidth(), element->GetClientHeight()};
        key.font = element->GetFontFaceHandle();
        key.font_version = key.font ? Rml::GetFontEngineInterface()->GetVersion(key.font) : 0;
        if (input)
            input->GetSelection(&key.begin, &key.end, nullptr);
        else
            textarea->GetSelection(&key.begin, &key.end, nullptr);
        // Rml clears a blurred text widget's native selection. The controller
        // editor retains its real range in the same report-local edit history.
        if (virtualEditing && !history.empty()) {
            key.begin = history[history_index].begin;
            key.end = history[history_index].end;
        }
        if (focused && key.begin == key.end && key.end >= 0)
            key.editing_caret =
                std::size_t(std::max(0, Rml::StringUtilities::ConvertCharacterOffsetToByteOffset(text, key.end)));
        key.scroll_left = element->GetScrollLeft();
        key.scroll_top = element->GetScrollTop();
        key.density = Rml::ElementUtilities::GetDensityIndependentPixelRatio(element);
        key.color = underlines->GetComputedValues().color();
        key.visible = active && element->IsVisible(true);
        return key;
    }
};

struct TextFragment {
    Rml::ElementText *element = nullptr;
    const Rml::ElementText::Line *line = nullptr;
    Rml::Vector2f baseline;
};

std::vector<Mark> MarksFor(Field &field, const std::vector<spelling::Issue> &issues,
                           std::optional<std::size_t> editing_caret) {
    if (issues.empty() || !field.element->IsVisible(true))
        return {};
    const auto &value = field.text;
    std::vector<TextFragment> fragments;
    for (int i = 0; i < field.element->GetNumChildren(true); ++i) {
        auto *text = rmlui_dynamic_cast<Rml::ElementText *>(field.element->GetChild(i));
        if (!text)
            continue;
        for (const auto &line : text->GetLines())
            if (!line.text.empty())
                fragments.push_back({text, &line, text->GetAbsoluteOffset() + line.position});
    }
    // Native selection splits a line across selected and ordinary text nodes.
    // Merge their actual screen order, rather than implementing another wrap.
    std::stable_sort(fragments.begin(), fragments.end(), [](const auto &a, const auto &b) {
        return std::abs(a.baseline.y - b.baseline.y) > .5f ? a.baseline.y < b.baseline.y
                                                           : a.baseline.x < b.baseline.x;
    });
    Rml::Rectanglef clip;
    if (!Rml::ElementUtilities::GetBoundingBox(clip, field.element, Rml::BoxArea::Padding))
        return {};
    const auto font = field.element->GetFontFaceHandle();
    if (!font)
        return {};
    const auto &metrics = Rml::GetFontEngineInterface()->GetFontMetrics(font);
    const float density = Rml::ElementUtilities::GetDensityIndependentPixelRatio(field.element);
    std::vector<Mark> result;
    std::size_t consumed = 0;
    for (const auto &fragment : fragments) {
        const auto &text = fragment.line->text;
        const auto begin = value.compare(consumed, text.size(), text) == 0 ? consumed : value.find(text, consumed);
        if (begin == std::string::npos)
            continue;
        consumed = begin + text.size();
        if (fragment.baseline.y + metrics.descent < clip.Top() ||
            fragment.baseline.y - metrics.ascent > clip.Bottom())
            continue;
        for (const auto &issue : issues) {
            // A word under active editing is not committed until the caret
            // leaves it or a separator is typed. Keep other words visible.
            if (editing_caret && issue.begin < *editing_caret && *editing_caret <= issue.end)
                continue;
            if (issue.end <= begin)
                continue;
            if (issue.begin >= consumed)
                break;
            const auto first = std::max(issue.begin, begin) - begin;
            const auto last = std::min(issue.end, consumed) - begin;
            const float left =
                fragment.baseline.x + float(Rml::ElementUtilities::GetStringWidth(
                                          fragment.element, Rml::StringView(text.data(), text.data() + first)));
            const float right =
                fragment.baseline.x + float(Rml::ElementUtilities::GetStringWidth(
                                          fragment.element, Rml::StringView(text.data(), text.data() + last)));
            if (right <= clip.Left() || left >= clip.Right() || right <= left)
                continue;
            const auto bounds = Rml::Rectanglef::FromPositionSize(
                {std::max(left, clip.Left()), fragment.baseline.y - metrics.ascent},
                {std::min(right, clip.Right()) - std::max(left, clip.Left()), metrics.ascent + metrics.descent});
            result.push_back(
                {issue, bounds, fragment.baseline.y + std::max(2.f * density, metrics.underline_position)});
            if (result.size() >= VisibleMarkLimit)
                return result;
        }
    }
    return result;
}

} // namespace

struct FeedbackSpelling::Impl final : Rml::EventListener {
    Rml::Context &context;
    Rml::ElementDocument &document;
    spelling::Model model;

    std::array<Field, 2> fields;
    Rml::Element *menu = nullptr;
    Rml::Element *virtual_editor = nullptr;
    std::array<Rml::Element *, 8> menu_buttons{};
    std::vector<Rml::Element *> choices;
    std::vector<std::string> replacements;
    std::optional<std::size_t> menu_field;
    spelling::Issue menu_issue;
    EditState menu_saved;
    bool active = false, restoring = false, suppress_right_up = false;
    double notice_remaining = 0;

    Impl(Rml::Context &owner, Rml::ElementDocument &document_owner, const std::filesystem::path &assets,
         const std::filesystem::path &personal_dictionary,const std::array<std::string,2> &identities)
        : context(owner), document(document_owner), model(assets / "ui/feedback-dictionary", personal_dictionary) {
        RegisterUnderlines();
        fields[0].name = "title";
        fields[0].element = document.GetElementById(identities[0]);
        fields[1].name = "description";
        fields[1].element = document.GetElementById(identities[1]);
        fields[0].input = rmlui_dynamic_cast<Rml::ElementFormControlInput *>(fields[0].element);
        fields[1].textarea = rmlui_dynamic_cast<Rml::ElementFormControlTextArea *>(fields[1].element);
        if (!fields[0].input || !fields[1].textarea)
            throw std::runtime_error("Feedback spelling fields are invalid");
        for (auto &field : fields) {
            auto marks = document.CreateElement("feedback-spelling-marks");
            field.underlines = static_cast<Underlines *>(marks.get());
            marks->SetId(field.input ? "feedbackSpellingMarksTitle" : "feedbackSpellingMarksDescription");
            marks->SetClass("feedback-spelling-marks", true);
            marks->SetProperty("position", "absolute");
            marks->SetProperty("left", "0px");
            marks->SetProperty("top", "0px");
            marks->SetProperty("width", "100%");
            marks->SetProperty("height", "100%");
            marks->SetProperty("pointer-events", "none");
            field.element->AppendChild(std::move(marks), false);
            auto *current = &field;
            field.underlines->SetPrepare([this, current] { RefreshMark(*current); });
        }
        auto popup = document.CreateElement("div");
        popup->SetId("feedbackSpellingMenu");
        popup->SetClass("feedback-spelling-menu", true);
        popup->SetProperty("display", "none");
        std::string markup = "<div id=\"feedbackSpellingWord\" class=\"feedback-spelling-word\"></div>";
        for (int i = 0; i < 8; ++i)
            markup += "<button id=\"feedback-spelling-" + std::to_string(i) +
                      "\" class=\"feedback-spelling-choice\"></button>";
        markup += "<div id=\"feedbackSpellingStatus\" class=\"feedback-spelling-status\"></div>";
        popup->SetInnerRML(markup);
        menu = popup.get();
        document.AppendChild(std::move(popup));
        auto notice = document.CreateElement("div");
        notice->SetId("feedbackSpellingNotice");
        notice->SetClass("feedback-spelling-notice", true);
        notice->SetProperty("display", "none");
        document.AppendChild(std::move(notice));
        for (std::size_t i = 0; i < menu_buttons.size(); ++i)
            menu_buttons[i] = document.GetElementById("feedback-spelling-" + std::to_string(i));
        document.AddEventListener(Rml::EventId::Change, this);
        document.AddEventListener(Rml::EventId::Click, this);
        document.AddEventListener(Rml::EventId::Focus, this, true);
    }

    ~Impl() override {
        document.RemoveEventListener(Rml::EventId::Change, this);
        document.RemoveEventListener(Rml::EventId::Click, this);
        document.RemoveEventListener(Rml::EventId::Focus, this, true);
        for (auto &field : fields)
            field.element->RemoveChild(field.underlines);
        document.RemoveChild(menu);
        document.RemoveChild(document.GetElementById("feedbackSpellingNotice"));
    }

    std::optional<std::size_t> FocusedField() const {
        for (std::size_t i = 0; i < fields.size(); ++i)
            if (fields[i].element == context.GetFocusElement())
                return i;
        return {};
    }
    void Capture(Field &field) {
        if (restoring || !active)
            return;
        auto next = field.Capture();
        if (field.history.empty()) {
            field.history.push_back(std::move(next));
            field.history_index = 0;
            return;
        }
        if (field.history[field.history_index].text == next.text) {
            field.history[field.history_index] = std::move(next);
            return;
        }
        field.history.resize(field.history_index + 1);
        field.history.push_back(std::move(next));
        if (field.history.size() > HistoryLimit)
            field.history.erase(field.history.begin());
        field.history_index = field.history.size() - 1;
    }
    void CloseMenu(bool restore = true) {
        if (!menu_field)
            return;
        const auto field_index = *menu_field;
        menu_field.reset();
        menu->SetProperty("display", "none");
        choices.clear();
        for (auto *button : menu_buttons)
            button->SetClass("selected", false);
        if (restore && active) {
            auto &field = fields[field_index];
            field.element->Focus();
            field.Selection(menu_saved.begin, menu_saved.end);
            field.element->SetScrollLeft(menu_saved.left);
            field.element->SetScrollTop(menu_saved.top);
        }
    }
    void RefreshMark(Field &field) {
        auto key =
            field.LayoutKey(active, context.GetFocusElement() == field.element || virtual_editor == field.element,
                            virtual_editor == field.element);
        if (field.mark_key && *field.mark_key == key)
            return;
        field.mark_key = key;
        field.underlines->SetMarks(key.visible ? MarksFor(field, model.Issues(field.name), key.editing_caret)
                                               : std::vector<Mark>{},
                                   field.element);
    }
    void RefreshMarks() {
        // The native widget formats its own lines while rendering. Read their
        // final geometry from our last-child render hook, never a stale layout.
        for (auto &field : fields) {
            field.mark_key.reset();
            if (!active)
                field.underlines->SetMarks({}, field.element);
        }
    }
    void RefreshField(Field &field, bool force = false) {
        auto value = field.input ? field.input->GetValue() : field.textarea->GetValue();
        const bool changed = field.text != value;
        if (!force && !changed)
            return;
        field.text = std::move(value);
        ++field.revision;
        model.Update(field.name, field.text);
        field.underlines->SetAttribute("data-issue-count", std::to_string(model.Issues(field.name).size()));
        // Retain existing waves until their replacement is ready in OnRender.
        // Clearing the complete overlay on every key caused the visible flash.
        field.mark_key.reset();
    }

    void OpenMenu(std::size_t field_index, const spelling::Issue &issue, float x, float y) {
        CloseMenu();
        auto &field = fields[field_index];
        if (field.element->HasAttribute("disabled"))
            return;
        Capture(field);
        menu_saved = field.Capture();
        menu_field = field_index;
        menu_issue = issue;
        replacements = model.Suggestions(issue.word);
        if (replacements.size() > 5)
            replacements.resize(5);
        document.GetElementById("feedbackSpellingWord")
            ->SetInnerRML(Rml::StringUtilities::EncodeRml("Spelling: " + issue.word));
        document.GetElementById("feedbackSpellingStatus")
            ->SetInnerRML(Rml::StringUtilities::EncodeRml(model.Diagnostic()));
        choices.clear();
        for (std::size_t i = 0; i < menu_buttons.size(); ++i) {
            auto *button = menu_buttons[i];
            const bool suggestion = i < 5;
            const bool visible = !suggestion || i < replacements.size() || (i == 0 && replacements.empty());
            const bool enabled = !suggestion || i < replacements.size();
            const auto label = suggestion ? (i < replacements.size() ? replacements[i] : "No suggestions")
                               : i == 5   ? "Ignore Once"
                               : i == 6   ? "Add to Dictionary"
                                          : "Cancel";
            button->SetInnerRML(Rml::StringUtilities::EncodeRml(label));
            button->SetProperty("display", visible ? "block" : "none");
            if (enabled)
                button->RemoveAttribute("disabled");
            else
                button->SetAttribute("disabled", true);
            button->SetPseudoClass("disabled", !enabled);
            if (visible && enabled)
                choices.push_back(button);
        }
        menu->SetProperty("display", "block");
        const auto document_position = document.GetAbsoluteOffset();
        const float density = Rml::ElementUtilities::GetDensityIndependentPixelRatio(&document);
        context.Update();
        const float menu_width = menu->GetBox().GetSize(Rml::BoxArea::Border).x;
        const float menu_height = menu->GetBox().GetSize(Rml::BoxArea::Border).y;
        menu->SetProperty("left",
                          std::to_string(std::clamp(
                              x - document_position.x, 8.f * density,
                              std::max(8.f * density, document.GetClientWidth() - menu_width - 8.f * density))) +
                              "px");
        menu->SetProperty("top",
                          std::to_string(std::clamp(
                              y - document_position.y, 8.f * density,
                              std::max(8.f * density, document.GetClientHeight() - menu_height - 8.f * density))) +
                              "px");
        context.Update();
        if (!choices.empty())
            choices.front()->Focus();
    }

    bool Move(int direction) {
        if (!menu_field)
            return false;
        const auto current = std::find(choices.begin(), choices.end(), context.GetFocusElement());
        if (choices.empty())
            return true;
        const auto index = current == choices.end() ? 0 : int(current - choices.begin());
        choices[static_cast<std::size_t>((index + direction + int(choices.size())) % int(choices.size()))]
            ->Focus();
        return true;
    }
    void Choose(Rml::Element *button) {
        if (!menu_field)
            return;
        const auto found = std::find(menu_buttons.begin(), menu_buttons.end(), button);
        if (found == menu_buttons.end() || button->HasAttribute("disabled"))
            return;
        const auto action = static_cast<std::size_t>(found - menu_buttons.begin());
        const auto field_index = *menu_field;
        const auto issue = menu_issue;
        auto &field = fields[field_index];
        if (action < replacements.size()) {
            const auto value = field.input ? field.input->GetValue() : field.textarea->GetValue();
            if (issue.begin > issue.end || issue.end > value.size() ||
                value.substr(issue.begin, issue.end - issue.begin) != issue.word) {
                CloseMenu();
                return;
            }
            const int limit = field.element->GetAttribute<int>("maxlength", field.input ? 120 : 12000);
            const auto result_length = Rml::StringUtilities::LengthUTF8(value) -
                                       Rml::StringUtilities::LengthUTF8(issue.word) +
                                       Rml::StringUtilities::LengthUTF8(replacements[action]);
            if (limit >= 0 && result_length > static_cast<std::size_t>(limit)) {
                CloseMenu();
                auto *status = document.GetElementById("feedbackSpellingNotice");
                const auto message = std::string("SHORTEN THE ") + (field.input ? "SUMMARY" : "DETAILS") +
                                     " BEFORE USING THIS CORRECTION (" + std::to_string(limit) +
                                     " CHARACTER LIMIT).";
                status->SetInnerRML(Rml::StringUtilities::EncodeRml(message));
                status->SetProperty("display", "block");
                notice_remaining = 5.;
                return;
            }
        }
        // Restore the pre-menu range before capturing history. Native Blur
        // clears selection while a menu button owns focus.
        CloseMenu();
        if (action < replacements.size()) {
            auto state = field.Capture();
            if (issue.end > state.text.size() ||
                state.text.substr(issue.begin, issue.end - issue.begin) != issue.word)
                return;
            field.element->Focus();
            Capture(field);
            field.Selection(Rml::StringUtilities::ConvertByteOffsetToCharacterOffset(state.text, int(issue.begin)),
                            Rml::StringUtilities::ConvertByteOffsetToCharacterOffset(state.text, int(issue.end)));
            context.ProcessTextInput(replacements[action]);
            field.element->SetScrollLeft(state.left);
            field.element->SetScrollTop(state.top);
            Capture(field);
            RefreshField(field);
        } else if (action == 5) {
            model.IgnoreOnce(field.name, issue);
            RefreshField(field, true);
        } else if (action == 6) {
            std::string message;
            const bool added = model.AddWord(issue.word, &message);
            for (auto &item : fields)
                RefreshField(item, true);
            auto *status = document.GetElementById("feedbackSpellingNotice");
            if (!added) {
                status->SetInnerRML(Rml::StringUtilities::EncodeRml(
                    message.empty() ? "THE WORD COULD NOT BE ADDED TO THE DICTIONARY." : message));
                status->SetProperty("display", "block");
                notice_remaining = 5.;
            } else {
                status->SetProperty("display", "none");
                notice_remaining = 0;
            }
        }
        RefreshMarks();
    }

    bool Undo(bool redo) {
        const auto index = FocusedField();
        if (!index)
            return false;
        auto &field = fields[*index];
        Capture(field);
        if ((redo && field.history_index + 1 >= field.history.size()) || (!redo && field.history_index == 0))
            return true;
        field.history_index = redo ? field.history_index + 1 : field.history_index - 1;
        restoring = true;
        field.Restore(field.history[field.history_index]);
        restoring = false;
        RefreshField(field);
        RefreshMarks();
        return true;
    }

    void ProcessEvent(Rml::Event &event) override {
        if (!active)
            return;
        auto *target = event.GetTargetElement();
        for (auto &field : fields)
            if (target == field.element && event.GetId() == Rml::EventId::Change) {
                if (!restoring) {
                    CloseMenu(false);
                    Capture(field);
                }
                RefreshField(field);
                return;
            }
        if (!menu_field || !target)
            return;
        while (target && target != menu && target->GetTagName() != "button")
            target = target->GetParentNode();
        if (!target || target == menu || !menu->Contains(target))
            return;
        if (event.GetId() == Rml::EventId::Focus && event.GetTargetElement() == target) {
            for (auto *button : menu_buttons)
                button->SetClass("selected", button == target);
        }
        if (event.GetId() == Rml::EventId::Click)
            Choose(target);
    }
};

FeedbackSpelling::FeedbackSpelling(Rml::Context &context, Rml::ElementDocument &document,
                                   const std::filesystem::path &assets,
                                   const std::filesystem::path &personal_dictionary,std::array<std::string,2> fields)
    : impl_(std::make_unique<Impl>(context, document, assets, personal_dictionary,fields)) {}
FeedbackSpelling::~FeedbackSpelling() = default;
void FeedbackSpelling::BeginReport() {
    auto &s = *impl_;
    s.CloseMenu(false);
    s.model.Reset();
    s.active = true;
    for (auto &field : s.fields) {
        field.history.clear();
        field.history_index = 0;
        s.Capture(field);
        s.RefreshField(field, true);
    }
    s.RefreshMarks();
}
void FeedbackSpelling::Close() {
    auto &s = *impl_;
    s.CloseMenu(false);
    s.active = false;
    s.model.Reset();
    s.suppress_right_up = false;
    s.notice_remaining = 0;
    s.virtual_editor = nullptr;
    s.document.GetElementById("feedbackSpellingNotice")->SetProperty("display", "none");
    for (auto &field : s.fields) {
        field.history.clear();
        field.history_index = 0;
    }
    s.RefreshMarks();
}
void FeedbackSpelling::Update(double elapsed) {
    auto &s = *impl_;
    if (!s.active)
        return;
    if (s.notice_remaining > 0) {
        s.notice_remaining -= std::isfinite(elapsed) ? std::max(0., elapsed) : 0.;
        if (s.notice_remaining <= 0)
            s.document.GetElementById("feedbackSpellingNotice")->SetProperty("display", "none");
    }
    for (auto &field : s.fields) {
        if (!s.menu_field && s.context.GetFocusElement() == field.element)
            field.CaptureLocation();
    }
}

void FeedbackSpelling::SetVocabulary(std::span<const std::string> terms) {
    impl_->model.SetVocabulary(terms);
    if (impl_->active)
        for (auto &field : impl_->fields)
            impl_->RefreshField(field, true);
}
void FeedbackSpelling::BeforeEdit() {
    auto &s = *impl_;
    if (!s.active)
        return;
    s.CloseMenu();
    for (auto &field : s.fields)
        s.Capture(field);
}
void FeedbackSpelling::AfterEdit() {
    auto &s = *impl_;
    if (!s.active)
        return;
    for (auto &field : s.fields) {
        s.Capture(field);
        s.RefreshField(field);
    }
}
void FeedbackSpelling::SetVirtualEditor(const std::string &field_id) {
    auto &s = *impl_;
    s.virtual_editor = nullptr;
    for (auto &field : s.fields)
        if (field.element->GetId() == field_id) {
            s.Capture(field);
            s.virtual_editor = field.element;
            break;
        }
    s.RefreshMarks();
}
bool FeedbackSpelling::HandleKey(Rml::Input::KeyIdentifier key, bool down, int modifiers, bool repeat) {
    using namespace Rml::Input;
    auto &s = *impl_;
    if (!s.active || !down)
        return false;
    if (s.menu_field) {
        if (key == KI_ESCAPE) {
            if (!repeat) {
                s.CloseMenu();
            }
            return true;
        }
        if (key == KI_UP || key == KI_LEFT || (key == KI_TAB && (modifiers & KM_SHIFT)))
            return s.Move(-1);
        if (key == KI_DOWN || key == KI_RIGHT || key == KI_TAB)
            return s.Move(1);
        if (key == KI_RETURN || key == KI_NUMPADENTER || key == KI_SPACE) {
            if (!repeat)
                Activate();
            return true;
        }
        s.CloseMenu();
    }
    if ((modifiers & (KM_CTRL | KM_META)) && !(modifiers & KM_ALT)) {
        if (key == KI_Z)
            return s.Undo((modifiers & KM_SHIFT) != 0);
        if (key == KI_Y)
            return s.Undo(true);
    }
    if (key != KI_APPS && !(key == KI_F10 && (modifiers & KM_SHIFT)))
        return false;
    const auto field_index = s.FocusedField();
    if (!field_index)
        return false;
    auto &field = s.fields[*field_index];
    s.RefreshField(field);
    s.RefreshMarks();
    const auto state = field.Capture();
    const auto offset = static_cast<std::size_t>(
        Rml::StringUtilities::ConvertCharacterOffsetToByteOffset(state.text, state.begin));
    const auto &issues = s.model.Issues(field.name);
    const auto found = std::find_if(issues.begin(), issues.end(), [&](const auto &issue) {
        return offset >= issue.begin && offset <= issue.end;
    });
    if (found == issues.end())
        return false;
    const auto &marks = field.underlines->Marks();
    const auto mark =
        std::find_if(marks.begin(), marks.end(), [&](const auto &item) { return item.issue == *found; });
    const auto position = mark != marks.end() ? mark->bounds.BottomLeft() : field.element->GetAbsoluteOffset();
    s.OpenMenu(*field_index, *found, position.x, position.y);
    return true;
}
bool FeedbackSpelling::PointerButton(int button, bool down, int x, int y) {
    auto &s = *impl_;
    if (!s.active)
        return false;
    if (button == 1 && !down && s.suppress_right_up) {
        s.suppress_right_up = false;
        return true;
    }
    if (s.menu_field && down && button != 1 &&
        (!s.context.GetHoverElement() || !s.menu->Contains(s.context.GetHoverElement()))) {
        s.CloseMenu();
        return true;
    }
    if (button != 1 || !down)
        return false;
    s.CloseMenu();
    for (std::size_t i = 0; i < s.fields.size(); ++i) {
        auto &field = s.fields[i];
        if (field.element->HasAttribute("disabled"))
            continue;
        s.RefreshField(field);
        s.RefreshMarks();
        // Suggestions remain clickable even while an unfinished word's wave is hidden.
        for (const auto &mark : MarksFor(field, s.model.Issues(field.name), std::nullopt))
            if (mark.bounds.Contains({float(x), float(y)})) {
                s.OpenMenu(i, mark.issue, float(x), float(y));
                s.suppress_right_up = true;
                return true;
            }
    }
    return false;
}
bool FeedbackSpelling::Move(int direction) {
    return impl_->Move(direction);
}
bool FeedbackSpelling::Activate() {
    if (!impl_->menu_field)
        return false;
    impl_->Choose(impl_->context.GetFocusElement());
    return true;
}
bool FeedbackSpelling::Back() {
    if (!impl_->menu_field)
        return false;
    impl_->CloseMenu();
    return true;
}

} // namespace curved
