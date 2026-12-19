#include "ui/content_interface.hpp"
#include "ui/interface/presentation.hpp"
#include "ui/interface/immediate_host.hpp"
#include "ui/rml_host.hpp"
#include "app/window_thread.hpp"
#include <algorithm>
#include <map>
#include <stdexcept>
#include <imgui.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Elements/ElementFormControlTextArea.h>

namespace curved {
using Json = nlohmann::json;
namespace {
void validate_report(const std::shared_ptr<const interface_ui::ReportDefinition> &definition) {
    if(!definition)return;
    static unsigned next=0;const auto name="report-stage-"+std::to_string(++next);auto *context=Rml::CreateContext(name,{1280,800});
    if(!context)throw std::runtime_error("Could not stage the report document");
    try {
        auto *document=context->LoadDocumentFromMemory(definition->document);
        if(!document)throw std::runtime_error("Could not load the report document");
        for(const auto &[role,id]:definition->bindings.at("controls").items()) {
            auto *element=document->GetElementById(id.get<std::string>());
            if(!element)throw std::runtime_error("Report binding references a missing document element");
            if(role=="feedbackTitle" && !dynamic_cast<Rml::ElementFormControlInput *>(element))throw std::runtime_error("Report summary requires a native text editor");
            if(role=="feedbackDescription" && !dynamic_cast<Rml::ElementFormControlTextArea *>(element))throw std::runtime_error("Report details require a native multiline editor");
        }
        interface_ui::Policy policy(definition->script);const auto plan=policy.present({{"kind",0},{"screenshot",true},{"diagnostics",true}},{{"type","mount"}},definition->bindings);
        interface_ui::validate_json(plan,32768);if(!plan.at("requests").is_array() || !plan.at("requests").empty())throw std::runtime_error("Report staging must only present observations");
    } catch(...) {Rml::RemoveContext(name);throw;}
    Rml::RemoveContext(name);
}
}
struct ContentInterface::State {
    struct Host final : interface_ui::NativeHost {
        Json observed;
        Json viewport;
        Observe observe;
        Admit admit;
        unsigned epoch = 0, revision = 1;
        bool dismiss = false, presentation_only = false;
        const Json &snapshot() const override { return observed; }
        void refresh() {
            observed = observe(); observed["epoch"] = epoch; observed["revision"] = revision; observed["viewport"] = viewport;
            interface_ui::validate_json(observed, 131072);
        }
        Json dispatch(const Json &requests) override {
            if (presentation_only) throw std::runtime_error("Interface initialization must only present observations");
            Json result = {{"accepted", false}, {"message", "Interface request refused"}};
            try {
                interface_ui::validate_json(requests, 32768);
                if (!admit || !observe || !requests.is_array() || requests.size() != 1)
                    throw std::runtime_error("The native owner admits one interface command at a time");
                const auto &request = requests[0];
                if (request.at("epoch") != epoch || request.at("revision") != revision)
                    throw std::runtime_error("The interface command belongs to an expired view");
                const auto &caps = observed.at("capabilities");
                if (std::find(caps.begin(),caps.end(),request.at("type")) == caps.end())
                    throw std::runtime_error("This interface capability is unavailable");
                result = admit(request);
                if (result.value("accepted",false)) { ++revision; refresh(); }
                dismiss |= result.value("dismiss",false);
            } catch (const std::exception &error) { result = {{"accepted",false},{"message",error.what()}}; }
            return result;
        }
    };
    struct View {
        Host host;
        Rml::Context *context = nullptr;
        std::unique_ptr<interface_ui::Presentation> presentation;
        std::string context_name, role;
    };
    RmlHost &graphics;
    SDL_Window *window;
    std::filesystem::path path;
    interface_ui::Package package;
    std::unique_ptr<interface_ui::ImmediateHost> widgets;
    std::map<std::string,std::unique_ptr<View>,std::less<>> views;
    std::deque<Json> pending;
    View *current = nullptr;
    bool prepared = false, prior_prepared = false, modal = false, rendered = false;
    unsigned next_epoch = 1;
    std::string fault;
    State(RmlHost &g, SDL_Window *w, std::filesystem::path p) : graphics(g), window(w), path(std::move(p)), package(interface_ui::Package::load(path)), widgets(std::make_unique<interface_ui::ImmediateHost>(package)) {}
    void release() {
        current = nullptr; prepared = false;
        for (auto &[key,view] : views) {
            (void)key; view->presentation.reset(); Rml::RemoveContext(view->context_name);
        }
        views.clear(); pending.clear();
    }
};
ContentInterface::ContentInterface(RmlHost &g, SDL_Window *w, const std::filesystem::path &p) : state_(std::make_unique<State>(g,w,p)) {validate_report(state_->package.report);}
ContentInterface::~ContentInterface() { state_->release(); }
std::string ContentInterface::vector_image(std::string_view svg) { return state_->graphics.renderer().vector_image(svg); }
bool ContentInterface::widgets(std::string_view key,std::string_view role,Observe observe,Admit admit,const interface_ui::ImmediateServices &services) {
    return state_->widgets->frame(key,role,std::move(observe),std::move(admit),services);
}
bool ContentInterface::widgets(std::string_view key,std::string_view role,Observe observe,Admit admit) {
    return widgets(key,role,std::move(observe),std::move(admit),{});
}
void ContentInterface::widget_event(std::string_view key,Json event){state_->widgets->enqueue(key,std::move(event));}
ContentInterface::Json ContentInterface::widget_output(std::string_view key) const{return state_->widgets->output(key);}
void ContentInterface::begin_frame() { state_->widgets->begin_frame();state_->prior_prepared=state_->prepared; state_->prepared = false; state_->rendered = false; }
void ContentInterface::cancel_input() { if (state_->current) state_->current->presentation->cancel_input(); }
void ContentInterface::frame(std::string_view key, std::string_view role, Observe observe, Admit admit, float scale, bool modal) {
    auto &s = *state_;
    auto &slot = s.views[std::string(key)];
    const bool created = !slot;
    if (created) {
        slot = std::make_unique<State::View>(); slot->role = role;
        slot->host.epoch = s.next_epoch++;
        slot->context_name = "content-ui-" + std::to_string(slot->host.epoch);
        slot->context = Rml::CreateContext(slot->context_name,{1280,800});
        if (!slot->context) throw std::runtime_error("Could not create content interface view");
    }
    auto &view = *slot;
    int width=0,height=0; drawable_size(s.window,&width,&height);
    const float ratio=std::clamp(std::min(width/1280.f,height/800.f),.75f,1.6f)*scale;
    const bool native=ImGui::GetCurrentContext()!=nullptr;
    view.host.viewport={{"width",width/ratio},{"height",height/ratio},{"density",ratio},
        {"font",native?ImGui::GetFontSize()/ratio:17.f},
        {"window_padding",native?ImGui::GetStyle().WindowPadding.x/ratio:13.f}};
    view.host.observe = std::move(observe); view.host.admit = std::move(admit); view.host.dismiss = false;
    try {
        view.host.refresh();
        if (!view.presentation) {
            view.presentation = std::make_unique<interface_ui::Presentation>(*view.context,s.package,view.host);
            view.presentation->enqueue({{"type","open"},{"role",role}});
        } else if (!s.prior_prepared || s.current != &view) {
            view.presentation->enqueue({{"type","open"},{"role",role}});
        }
        while(!s.pending.empty()) {view.presentation->enqueue(std::move(s.pending.front()));s.pending.pop_front();}
        if (s.current && s.current != &view) s.current->presentation->visible(false);
        s.current = &view; s.modal = modal;
        view.context->SetDimensions({std::max(1,width),std::max(1,height)});
        view.context->SetDensityIndependentPixelRatio(ratio);
        s.graphics.system.padding = 0;
        view.presentation->visible(true);
        if (modal) view.presentation->update_input(SDL_GetTicks());
        view.presentation->flush();
        view.presentation->dispatch({{"type","refresh"}});
        s.prepared = !view.host.dismiss;
        if (!s.prepared) view.presentation->visible(false);
        s.fault.clear();
    } catch (const std::exception &error) {
        s.fault=error.what(); s.prepared=s.current && s.current->presentation;
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,"Interface: %s",error.what());
    }
    // Never retain closures over mode-stack locals across frames.
    view.host.observe = {}; view.host.admit = {};
}
bool ContentInterface::event(const SDL_Event &original) {
    auto &s = *state_;
    if (original.type == SDL_EVENT_KEY_DOWN && !original.key.repeat && original.key.scancode == SDL_SCANCODE_F5 &&
        (original.key.mod & SDL_KMOD_CTRL) && (original.key.mod & SDL_KMOD_SHIFT) && !captures_key()) { reload(); return true; }
    if (!active()) return false;
    const bool input = (original.type >= SDL_EVENT_KEY_DOWN && original.type <= SDL_EVENT_TEXT_EDITING_CANDIDATES) ||
        (original.type >= SDL_EVENT_MOUSE_MOTION && original.type <= SDL_EVENT_MOUSE_WHEEL) ||
        (original.type >= SDL_EVENT_GAMEPAD_AXIS_MOTION && original.type <= SDL_EVENT_GAMEPAD_BUTTON_UP);
    if (!input && original.type != SDL_EVENT_WINDOW_MOUSE_LEAVE && original.type != SDL_EVENT_WINDOW_FOCUS_LOST &&
        original.type != SDL_EVENT_GAMEPAD_REMOVED) return false;
    auto event=original;
    const float density=window_density(s.window);
    if (event.type==SDL_EVENT_MOUSE_MOTION) { event.motion.x*=density; event.motion.y*=density; }
    if (event.type==SDL_EVENT_MOUSE_BUTTON_DOWN || event.type==SDL_EVENT_MOUSE_BUTTON_UP) { event.button.x*=density; event.button.y*=density; }
    bool hit=false;
    if(!s.modal) {
        if(event.type==SDL_EVENT_MOUSE_BUTTON_DOWN || event.type==SDL_EVENT_MOUSE_BUTTON_UP)
            hit=s.current->presentation->hit_test(event.button.x,event.button.y);
        else if(event.type==SDL_EVENT_MOUSE_MOTION)hit=s.current->presentation->hit_test(event.motion.x,event.motion.y);
        else if(event.type!=SDL_EVENT_WINDOW_MOUSE_LEAVE && event.type!=SDL_EVENT_WINDOW_FOCUS_LOST && event.type!=SDL_EVENT_GAMEPAD_REMOVED)return false;
    }
    s.graphics.system.padding=0;
    s.current->presentation->input(s.window,event,true);
    return s.modal || hit;
}
void ContentInterface::render() {
    auto &s=*state_;
    if (s.rendered) return;
    s.rendered=true;
    if (!s.prepared || !s.current) { if (s.current) s.current->presentation->visible(false); return; }
    int width=0,height=0; drawable_size(s.window,&width,&height);
    if (width<=0 || height<=0) return;
    auto &renderer=s.graphics.renderer(); s.graphics.system.padding=0;
    s.current->context->Update(); renderer.SetViewport(width,height); renderer.BeginFrame(); s.current->context->Render(); renderer.EndFrame();
}
void ContentInterface::clear() { state_->release();state_->widgets->clear(); }
void ContentInterface::dismiss() { auto &s=*state_; s.prepared=false; if(s.current) s.current->presentation->visible(false); }
bool ContentInterface::active() const { return state_->prepared && state_->current && state_->current->presentation; }
bool ContentInterface::modal() const { return active() && state_->modal; }
bool ContentInterface::captures_key() const { return active() && state_->current->presentation->captures_key(); }
std::string ContentInterface::document() const { return state_->current ? state_->current->presentation->document() : ""; }
Json ContentInterface::geometry() const { return state_->current ? state_->current->presentation->geometry() : Json::object(); }
void ContentInterface::enqueue(Json event) {
    if(state_->current && state_->current->presentation)state_->current->presentation->enqueue(std::move(event));
    else if(state_->pending.size()<64)state_->pending.push_back(std::move(event));
}
void ContentInterface::activate(std::string_view id) { if(state_->current) state_->current->presentation->activate(id,true); }
void ContentInterface::edit(std::string_view id,std::string_view value) { if(state_->current) state_->current->presentation->edit(id,value,true); }
const std::string &ContentInterface::error() const { return state_->fault.empty()?state_->widgets->error():state_->fault; }
std::shared_ptr<const interface_ui::ReportDefinition> ContentInterface::report() const {return state_->package.report;}
bool ContentInterface::reload() {
    auto &s=*state_;
    decltype(s.views) staged;
    State::View *replacement=nullptr;
    const auto discard=[&] {
        for (auto &[key,view] : staged) {
            (void)key; view->presentation.reset(); Rml::RemoveContext(view->context_name);
        }
        staged.clear();
    };
    try {
        auto candidate=interface_ui::Package::load(s.path);
        validate_report(candidate.report);
        auto candidate_widgets=s.widgets->stage(candidate);
        // Build real documents, resolve patch targets, and execute each retained
        // role against copied observations before releasing any working view.
        // A candidate cannot mutate native owners during this transaction.
        for (const auto &[key,old] : s.views) {
            auto view=std::make_unique<State::View>();
            view->role=old->role; view->host.epoch=s.next_epoch++;
            view->host.observed=old->host.observed;
            view->host.observed["epoch"]=view->host.epoch;
            view->host.observed["revision"]=view->host.revision;
            view->host.presentation_only=true;
            view->context_name="content-ui-"+std::to_string(view->host.epoch);
            view->context=Rml::CreateContext(view->context_name,old->context->GetDimensions());
            if(!view->context) throw std::runtime_error("Could not stage replacement interface");
            view->context->SetDensityIndependentPixelRatio(old->context->GetDensityIndependentPixelRatio());
            auto &inserted=*staged.emplace(key,std::move(view)).first->second;
            inserted.presentation=std::make_unique<interface_ui::Presentation>(*inserted.context,candidate,inserted.host);
            inserted.presentation->dispatch({{"type","open"},{"role",inserted.role}});
            inserted.presentation->visible(false);
            inserted.host.presentation_only=false;
            if(old.get()==s.current) replacement=&inserted;
        }
        const bool prepared=s.prepared,prior_prepared=s.prior_prepared;
        s.release(); s.package=std::move(candidate); s.views=std::move(staged);s.widgets=std::move(candidate_widgets);
        s.current=replacement; s.prepared=prepared; s.prior_prepared=prior_prepared;
        if(s.current && prepared) s.current->presentation->visible(true);
        s.fault.clear(); return true;
    } catch(const std::exception &error) {
        discard(); s.fault=error.what();
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,"Interface reload refused: %s",error.what()); return false;
    }
}
} // namespace curved
