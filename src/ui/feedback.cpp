#include "ui/feedback.hpp"
#include "ui/rml_host.hpp"
#include "ui/interface/package.hpp"
#include "ui/interface/policy.hpp"
#include "app/feedback_report.hpp"
#include "app/window_thread.hpp"
#include "core/path.hpp"
#include "ui/feedback_spelling.hpp"
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#include <RmlUi/Core.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Elements/ElementFormControlTextArea.h>
#include <RmlUi_Platform_SDL.h>
#include <RmlUi_Renderer_GL3.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <future>
#include <iomanip>
#include <iterator>
#include <nlohmann/json.hpp>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace curved {
namespace {
using Json = nlohmann::json;
using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
constexpr std::string_view capture_source = "feedback-capture";
constexpr std::array navigation{
    "feedbackKindBug", "feedbackKindSuggestion", "feedbackTitle", "feedbackDescription",
    "feedbackIncludeScreenshot", "feedbackIncludeDiagnostics", "feedbackCancel", "feedbackSubmit", "feedbackCloseButton"};
constexpr std::array keyboard_actions{
    "feedback-key-shift", "feedback-key-left", "feedback-key-right", "feedback-key-space",
    "feedback-key-delete", "feedback-key-newline", "feedback-key-done"};
constexpr std::string_view keyboard_letters = "abcdefghijklmnopqrstuvwxyz0123456789.,?!";

std::string palette() {
    // The battlefield HUD's dark olive surfaces, ivory text and brass controls.
    const std::pair<const char *, unsigned> colors[] = {
        {"background", 0x111813}, {"panel", 0x182219}, {"surface", 0x252e23}, {"surface-strong", 0x3b462e},
        {"line", 0x736847}, {"accent", 0xadbc83}, {"accent-soft", 0xeee3c4}, {"text", 0xf0ebd7},
        {"muted", 0xb6bda9}, {"highlight", 0xddbd72}, {"secondary", 0xa5ba78}, {"danger", 0xef8d76},
        {"bright-accent", 0xe2c77f}, {"row-line", 0x4a5140}, {"bright-text", 0xfff5dc},
        {"control", 0x303b28}, {"pressed", 0x645635}, {"soft-highlight", 0xffe7ac},
        {"disabled", 0x242a22}, {"disabled-line", 0x4c5040}, {"scrollbar", 0x67734c}};
    std::ostringstream style;
    style << "<style>body {" << std::hex << std::setfill('0');
    for (const auto &[name, rgb] : colors) {
        style << "--" << name << ":#" << std::setw(6) << rgb << ';';
        for (const int alpha : {15, 31, 51, 61, 71, 77, 102, 140, 189, 209, 221, 230, 245, 247})
            style << "--" << name << "-a" << std::dec << alpha << ":#" << std::hex << std::setw(6) << rgb
                  << std::setw(2) << alpha << ';';
    }
    style << "}</style>";
    return style.str();
}

std::string markup(const std::filesystem::path &file) {
    std::ifstream stream(file, std::ios::binary);
    if (!stream)
        throw std::runtime_error("Feedback interface assets are missing.");
    std::string source{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    const auto end = source.find("</head>");
    if (end == std::string::npos)
        throw std::runtime_error("Feedback interface has an invalid document.");
    source.insert(end, palette());
    return source;
}

Surface read_frame(int width, int height, std::string &error) {
    Surface surface(nullptr, SDL_DestroySurface);
    if (width <= 0 || height <= 0 || static_cast<std::uint64_t>(width) * height > 33'554'432) {
        error = "Drawable dimensions outside the capture bounds.";
        return surface;
    }
    surface.reset(SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32));
    if (!surface) {
        error = SDL_GetError();
        return surface;
    }
    GLint read_buffer = 0, alignment = 0;
    glGetIntegerv(GL_READ_BUFFER, &read_buffer);
    glGetIntegerv(GL_PACK_ALIGNMENT, &alignment);
    glReadBuffer(GL_BACK);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, surface->pixels);
    const auto status = glGetError();
    glPixelStorei(GL_PACK_ALIGNMENT, alignment);
    glReadBuffer(read_buffer);
    if (status != GL_NO_ERROR || !SDL_FlipSurface(surface.get(), SDL_FLIP_VERTICAL)) {
        error = status != GL_NO_ERROR ? "OpenGL capture error " + std::to_string(status) : SDL_GetError();
        surface.reset();
        return surface;
    }
    // The native framebuffer alpha is not part of the displayed image.
    for (int y = 0; y < height; ++y) {
        auto *pixel = static_cast<unsigned char *>(surface->pixels) + y * surface->pitch + 3;
        for (int x = 0; x < width; ++x, pixel += 4)
            *pixel = 255;
    }
    return surface;
}

std::size_t utf8_offset(std::string_view value, int index) {
    for (std::size_t i = 0; i < value.size(); ++i)
        if ((static_cast<unsigned char>(value[i]) & 0xc0) != 0x80 && index-- == 0)
            return i;
    return value.size();
}
} // namespace

