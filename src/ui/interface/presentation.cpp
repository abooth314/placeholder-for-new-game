#include "presentation.hpp"
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/Elements/ElementFormControlSelect.h>
#include <RmlUi/Core/PropertyDictionary.h>
#include <RmlUi/Core/StyleSheetSpecification.h>
#include <RmlUi_Platform_SDL.h>
#include <algorithm>
#include <functional>
#include <stdexcept>

namespace curved::interface_ui {
namespace {
bool text_input(Rml::Element *element) {
    if (!element) return false;
    const auto &tag = element->GetTagName();
    return tag == "textarea" || (tag == "input" && element->GetAttribute<Rml::String>("type", "text") != "range");
}
bool select_input(Rml::Element *element) {
    for (auto *node=element; node; node=node->GetParentNode())
        if (node->GetTagName()=="select") return true;
    return false;
}
Rml::ElementFormControlSelect *select_control(Rml::Element *element) {
    for (auto *node = element; node; node = node->GetParentNode())
        if (auto *select = rmlui_dynamic_cast<Rml::ElementFormControlSelect *>(node)) return select;
    return nullptr;
}
void walk(Rml::Element *node, const std::function<void(Rml::Element *)> &visit) {
    visit(node);
    for (int i = 0; i < node->GetNumChildren(); ++i) walk(node->GetChild(i), visit);
}
} // namespace
Presentation::Presentation(Rml::Context &context, Package package, NativeHost &host)
    : context_(context), package_(std::move(package)), policy_(package_.script), host_(host) {
    try {
        const auto plan = policy_.present(host_.snapshot(), {{"type", "mount"}}, package_.manifest);
        package_.validate_plan(plan);
        if (!plan.at("requests").empty()) throw std::runtime_error("Interface mount must only present observations");
        apply(plan);
    } catch (...) {
        for (auto &[id, page] : pages_) {
            (void)id;
            page.document->RemoveEventListener("click", this);
            page.document->RemoveEventListener("change", this);
            page.document->RemoveEventListener("mouseover", this);
            page.document->RemoveEventListener("mouseout", this);
            page.document->Close();
        }
        throw;
    }
}
Presentation::~Presentation() {
    for (auto &[id, page] : pages_) {
        (void)id;
        page.document->RemoveEventListener("click", this);
        page.document->RemoveEventListener("change", this);
        page.document->RemoveEventListener("mouseover", this);
        page.document->RemoveEventListener("mouseout", this);
        page.document->Close();
    }
}
Rml::Element *Presentation::element(std::string_view id) const {
    const auto found = pages_.find(active_);
    return found == pages_.end() ? nullptr : found->second.document->GetElementById(Rml::String(id));
}
void Presentation::apply(const Json &plan) {
    package_.validate_plan(plan);
    const auto id = plan.at("document").get<std::string>();
    auto found = pages_.find(id);
    bool created = found == pages_.end();
    if (created) {
        auto source = package_.shell;
        source.replace(source.find("{{style}}"), 9, package_.style);
        auto *document = context_.LoadDocumentFromMemory(source);
        if (!document) throw std::runtime_error("Cannot create interface shell");
        auto *content = document->GetElementById("content");
        if (!content) { document->Close(); throw std::runtime_error("Missing interface content mount"); }
        content->SetInnerRML(package_.documents.at(id));
        found = pages_.emplace(id, Page{document, {}}).first;
        document->AddEventListener("click", this);
        document->AddEventListener("change", this);
        document->AddEventListener("mouseover", this);
        document->AddEventListener("mouseout", this);
    }
    auto &page = found->second;
    // Stage template subtrees while the current document is untouched. Validate
    // every target before applying any operation to a retained, visible page.
    std::map<std::string, Rml::ElementPtr> staged;
    std::map<std::string, std::string> repeated;
    for (const auto &patch : plan.at("patches")) if (patch.at("op") == "repeat") {
        const auto target = patch.at("id").get<std::string>();
        const auto previous = page.values.find(target + ":repeat");
        // Replacing an outer list also removes its nested repeated controls.
        // Their plans may be equal, but their markup must be staged again before
        // the outer replacement invalidates those descendant cache entries.
        bool replaced_parent = false;
        for (const auto &[key, tree] : staged) {
            (void)key;
            if (tree->GetElementById(target)) { replaced_parent = true; break; }
        }
        if (!replaced_parent && previous != page.values.end() && previous->second == patch.dump()) continue;
        auto html = package_.expand(patch.at("template").get<std::string>(), patch.at("rows"));
        auto fragment = page.document->CreateElement("div");
        fragment->SetInnerRML(html);
        staged.emplace(target, std::move(fragment)); repeated.emplace(target, std::move(html));
    }
    for (const auto &patch : plan.at("patches")) {
        const auto target = patch.at("id").get<std::string>();
        auto *resolved = page.document->GetElementById(target);
        for (const auto &[key, tree] : staged) {
            if (auto *candidate = tree->GetElementById(target)) resolved = candidate;
            else if (resolved) {
                for (auto *ancestor = resolved->GetParentNode(); ancestor; ancestor = ancestor->GetParentNode())
                    if (ancestor->GetId() == key) { resolved = nullptr; break; }
            }
        }
        if (!resolved) throw std::runtime_error("Presentation patch references missing element: " + target);
        if (patch.at("op") == "value" && !rmlui_dynamic_cast<Rml::ElementFormControl *>(resolved))
            throw std::runtime_error("Value patch requires a form control");
        if (patch.at("op") == "image" && resolved->GetTagName() != "img")
            throw std::runtime_error("Image patch requires an image element");
        if (patch.at("op") == "checked" && (resolved->GetTagName() != "input" || resolved->GetAttribute<Rml::String>("type","") != "checkbox"))
            throw std::runtime_error("Checked patch requires a checkbox input");
        if (patch.at("op") == "property") {
            Rml::PropertyDictionary parsed;
            if (!Rml::StyleSheetSpecification::ParsePropertyDeclaration(parsed, patch.at("name").get<std::string>(), patch.at("value").get<std::string>()))
                throw std::runtime_error("Invalid authored style property");
        }
    }
    const bool switching = active_ != id;
    std::string old_focus;
    if (auto *focus = context_.GetFocusElement()) old_focus = focus->GetId();
    applying_ = true;
    try {
        for (const auto &patch : plan.at("patches")) {
            const auto target = patch.at("id").get<std::string>(), op = patch.at("op").get<std::string>();
            const auto cache_key = target + ":" + op + ((op == "class" || op == "property") ? ":" + patch.at("name").get<std::string>() : "");
            const auto serialized = patch.dump();
            const auto previous = page.values.find(cache_key);
            if (previous != page.values.end() && previous->second == serialized) continue;
            auto *node = page.document->GetElementById(target);
            if (!node) throw std::runtime_error("Patch target disappeared: " + target);
            if (op == "repeat") {
                // Only replace changed lists. Equal plans must not dirty layout.
                node->SetInnerRML(repeated.at(target));
                // A subtree replacement invalidates descendant property caches.
                std::vector<std::string> descendants;
                walk(node, [&](Rml::Element *child) { if (child != node && !child->GetId().empty()) descendants.push_back(child->GetId()); });
                for (auto it = page.values.begin(); it != page.values.end();) {
                    bool erase = false;
                    for (const auto &child : descendants) if (it->first.starts_with(child + ":")) { erase = true; break; }
                    if (erase) it = page.values.erase(it); else ++it;
                }
            } else if (op == "text") node->SetInnerRML(escape_rml(patch.at("value").get<std::string>()));
            else if (op == "value") {
                auto *control = rmlui_dynamic_cast<Rml::ElementFormControl *>(node);
                if (!control) throw std::runtime_error("Value patch requires a form control");
                const auto value = patch.at("value").get<std::string>();
                if (control->GetValue() != value) control->SetValue(value);
            } else if (op == "image") {
                const auto &source = patch.at("value").get_ref<const std::string &>();
                if (source.empty()) node->RemoveAttribute("src"); else node->SetAttribute("src", source);
            } else if (op == "checked") {
                if (patch.at("value").get<bool>()) node->SetAttribute("checked", "checked"); else node->RemoveAttribute("checked");
            } else if (op == "visible") {
                if (patch.at("value").get<bool>()) node->RemoveProperty("display"); else node->SetProperty("display", "none");
            } else if (op == "enabled") {
                if (patch.at("value").get<bool>()) node->RemoveAttribute("disabled"); else node->SetAttribute("disabled", "disabled");
            } else if (op == "class") node->SetClass(patch.at("name").get<std::string>(), patch.at("value").get<bool>());
            else if (op == "property") node->SetProperty(patch.at("name").get<std::string>(), patch.at("value").get<std::string>());
            else if (op == "meter") node->SetProperty("width", std::to_string(100 * patch.at("value").get<double>()) + "%");
            page.values[cache_key] = serialized;
            ++mutations_;
        }
        if (switching) {
            reset_navigation();
            if (auto previous = pages_.find(active_); previous != pages_.end()) previous->second.document->Hide();
            active_ = id;
            page.document->Show(Rml::ModalFlag::None, created ? Rml::FocusFlag::Auto : Rml::FocusFlag::Keep, Rml::ScrollFlag::None);
        }
        context_.Update();
        const auto requested = plan.value("focus", std::string{});
        if (!requested.empty()) {
            auto *focus = requested == "first" ? page.document->FindNextTabElement(page.document, true) : page.document->GetElementById(requested);
            if (focus && focus->IsVisible(true)) { focus->Focus(); focus->ScrollIntoView(false); }
        } else if (!switching && !old_focus.empty()) {
            if (auto *focus = page.document->GetElementById(old_focus); focus && focus != context_.GetFocusElement()) focus->Focus();
        }
        captures_key_ = plan.value("capture_key", false);
        last_plan_ = plan;
    } catch (...) { applying_ = false; throw; }
    applying_ = false;
}
void Presentation::dispatch(const Json &event) {
    if (applying_) return;
    const auto plan = policy_.present(host_.snapshot(), event, package_.manifest);
    apply(plan);
    if (!plan.at("requests").empty()) {
        const auto result = host_.dispatch(plan.at("requests"));
        Json reply = {{"type", "result"}, {"accepted", result.at("accepted")}, {"message", result.at("message")},
                      {"request_type", plan.at("requests")[0].at("type")}};
        apply(policy_.present(host_.snapshot(), reply, package_.manifest));
    }
}
Json Presentation::action(Rml::Element *node, bool change) const {
    Json event = {{"type", change ? "change" : "activate"}, {"id", node->GetId()},
                  {"action", node->GetAttribute<Rml::String>("data-action", "")},
                  {"value", node->GetAttribute<Rml::String>("data-value", "")},
                  {"field", node->GetAttribute<Rml::String>("data-field", "")}};
    if (change) if (auto *control = rmlui_dynamic_cast<Rml::ElementFormControl *>(node)) event["value"] = control->GetValue();
    if (change && node->GetTagName()=="input" && node->GetAttribute<Rml::String>("type","")=="checkbox") event["checked"]=node->HasAttribute("checked");
    return event;
}
void Presentation::ProcessEvent(Rml::Event &event) {
    if (applying_ || events_.size() >= 64) return;
    auto *node = event.GetTargetElement();
    if (event.GetId()==Rml::EventId::Mouseover || event.GetId()==Rml::EventId::Mouseout) {
        for (; node && !node->HasAttribute("data-tooltip"); node=node->GetParentNode()) {}
        if (node) events_.push_back({{"type",event.GetId()==Rml::EventId::Mouseover?"hover":"unhover"},{"id",node->GetId()},{"value",node->GetAttribute<Rml::String>("data-tooltip","")}});
        return;
    }
    const bool change = event.GetId() == Rml::EventId::Change;
    if (change) {
        if (node && node->HasAttribute("data-action")) events_.push_back(action(node, true));
    } else {
        for (; node && !node->HasAttribute("data-action"); node = node->GetParentNode()) {}
        if (node && node->IsVisible(true) && !node->HasAttribute("disabled") && node->GetTagName() == "button") events_.push_back(action(node, false));
    }
}
void Presentation::flush() {
    unsigned processed = 0;
    while (!events_.empty()) {
        if (++processed > 64) throw std::runtime_error("Interface event budget exhausted");
        const auto event = std::move(events_.front()); events_.pop_front(); dispatch(event);
    }
}
void Presentation::activate(std::string_view id, bool defer) {
    auto *node = element(id);
    if (!node || !node->IsVisible(true) || node->HasAttribute("disabled")) throw std::runtime_error("Cannot activate unavailable interface element: " + std::string(id));
    node->Click(); if(!defer)flush();
}
void Presentation::edit(std::string_view id, std::string_view value, bool defer) {
    auto *node = element(id);
    auto *control = rmlui_dynamic_cast<Rml::ElementFormControl *>(node);
    if (!control || !node->IsVisible(true) || control->IsDisabled()) throw std::runtime_error("Cannot edit unavailable interface element");
    applying_ = true; control->SetValue(Rml::String(value)); applying_ = false;
    if(defer)enqueue(action(node,true));else dispatch(action(node,true));
}
void Presentation::navigate(bool forward) {
    if (active_.empty()) return;
    auto *doc = pages_.at(active_).document;
    auto *current = context_.GetFocusElement();
    if (!current || current->GetOwnerDocument() != doc) current = doc;
    if (auto *next = doc->FindNextTabElement(current, forward)) { next->Focus(); next->ScrollIntoView(false); }
}
void Presentation::reset_navigation() {
    navigation_pad_ = 0;
    navigation_stick_.fill(0);
    navigation_dpad_.fill(false);
    navigation_direction_ = SDL_SCANCODE_UNKNOWN;
    navigation_repeat_ = 0;
}
void Presentation::controller_move() {
    const bool forward = navigation_direction_ == SDL_SCANCODE_DOWN || navigation_direction_ == SDL_SCANCODE_RIGHT;
    const bool horizontal = navigation_direction_ == SDL_SCANCODE_LEFT || navigation_direction_ == SDL_SCANCODE_RIGHT;
    auto *focus = context_.GetFocusElement();
    if (auto *select = select_control(focus); select && !select->IsDisabled()) {
        // Up/down leave a closed selector so every control remains reachable.
        // Left/right edit it; A opens it for ordinary up/down selection.
        if (horizontal) {
            const int step = forward ? 1 : -1;
            for (int index = select->GetSelection() + step; index >= 0 && index < select->GetNumOptions(); index += step)
                if (!select->GetOption(index)->HasAttribute("disabled")) { select->SetSelection(index); break; }
            return;
        }
        if (select->IsSelectBoxVisible()) {
            const auto key = forward ? Rml::Input::KI_DOWN : Rml::Input::KI_UP;
            context_.ProcessKeyDown(key, 0); context_.ProcessKeyUp(key, 0);
            return;
        }
    } else if (horizontal && focus && (focus->GetTagName() == "input" || focus->GetTagName() == "textarea")) {
        const auto key = forward ? Rml::Input::KI_RIGHT : Rml::Input::KI_LEFT;
        context_.ProcessKeyDown(key, 0); context_.ProcessKeyUp(key, 0);
        return;
    }
    navigate(forward);
}
void Presentation::controller_direction() {
    int x = static_cast<int>(navigation_dpad_[3]) - static_cast<int>(navigation_dpad_[2]);
    int y = static_cast<int>(navigation_dpad_[1]) - static_cast<int>(navigation_dpad_[0]);
    if (!x && !y) {
        // Hysteresis prevents small stick jitter from advancing several items.
        const int threshold = navigation_direction_ == SDL_SCANCODE_UNKNOWN ? 16000 : 10000;
        const int sx = navigation_stick_[0], sy = navigation_stick_[1];
        if (std::abs(sx) > threshold || std::abs(sy) > threshold) {
            if (std::abs(sx) > std::abs(sy)) x = sx > 0 ? 1 : -1;
            else y = sy > 0 ? 1 : -1;
        }
    }
    const auto direction = y ? (y > 0 ? SDL_SCANCODE_DOWN : SDL_SCANCODE_UP)
                            : x ? (x > 0 ? SDL_SCANCODE_RIGHT : SDL_SCANCODE_LEFT) : SDL_SCANCODE_UNKNOWN;
    if (direction == navigation_direction_) return;
    navigation_direction_ = direction;
    navigation_repeat_ = SDL_GetTicks() + 400;
    if (direction != SDL_SCANCODE_UNKNOWN) controller_move();
}
void Presentation::update_input(std::uint64_t now) {
    if (navigation_direction_ != SDL_SCANCODE_UNKNOWN && now >= navigation_repeat_) {
        controller_move();
        // A delayed frame advances once, never a burst of accumulated repeats.
        navigation_repeat_ = now + 110;
    }
}
void Presentation::enqueue(Json event) {
    if (events_.size() < 64) events_.push_back(std::move(event));
}
void Presentation::visible(bool value) {
    if (active_.empty()) return;
    auto *document = pages_.at(active_).document;
    if (value && !document->IsVisible()) document->Show(Rml::ModalFlag::None, Rml::FocusFlag::Keep, Rml::ScrollFlag::None);
    else if(!value && document->IsVisible()) { document->Hide(); reset_navigation(); }
}
bool Presentation::hit_test(float x,float y) const {
    auto *node=context_.GetElementAtPoint({x,y});
    for(;node;node=node->GetParentNode())
        if(node->HasAttribute("data-action") && !node->HasAttribute("disabled") && node->IsVisible(true))return true;
    return false;
}
bool Presentation::input(SDL_Window *window, SDL_Event &event, bool defer) {
    const auto emit = [&](Json value) { if (defer) enqueue(std::move(value)); else dispatch(value); };
    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST ||
        (event.type == SDL_EVENT_GAMEPAD_REMOVED && event.gdevice.which == navigation_pad_)) reset_navigation();
    // A newly selected context may not have received the window's last motion.
    // SDL button events carry the actual click position; seed it before hit
    // processing so the first click after navigation or reload is accurate.
    if(event.type==SDL_EVENT_MOUSE_BUTTON_DOWN || event.type==SDL_EVENT_MOUSE_BUTTON_UP)
        context_.ProcessMouseMove(static_cast<int>(event.button.x),static_cast<int>(event.button.y),0);
    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
        if (event.key.scancode == SDL_SCANCODE_ESCAPE) { emit({{"type", "back"}}); return true; }
        const auto key = std::string(SDL_GetScancodeName(event.key.scancode));
        if (captures_key_) { emit({{"type", "key"}, {"key", key}}); return true; }
        auto *focus = context_.GetFocusElement();
        const auto global = package_.manifest.value("global_shortcuts", Json::array());
        if (std::find(global.begin(), global.end(), key) != global.end()) {
            emit({{"type", "shortcut"}, {"key", key}}); return true;
        }
        if (!text_input(focus)) {
            if (package_.manifest.value("shortcuts", Json::object()).contains(key)) { emit({{"type", "shortcut"}, {"key", key}}); return true; }
            if ((event.key.scancode == SDL_SCANCODE_UP || event.key.scancode == SDL_SCANCODE_DOWN) &&
                !(focus && (focus->GetTagName() == "input" || select_input(focus)))) { navigate(event.key.scancode == SDL_SCANCODE_DOWN); return true; }
        } else if (event.key.scancode == SDL_SCANCODE_RETURN && focus->HasAttribute("data-submit")) {
            emit({{"type", "activate"}, {"action", focus->GetAttribute<Rml::String>("data-submit", "")}}); return true;
        }
    } else if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
        if (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX || event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) {
            if (navigation_pad_ != event.gaxis.which) reset_navigation();
            navigation_pad_ = event.gaxis.which;
            navigation_stick_[event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY] = event.gaxis.value;
            controller_direction();
            if (!defer) flush();
        }
        return true;
    } else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || event.type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
        if (navigation_pad_ != event.gbutton.which) reset_navigation();
        navigation_pad_ = event.gbutton.which;
        const bool down = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        const auto button = event.gbutton.button;
        if (button >= SDL_GAMEPAD_BUTTON_DPAD_UP && button <= SDL_GAMEPAD_BUTTON_DPAD_RIGHT) {
            navigation_dpad_[button - SDL_GAMEPAD_BUTTON_DPAD_UP] = down;
            controller_direction(); if (!defer) flush(); return true;
        }
        if (!down) return true;
        switch (event.gbutton.button) {
        case SDL_GAMEPAD_BUTTON_SOUTH: {
            auto *node = context_.GetFocusElement();
            if (!node || node->GetTagName() == "body") { navigate(true); node = context_.GetFocusElement(); }
            if (node && node->IsVisible(true) && !node->HasAttribute("disabled")) node->Click();
            if (!defer) flush(); return true;
        }
        case SDL_GAMEPAD_BUTTON_EAST:
            if (auto *select = select_control(context_.GetFocusElement()); select && select->IsSelectBoxVisible()) select->CancelSelectBox();
            else emit({{"type", "back"}});
            return true;
        case SDL_GAMEPAD_BUTTON_START: emit({{"type", "back"}}); return true;
        default: break;
        }
    }
    RmlSDL::InputEventHandler(&context_, window, event); if (!defer) flush(); return true;
}
Json Presentation::geometry() const {
    Json report = {{"document", active_}, {"elements", Json::array()}, {"mutations", mutations_}};
    report["focus"] = context_.GetFocusElement() ? context_.GetFocusElement()->GetId() : "";
    report["focus_tag"] = context_.GetFocusElement() ? context_.GetFocusElement()->GetTagName() : "";
    if (active_.empty()) return report;
    auto *doc = pages_.at(active_).document;
    walk(doc, [&](Rml::Element *node) {
        if (node->GetId().empty() || !node->IsVisible(true)) return;
        const auto position = node->GetAbsoluteOffset(Rml::BoxArea::Border), size = node->GetBox().GetSize(Rml::BoxArea::Border);
        auto excerpt = node->GetInnerRML();
        std::size_t end = std::min<std::size_t>(160, excerpt.size());
        while (end < excerpt.size() && end && (static_cast<unsigned char>(excerpt[end]) & 0xc0) == 0x80) --end;
        excerpt.resize(end);
        report["elements"].push_back({{"id", node->GetId()}, {"x", position.x}, {"y", position.y}, {"width", size.x}, {"height", size.y},
          {"client_width", node->GetClientWidth()}, {"scroll_width", node->GetScrollWidth()}, {"inner", excerpt},
          {"image_source", node->GetTagName()=="img" ? node->GetAttribute<Rml::String>("src","").substr(0,80) : ""}});
    });
    return report;
}
} // namespace curved::interface_ui