struct FeedbackOverlay::Panel final : Rml::EventListener {
    std::shared_ptr<const interface_ui::ReportDefinition> definition;
    std::unique_ptr<interface_ui::Policy> presenter;
    std::vector<std::string> navigation,keyboard_actions;
    std::string keyboard_letters;
    RmlHost &host;
    RmlSystem &system;
    RmlRenderer *renderer;
    std::unique_ptr<FeedbackSpelling> spelling;
    Rml::Context *context = nullptr;
    Rml::ElementDocument *document = nullptr;
    Rml::ElementFormControlInput *title = nullptr;
    Rml::ElementFormControlTextArea *details = nullptr;
    Surface frame{nullptr, SDL_DestroySurface};
    Json snapshot;
    std::filesystem::path inbox;
    std::future<std::filesystem::path> writing;
    Rml::TextureHandle backdrop = {};
    std::vector<Rml::Element *> keyboard;
    std::array<FeedbackDraft, 2> choices{{{}, {.bug = false, .screenshot = false, .snapshot = false}}};
    std::string captured_at, screen, capture_error, preview_path, controller_hint;
    std::array<std::string, 2> observed, field_error;
    SDL_Window *window;
    Rml::Element *editor = nullptr;
    int kind = 0, width = 0, height = 0, editor_start = 0, editor_end = 0, fitted_width = 0, fitted_height = 0;
    float density = 0;
    int stick_direction = 0;
    bool visible = false, updating = false, uppercase = false;
    bool restore_relative = false, local_ready = true;
    std::chrono::steady_clock::time_point notice_until{};
    std::chrono::steady_clock::time_point spelling_frame{};

    Panel(RmlHost &graphics, SDL_Window *owner, const std::filesystem::path &assets, std::filesystem::path destination,
        std::shared_ptr<const interface_ui::ReportDefinition> package={})
        : definition(std::move(package)),host(graphics), system(graphics.system), renderer(&graphics.renderer()), inbox(std::move(destination)), window(owner) {
        try {
            if(definition) {
                presenter=std::make_unique<interface_ui::Policy>(definition->script);
                navigation=definition->bindings.at("navigation").get<std::vector<std::string>>();
                keyboard_actions=definition->bindings.at("keyboard_actions").get<std::vector<std::string>>();
                keyboard_letters=definition->bindings.at("keyboard_letters").get<std::string>();
            } else {
                for(const auto *id:curved::navigation)navigation.emplace_back(id);
                for(const auto *id:curved::keyboard_actions)keyboard_actions.emplace_back(id);
                keyboard_letters=curved::keyboard_letters;
            }
            context = Rml::CreateContext("feedback", {1280, 800});
            if (!context)
                throw std::runtime_error("Could not create the feedback layout context.");
            const auto file = assets / "ui" / "feedback.rml";
            document = context->LoadDocumentFromMemory(definition?definition->document:markup(file), Rml::StringUtilities::Replace(utf8_path(file), ':', '|'));
            if (!document)
                throw std::runtime_error("Could not load the feedback layout.");
            document->SetClass("feedback-sans-font", host.sans_font());
            title = dynamic_cast<Rml::ElementFormControlInput *>(&at("feedbackTitle"));
            details = dynamic_cast<Rml::ElementFormControlTextArea *>(&at("feedbackDescription"));
            if (!title || !details)
                throw std::runtime_error("Feedback text fields are missing.");
            std::string keys;
            for (std::size_t i = 0; i < keyboard_letters.size(); ++i)
                keys += "<button id=\"feedback-letter-" + std::to_string(i) +
                        "\" class=\"feedback-keyboard-key\">" + keyboard_letters[i] + "</button>";
            at("feedbackKeyboardKeys").SetInnerRML(keys);
            for (std::size_t i = 0; i < keyboard_letters.size(); ++i)
                keyboard.push_back(&at("feedback-letter-" + std::to_string(i)));
            for (const auto &id : keyboard_actions)
                keyboard.push_back(&at(id));
            Rml::ElementList buttons;
            document->GetElementsByTagName(buttons, "button");
            for (auto *button : buttons)
                add_focus(*button);
            document->AddEventListener(Rml::EventId::Click, this);
            document->AddEventListener(Rml::EventId::Change, this);
            spelling = std::make_unique<FeedbackSpelling>(*context, *document, assets, inbox.parent_path() / "feedback-dictionary.txt",std::array{at("feedbackTitle").GetId(),at("feedbackDescription").GetId()});
            document->Hide();
        } catch (...) {
            release();
            throw;
        }
    }
    ~Panel() override { release(); }

    Rml::Element &at(const std::string &id) const {
        const auto identity=definition?definition->bindings.at("controls").value(id,id):id;
        if (auto *element = document->GetElementById(identity))
            return *element;
        throw std::runtime_error("Missing feedback element " + id + ".");
    }
    std::string role(const std::string &id) const {
        if(definition)for(const auto &[name,value]:definition->bindings.at("controls").items())if(value==id)return name;
        return id;
    }
    void add_focus(Rml::Element &button) {
        auto glow = document->CreateElement("span");
        glow->SetClass("focus-glow", true);
        button.AppendChild(std::move(glow));
    }
    void text(const std::string &id, const std::string &value) {
        auto &element = at(id);
        element.SetInnerRML(Rml::StringUtilities::EncodeRml(value));
        if (element.GetTagName() == "button")
            add_focus(element);
    }
    void show(const std::string &id, bool enabled, const char *display = "block") {
        at(id).SetProperty("display", enabled ? display : "none");
    }
    void release() {
        spelling.reset();
        if (document) {
            document->RemoveEventListener(Rml::EventId::Click, this);
            document->RemoveEventListener(Rml::EventId::Change, this);
        }
        if (context) Rml::RemoveContext("feedback");
        context = nullptr;
        document = nullptr;
        title = nullptr;
        details = nullptr;
    }
    void resize(int w, int h, float scale) {
        const float dp = std::max(1.f, std::min(w / 1280.f, h / 800.f) * .75f) * scale;
        if (width == w && height == h && density == dp)
            return;
        width = w;
        height = h;
        density = dp;
        const int padding = static_cast<int>(std::ceil(140.f * dp));
        system.padding = padding;
        context->SetDimensions({w + padding * 2, h + padding * 2});
        context->SetDensityIndependentPixelRatio(dp);
        document->SetProperty("width", std::to_string(w) + "px");
        document->SetProperty("height", std::to_string(h) + "px");
        document->SetProperty("left", std::to_string(padding) + "px");
        document->SetProperty("top", std::to_string(padding) + "px");
        document->SetClass("feedback-compact", h / dp <= 700 || w / dp <= 1050);
        document->SetClass("feedback-narrow", w / dp <= 900);
        document->SetClass("feedback-stacked", w / dp <= 560);
        fitted_width = fitted_height = 0;
    }
    void focus(Rml::Element &element, bool highlight = true) {
        element.Focus(highlight);
        element.ScrollIntoView(Rml::ScrollIntoViewOptions{Rml::ScrollAlignment::Nearest});
    }
    void navigate(int step) {
        if (spelling->Move(step))
            return;
        std::vector<Rml::Element *> items;
        if (editor)
            items = keyboard;
        else
            for (const auto &id : navigation)
                items.push_back(&at(id));
        std::erase_if(items, [](const auto *e) { return !e->IsVisible(true) || e->HasAttribute("disabled"); });
        if (items.empty())
            return;
        const auto found = std::find(items.begin(), items.end(), context->GetFocusElement());
        const auto count = static_cast<int>(items.size());
        const auto next = found == items.end() ? 0 : (static_cast<int>(found - items.begin()) + step + count) % count;
        focus(*items[next]);
    }
    void validation(const std::string &message, bool error = true) {
        auto &label = at("feedbackValidation");
        label.SetClass("active", !message.empty());
        label.SetClass("error", error);
        text("feedbackValidation", message);
    }
    void inbox_state() {
        const bool saving = writing.valid();
        at("feedbackInboxState").SetClass("ready", local_ready);
        at("feedbackInboxState").SetClass("offline", !local_ready);
        text("feedbackInboxState", saving ? "Saving locally" : local_ready ? "Reports save to this computer" : "Local inbox unavailable");
        text("feedbackSubmitLabel", saving ? "Saving…" : local_ready ? "Save report" : "Retry save");
        document->SetClass("saving", saving);
        for (const auto &id : navigation) {
            if (saving)
                at(id).SetAttribute("disabled", true);
            else
                at(id).RemoveAttribute("disabled");
        }
        title->SetDisabled(saving);
        details->SetDisabled(saving);
        if (!frame)
            at("feedbackIncludeScreenshot").SetAttribute("disabled", true);
    }
    void refresh_attachments() {
        updating = true;
        const auto &choice = choices[kind];
        const auto checkbox = [&](const char *id, const char *tile, bool checked, bool available) {
            auto &control = at(id);
            if (checked && available)
                control.SetAttribute("checked", true);
            else
                control.RemoveAttribute("checked");
            at(tile).SetClass("selected", checked && available);
            at(tile).SetClass("disabled", !available);
        };
        checkbox("feedbackIncludeScreenshot", "feedbackScreenshotOption", choice.screenshot, frame != nullptr);
        checkbox("feedbackIncludeDiagnostics", "feedbackDiagnosticsOption", choice.snapshot, true);
        for (const auto *id : {"feedbackKindBug", "feedbackKindSuggestion"}) {
            const bool selected = (std::string_view(id) == "feedbackKindBug") == (kind == 0);
            at(id).SetClass("selected", selected);
            at(id).SetAttribute("aria-checked", selected ? "true" : "false");
        }
        const bool preview = frame && choice.screenshot;
        if (preview)
            at("feedbackScreenshotPreview").SetAttribute("src", preview_path);
        else
            at("feedbackScreenshotPreview").RemoveAttribute("src");
        show("feedbackScreenshotPreview", preview);
        show("feedbackScreenshotPlaceholder", !preview, "flex");
        if (preview)
            text("feedbackScreenshotMeta", std::to_string(frame->w) + " × " + std::to_string(frame->h));
        else {
            const bool excluded = frame && !choice.screenshot;
            text("feedbackScreenshotMeta", "");
            text("feedbackPlaceholderTitle", excluded ? "No screenshot attached" : "Screenshot unavailable");
            text("feedbackPlaceholderNote", excluded ? "Select Screenshot to include the captured frame." :
                                                        "You can still include the session snapshot.");
        }
        updating = false;
    }
    void field_status(int i, const std::string &value, bool required = false) {
        const std::string prefix = i == 0 ? "feedbackTitle" : "feedbackDescription";
        const auto info = inspect_feedback_text(value, i == 1);
        const int limit = i == 0 ? feedback_summary_limit : feedback_details_limit;
        const int left = limit - info.characters;
        const bool near_limit = left <= limit / 5;
        text(prefix + "Counter", near_limit ? std::to_string(std::abs(left)) +
            (std::abs(left) == 1 ? " character" : " characters") + (left < 0 ? " over limit" : " left") : "");
        at(prefix + "Counter").SetClass("near-limit", near_limit && left >= 0);
        at(prefix + "Counter").SetClass("over-limit", left < 0);
        std::string error = field_error[i];
        if (!info.valid)
            error = "Use plain text. Replace tabs with spaces.";
        else if (left < 0)
            error = "Shorten this field before saving.";
        else if (required && i == 1 && info.characters == 0)
            error = "Details are required.";
        text(prefix + "Status", error);
        at(prefix + "Status").SetClass("error", !error.empty());
        at(prefix).SetClass("invalid", !error.empty());
    }
    void fields_changed() {
        const std::array values{title->GetValue(), details->GetValue()};
        for (int i = 0; i < 2; ++i)
            if (values[i] != observed[i]) {
                observed[i] = values[i];
                field_error[i].clear();
                field_status(i, observed[i]);
            }
    }
    void prepare(std::string_view name, Json data, int w, int h, float scale) {
        resize(w, h, scale);
        captured_at = feedback_timestamp();
        screen = name;
        snapshot = std::move(data);
        capture_error.clear();
        frame = read_frame(w, h, capture_error);
        renderer->frame = frame.get();
        preview_path = "/" + std::string(capture_source);
        choices = {{{}, {.bug = false, .screenshot = false, .snapshot = false}}};
        kind = 0;
        observed = {};
        field_error = {};
        title->SetValue("");
        details->SetValue("");
        field_status(0, "");
        field_status(1, "");
        text("feedbackContextLine", screen + "  ·  Build " CURVED_VERSION "  ·  " + captured_at.substr(11, 8) + " UTC");
        const auto signal = snapshot.value("recent_signal", std::string{});
        show("feedbackRecentSignal", !signal.empty());
        text("feedbackRecentSignalText", signal);
        const auto faults = system.messages;
        snapshot["feedback_ui_faults"] = faults;
        snapshot["captured_at"] = captured_at;
        snapshot["screen"] = screen;
        snapshot["capture"] = {{"width", w}, {"height", h}, {"error", capture_error}};
        controller_hint.clear();
        stick_direction = 0;
        if (uppercase) {
            uppercase = false;
            for (std::size_t i = 0; i < keyboard_letters.size(); ++i)
                text(keyboard[i]->GetId(), std::string(1, keyboard_letters[i]));
        }
        text("feedbackHint", "Tab / arrows  Move   Ctrl+Enter  Save   Esc  Cancel");
        notice_until = {};
        document->SetClass("feedback-notice-only", false);
        show("feedbackCard", true, "flex");
        show("feedbackKeyboard", false);
        show("feedbackSavedNotice", false);
        validation("");
        local_ready = true;
        refresh_attachments();
        inbox_state();
        document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
        context->Update();
        at("feedbackWorkspace").SetScrollTop(0);
        focus(at("feedbackKindBug"));
        std::vector<std::string> vocabulary{screen};
        if (const auto battle = snapshot.find("battle"); battle != snapshot.end()) {
            auto names = battle->value("catalog_names", std::vector<std::string>{});
            vocabulary.insert(vocabulary.end(), std::make_move_iterator(names.begin()),
                              std::make_move_iterator(names.end()));
        }
        spelling->SetVocabulary(vocabulary);
        spelling->BeginReport();
        spelling_frame = std::chrono::steady_clock::now();
        if (frame)
            backdrop = renderer->GenerateTexture({static_cast<const Rml::byte *>(frame->pixels),
                                                   static_cast<std::size_t>(frame->w) * frame->h * 4},
                                                  {frame->w, frame->h});
        visible = true;
    }
    void dismiss(bool saved = false) {
        if (!visible)
            return;
        spelling->Close();
        if (auto *item = context->GetFocusElement())
            item->Blur();
        context->ProcessMouseLeave();
        context->ProcessMouseButtonUp(0, 0);
        capture_window_mouse(false);
        set_window_text_input(window, false);
        set_window_cursor(nullptr);
        set_window_relative_mouse(window, restore_relative);
        visible = false;
        editor = nullptr;
        renderer->frame = nullptr;
        at("feedbackScreenshotPreview").RemoveAttribute("src");
        Rml::ReleaseTexture(preview_path, renderer);
        if (backdrop) {
            renderer->ReleaseTexture(backdrop);
            backdrop = {};
        }
        frame.reset();
        snapshot = {};
        if (saved) {
            document->SetClass("feedback-notice-only", true);
            show("feedbackCard", false);
            show("feedbackKeyboard", false);
            show("feedbackSavedNotice", true);
            notice_until = std::chrono::steady_clock::now() + std::chrono::seconds(4);
        } else
            document->Hide();
    }
    void save() {
        if (writing.valid())
            return;
        auto draft = choices[kind];
        draft.title = title->GetValue();
        draft.details = details->GetValue();
        const auto t = inspect_feedback_text(draft.title, false), d = inspect_feedback_text(draft.details, true);
        if (!t.valid || t.characters > feedback_summary_limit || !d.valid || d.characters == 0 ||
            d.characters > feedback_details_limit) {
            close_editor();
            field_status(0, draft.title);
            field_status(1, draft.details, true);
            focus(!t.valid || t.characters > feedback_summary_limit ? static_cast<Rml::Element &>(*title)
                                                                   : static_cast<Rml::Element &>(*details));
            return;
        }
        close_editor();
        spelling->Back();
        writing = std::async(std::launch::async, [this, draft = std::move(draft)] {
            return save_feedback_report(inbox, draft, screen, captured_at, frame.get(), capture_error, snapshot);
        });
        validation("SAVING REPORT...", false);
        inbox_state();
    }
    void check_save() {
        if (!writing.valid() || writing.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        try {
            (void)writing.get();
            dismiss(true);
        } catch (const std::exception &e) {
            local_ready = false;
            inbox_state();
            validation(e.what());
            focus(at("feedbackSubmit"));
        }
    }
    void fit_preview() {
        if (!frame || !choices[kind].screenshot)
            return;
        auto &box = at("feedbackPreviewFrame");
        const float ratio = std::min(box.GetClientWidth() / frame->w, box.GetClientHeight() / frame->h);
        const int w = std::max(1, static_cast<int>(std::floor(frame->w * ratio)));
        const int h = std::max(1, static_cast<int>(std::floor(frame->h * ratio)));
        if (w != fitted_width || h != fitted_height) {
            fitted_width = w;
            fitted_height = h;
            auto &image = at("feedbackScreenshotPreview");
            image.SetProperty("width", std::to_string(w) + "px");
            image.SetProperty("height", std::to_string(h) + "px");
            context->Update();
        }
    }
    void render() {
        system.padding = static_cast<int>(std::ceil(140.f * density));
        check_save();
        if (!visible && std::chrono::steady_clock::now() >= notice_until) {
            document->Hide();
            return;
        }
        if (visible) {
            const auto now = std::chrono::steady_clock::now();
            spelling->Update(std::chrono::duration<double>(now - spelling_frame).count());
            spelling_frame = now;
        }
        fields_changed();
        context->Update();
        fit_preview();
        const int padding = system.padding;
        renderer->SetViewport(width + 2 * padding, height + 2 * padding, -padding, -padding);
        renderer->BeginFrame();
        if (visible)
            renderer->draw_backdrop(backdrop, width, height, padding);
        context->Render();
        renderer->EndFrame();
    }

    bool is_field(const Rml::Element *e) const { return e == title || e == details; }
    std::string value(const Rml::Element *e) const { return e == title ? title->GetValue() : details->GetValue(); }
    void selection(const Rml::Element *e, int &start, int &end) const {
        if (e == title)
            title->GetSelection(&start, &end, nullptr);
        else
            details->GetSelection(&start, &end, nullptr);
    }
    void select(const Rml::Element *e, int start, int end) {
        if (e == title)
            title->SetSelectionRange(start, end);
        else
            details->SetSelectionRange(start, end);
    }
    void paste(Rml::Element *field) {
        std::string added = window_clipboard();
        const int index = field == title ? 0 : 1;
        auto reject = [&](std::string error) {
            field_error[index] = std::move(error);
            field_status(index, value(field));
        };
        if (added.empty() || added.size() > feedback_draft_limit * 4) {
            reject(added.empty() ? "Paste not added. Clipboard is empty or unavailable."
                                 : "Paste not added. Clipboard exceeds 192,000 bytes.");
            return;
        }
        if (field == details) {
            added = Rml::StringUtilities::Replace(added, "\r\n", "\n");
            std::replace(added.begin(), added.end(), '\r', '\n');
        }
        if (!inspect_feedback_text(added, field == details).valid) {
            reject(field == title ? "Paste not added. Use a single line and replace tabs with spaces."
                                  : "Paste not added. Use plain text and replace tabs with spaces.");
            return;
        }
        int start = 0, end = 0;
        selection(field, start, end);
        if (Rml::StringUtilities::LengthUTF8(value(field)) + Rml::StringUtilities::LengthUTF8(added) -
            (end - start) > feedback_draft_limit) {
            reject("Paste not added. The editable draft limit is 48,000 characters.");
            return;
        }
        spelling->BeforeEdit();
        context->ProcessTextInput(added);
        spelling->AfterEdit();
        fields_changed();
    }
    void keyboard_preview() {
        auto draft = value(editor);
        draft.insert(utf8_offset(draft, editor_end), "|");
        text("feedbackKeyboardPreview", draft);
    }
    void open_editor(Rml::Element *field) {
        editor = field;
        selection(editor, editor_start, editor_end);
        spelling->SetVirtualEditor(field->GetId());
        text("feedbackKeyboardTitle", field == title ? "EDIT SUMMARY" : "EDIT DETAILS");
        text("feedbackKeyboardHint", "D-PAD / LS  Move   SOUTH  Type   EAST  Done");
        show("feedback-key-newline", field == details);
        show("feedbackKeyboard", true, "flex");
        keyboard_preview();
        context->Update();
        focus(*keyboard.front());
    }
    void close_editor() {
        if (!editor)
            return;
        auto *field = std::exchange(editor, nullptr);
        spelling->SetVirtualEditor("");
        show("feedbackKeyboard", false);
        context->Update();
        focus(*field);
        select(field, editor_start, editor_end);
    }
    void edit_key(Rml::Element &key) {
        const auto id = role(key.GetId());
        if (id == "feedback-key-done") {
            close_editor();
            return;
        }
        if (id == "feedback-key-shift") {
            uppercase = !uppercase;
            for (std::size_t i = 0; i < keyboard_letters.size(); ++i) {
                char c = keyboard_letters[i];
                if (uppercase && c >= 'a' && c <= 'z')
                    c -= 'a' - 'A';
                text(keyboard[i]->GetId(), std::string(1, c));
            }
            return;
        }
        auto draft = value(editor);
        const int length = Rml::StringUtilities::LengthUTF8(draft);
        if (id == "feedback-key-left" || id == "feedback-key-right") {
            editor_start = editor_end = std::clamp(editor_end + (id == "feedback-key-left" ? -1 : 1), 0, length);
            keyboard_preview();
            return;
        }
        std::string insert;
        if (id == "feedback-key-delete")
            editor_start = editor_start == editor_end ? std::max(0, editor_start - 1) : editor_start;
        else if (id == "feedback-key-space")
            insert = " ";
        else if (id == "feedback-key-newline" && editor == details)
            insert = "\n";
        else {
            const auto item = std::find(keyboard.begin(), keyboard.end(), &key);
            if (item - keyboard.begin() >= static_cast<std::ptrdiff_t>(keyboard_letters.size()))
                return;
            char c = keyboard_letters[item - keyboard.begin()];
            if (uppercase && c >= 'a' && c <= 'z')
                c -= 'a' - 'A';
            insert.assign(1, c);
        }
        if (length - (editor_end - editor_start) + static_cast<int>(insert.size()) > feedback_draft_limit)
            return;
        const auto first = utf8_offset(draft, editor_start), last = utf8_offset(draft, editor_end);
        draft.replace(first, last - first, insert);
        editor_start += static_cast<int>(insert.size());
        editor_end = editor_start;
        spelling->BeforeEdit();
        if (editor == title)
            title->SetValue(draft);
        else
            details->SetValue(draft);
        spelling->AfterEdit();
        keyboard_preview();
    }
    void activate(bool pad) {
        if (spelling->Activate())
            return;
        auto *item = context->GetFocusElement();
        if (!item)
            navigate(1);
        else if (is_field(item)) {
            if (pad)
                open_editor(item);
        } else if (!item->HasAttribute("disabled"))
            item->Click();
    }
    void back() {
        if (spelling->Back())
            return;
        if (editor)
            close_editor();
        else
            dismiss();
    }
    void ProcessEvent(Rml::Event &event) override {
        if (!visible || updating || writing.valid())
            return;
        auto *item = event.GetTargetElement();
        if(presenter) {
            try {
            const bool changed=event.GetId()==Rml::EventId::Change;
            if(!changed)for(;item && item!=document && item->GetTagName()!="button";item=item->GetParentNode()){}
            if(!item || item==document)return;
            const auto plan=presenter->present({{"kind",kind},{"screenshot",choices[kind].screenshot},{"diagnostics",choices[kind].snapshot}},
                {{"type",changed?"change":"activate"},{"role",role(item->GetId())},{"checked",item->HasAttribute("checked")}},definition->bindings);
            interface_ui::validate_json(plan,32768);const auto &requests=plan.at("requests");
            if(!requests.is_array() || requests.size()>1)throw std::runtime_error("Invalid report command inventory");
            for(const auto &request:requests) {
                const auto command=request.at("type").get<std::string>();
                if(command=="dismiss")dismiss();else if(command=="save")save();
                else if(command=="kind") {const auto value=request.at("value");if(!value.is_number_integer() || value<0 || value>1)throw std::runtime_error("Invalid report kind");kind=value.get<int>();refresh_attachments();}
                else if(command=="screenshot"){choices[kind].screenshot=frame && request.at("enabled").get<bool>();refresh_attachments();}
                else if(command=="diagnostics"){choices[kind].snapshot=request.at("enabled").get<bool>();refresh_attachments();}
                else if(command=="key") {
                    const auto key=request.at("key").get<std::string>();
                    const bool letter=key.starts_with("feedback-letter-") && std::any_of(keyboard.begin(),keyboard.end(),[&](const auto *button){return role(button->GetId())==key;});
                    if(!letter && std::find(keyboard_actions.begin(),keyboard_actions.end(),key)==keyboard_actions.end())throw std::runtime_error("Invalid report editor key");
                    if(editor)edit_key(at(key));
                } else throw std::runtime_error("Unavailable report command");
            }
            } catch(const std::exception &error) {
                validation(std::string("Interface control failed: ")+error.what());
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,"Report presenter: %s",error.what());
            }
            return;
        }
        if (event.GetId() == Rml::EventId::Change) {
            const auto id = item->GetId();
            if (id == "feedbackIncludeScreenshot" || id == "feedbackIncludeDiagnostics") {
                const bool checked = item->HasAttribute("checked");
                if (id == "feedbackIncludeScreenshot")
                    choices[kind].screenshot = checked;
                else
                    choices[kind].snapshot = checked;
                refresh_attachments();
            }
            return;
        }
        for (; item && item != document && item->GetTagName() != "button"; item = item->GetParentNode()) {}
        if (!item || item == document)
            return;
        const auto &id = item->GetId();
        if (editor && (id.starts_with("feedback-key-") || id.starts_with("feedback-letter-")))
            edit_key(*item);
        else if (id == "feedbackCancel" || id == "feedbackCloseButton")
            dismiss();
        else if (id == "feedbackSubmit")
            save();
        else if (id == "feedbackKindBug" || id == "feedbackKindSuggestion") {
            kind = id == "feedbackKindBug" ? 0 : 1;
            refresh_attachments();
        }
    }
    void input(const SDL_Event &original, SDL_JoystickID controller) {
        system.padding = static_cast<int>(std::ceil(140.f * density));
        if (writing.valid())
            return;
        if (original.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && original.gaxis.which == controller &&
            (original.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX || original.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY)) {
            const int direction = original.gaxis.value > 18000 ? 1 : original.gaxis.value < -18000 ? -1 : 0;
            if (direction && direction != stick_direction)
                navigate(direction);
            stick_direction = direction;
            return;
        }
        if (original.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && original.gbutton.which == controller) {
            const auto button = original.gbutton.button;
            if (controller_hint.empty()) {
                controller_hint = "D-PAD / LS  Move   SOUTH  Select   NORTH / START  Save   EAST  Cancel";
                text("feedbackHint", controller_hint);
            }
            if (button == SDL_GAMEPAD_BUTTON_SOUTH) activate(true);
            if (button == SDL_GAMEPAD_BUTTON_EAST) back();
            if (button == SDL_GAMEPAD_BUTTON_NORTH || button == SDL_GAMEPAD_BUTTON_START) save();
            if (button == SDL_GAMEPAD_BUTTON_DPAD_UP || button == SDL_GAMEPAD_BUTTON_DPAD_LEFT) navigate(-1);
            if (button == SDL_GAMEPAD_BUTTON_DPAD_DOWN || button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) navigate(1);
            return;
        }
        const auto modifiers = [](SDL_Keymod mod) {
            return ((mod & SDL_KMOD_CTRL) ? Rml::Input::KM_CTRL : 0) |
                   ((mod & SDL_KMOD_SHIFT) ? Rml::Input::KM_SHIFT : 0) |
                   ((mod & SDL_KMOD_ALT) ? Rml::Input::KM_ALT : 0) |
                   ((mod & SDL_KMOD_GUI) ? Rml::Input::KM_META : 0);
        };
        if (original.type == SDL_EVENT_KEY_DOWN) {
            const auto key = original.key.scancode;
            const auto mod = original.key.mod;
            auto *field = context->GetFocusElement();
            const bool editing = is_field(field);
            if (!controller_hint.empty()) {
                controller_hint.clear();
                text("feedbackHint", "Tab / arrows  Move   Ctrl+Enter  Save   Esc  Cancel");
            }
            if (!editor && spelling->HandleKey(RmlSDL::ConvertKey(original.key.key), true,
                                                modifiers(mod), original.key.repeat))
                return;
            if (!original.key.repeat && (key == SDL_SCANCODE_ESCAPE ||
                                         (key == SDL_SCANCODE_F10 && !(mod & SDL_KMOD_SHIFT)))) {
                back();
                return;
            }
            const bool enter = key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_KP_ENTER;
            if (enter && (mod & SDL_KMOD_CTRL)) {
                if (!original.key.repeat)
                    save();
                return;
            }
            if (editing && key == SDL_SCANCODE_V && (mod & SDL_KMOD_CTRL)) {
                if (!original.key.repeat)
                    paste(field);
                return;
            }
            if (key == SDL_SCANCODE_TAB) {
                navigate(mod & SDL_KMOD_SHIFT ? -1 : 1);
                return;
            }
            if (!editing && (key == SDL_SCANCODE_LEFT || key == SDL_SCANCODE_RIGHT ||
                             key == SDL_SCANCODE_UP || key == SDL_SCANCODE_DOWN)) {
                navigate(key == SDL_SCANCODE_LEFT || key == SDL_SCANCODE_UP ? -1 : 1);
                return;
            }
            if (!editing && (enter || key == SDL_SCANCODE_SPACE)) {
                if (!original.key.repeat)
                    activate(false);
                return;
            }
        }
        const float scale = window_density(window);
        const auto mouse_x = [&](float x) { return int(x * scale) + system.padding; };
        const auto mouse_y = [&](float y) { return int(y * scale) + system.padding; };
        switch (original.type) {
        case SDL_EVENT_MOUSE_MOTION:
            context->ProcessMouseMove(mouse_x(original.motion.x), mouse_y(original.motion.y), 0);
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            const auto x = mouse_x(original.button.x), y = mouse_y(original.button.y);
            context->ProcessMouseMove(x, y, 0);
            const int button = RmlSDL::ConvertMouseButton(original.button.button);
            if (!editor && spelling->PointerButton(button, original.type == SDL_EVENT_MOUSE_BUTTON_DOWN, x, y))
                break;
            if (original.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                context->ProcessMouseButtonDown(button, 0);
                capture_window_mouse(true);
            } else {
                capture_window_mouse(false);
                context->ProcessMouseButtonUp(button, 0);
            }
            break;
        }
        case SDL_EVENT_MOUSE_WHEEL: context->ProcessMouseWheel(-original.wheel.y, 0); break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE: context->ProcessMouseLeave(); break;
        case SDL_EVENT_TEXT_INPUT:
            if (original.text.text) {
                spelling->BeforeEdit();
                context->ProcessTextInput(original.text.text);
                spelling->AfterEdit();
            }
            break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: {
            const auto flags = modifiers(original.key.mod);
            const auto key = RmlSDL::ConvertKey(original.key.key);
            if (original.type == SDL_EVENT_KEY_DOWN) {
                spelling->BeforeEdit();
                context->ProcessKeyDown(key, flags);
                if (key == Rml::Input::KI_RETURN || key == Rml::Input::KI_NUMPADENTER)
                    context->ProcessTextInput('\n');
                spelling->AfterEdit();
            } else
                context->ProcessKeyUp(key, flags);
            break;
        }
        default: break;
        }
    }
};

FeedbackOverlay::FeedbackOverlay() = default;
void FeedbackOverlay::report_provider(std::function<std::shared_ptr<const interface_ui::ReportDefinition>()> provider) {report_provider_=std::move(provider);}
FeedbackOverlay::~FeedbackOverlay() { release_graphics(); owned_host_.reset(); }
void FeedbackOverlay::attach(RmlHost *host) {
    if (host_ == host) return;
    release_graphics();
    owned_host_.reset();
    host_ = host;
}
void FeedbackOverlay::configure(const std::filesystem::path &assets, const std::filesystem::path &user) {
    const auto inbox = user / "feedback-inbox";
    if (assets_ != assets || inbox_ != inbox)
        release_graphics();
    assets_ = assets;
    inbox_ = inbox;
}
bool FeedbackOverlay::open() const { return pending_ || (panel_ && panel_->visible); }
bool FeedbackOverlay::pending_capture() const { return pending_; }
bool FeedbackOverlay::event(SDL_Window *window, const SDL_Event &event, SDL_JoystickID controller) {
    const bool shortcut = event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_F10 &&
                          !(event.key.mod & SDL_KMOD_SHIFT);
    if (shortcut && !event.key.repeat && !open() && !assets_.empty()) {
        pending_ = true;
        return true;
    }
    const bool input = (event.type >= SDL_EVENT_KEY_DOWN && event.type <= SDL_EVENT_TEXT_EDITING_CANDIDATES) ||
                       (event.type >= SDL_EVENT_MOUSE_MOTION && event.type <= SDL_EVENT_MOUSE_WHEEL) ||
                       (event.type >= SDL_EVENT_GAMEPAD_AXIS_MOTION && event.type <= SDL_EVENT_GAMEPAD_BUTTON_UP);
    if (!open())
        return shortcut;
    if (pending_ && event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
        (shortcut || event.key.scancode == SDL_SCANCODE_ESCAPE))
        pending_ = false;
    else if (panel_ && panel_->visible && (input || event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE))
        panel_->input(event, controller);
    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST)
        capture_window_mouse(false);
    return input;
}
void FeedbackOverlay::draw(SDL_Window *window, std::string_view screen, float ui_scale,
                           const std::function<Json()> &make_snapshot, std::span<const std::string> recent_faults) {
    if (!open() && !panel_)
        return;
    int w = 0, h = 0;
    if (!drawable_size(window, &w, &h) || w <= 0 || h <= 0)
        return;
    if (std::exchange(pending_, false)) {
        try {
            if (!host_) {
                owned_host_ = std::make_unique<RmlHost>(window, assets_);
                host_ = owned_host_.get();
            }
            const auto definition=report_provider_?report_provider_():nullptr;
            if(report_provider_ && !definition)throw std::runtime_error("This interface package does not provide a report document");
            if(panel_ && panel_->definition!=definition)panel_.reset();
            if (!panel_) panel_ = std::make_unique<Panel>(*host_, window, assets_, inbox_,definition);
            Json snapshot;
            try {
                snapshot = make_snapshot();
            } catch (const std::exception &error) {
                snapshot = {{"snapshot_error", error.what()}};
            }
            snapshot["schema"] = 1;
            snapshot["recent_runtime_faults"] = recent_faults;
            snapshot["build"] = {{"version", CURVED_VERSION}, {"built", __DATE__ " " __TIME__},
                                 {"compiler", __VERSION__}, {"sdl_version", SDL_GetVersion()},
                                 {"sdl_revision", SDL_GetRevision()}};
            snapshot["system"] = {{"platform", SDL_GetPlatform()}, {"logical_cpus", SDL_GetNumLogicalCPUCores()},
                                  {"ram_mib", SDL_GetSystemRAM()}, {"video_driver", SDL_GetCurrentVideoDriver()},
                                  {"window_flags", window_flags(window)}, {"pixel_density", window_density(window)}};
            panel_->restore_relative = window_relative_mouse(window);
            set_window_relative_mouse(window, false);
            panel_->prepare(screen, std::move(snapshot), w, h, ui_scale);
        } catch (const std::exception &error) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Feedback could not open: %s", error.what());
            on_window_thread([&] { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Send feedback", error.what(), window); });
        }
    }
    if (panel_) {
        panel_->resize(w, h, ui_scale);
        panel_->render();
    }
}
void FeedbackOverlay::reset() {
    pending_ = false;
    if (panel_) {
        if (panel_->writing.valid())
            try {
                (void)panel_->writing.get();
            } catch (const std::exception &error) {
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Feedback save failed: %s", error.what());
            }
        panel_->dismiss();
    }
}
void FeedbackOverlay::release_graphics() {
    reset();
    panel_.reset();
}
} // namespace curved
