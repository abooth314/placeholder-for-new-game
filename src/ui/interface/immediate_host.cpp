#include "immediate_host.hpp"
#include "policy.hpp"
#include <SDL3/SDL_log.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <deque>
#include <stdexcept>

namespace curved::interface_ui {
struct ImmediateHost::State {
    struct View {
        std::string role;
        std::unique_ptr<Policy> policy;
        Json observed,plan;
        unsigned epoch=0,revision=1;
        bool seen=true;
        Json measurements=Json::object();
        std::vector<unsigned> popups;
    };
    Package package;
    std::map<std::string,View,std::less<>> views;
    std::map<std::string,std::deque<Json>,std::less<>> pending;
    unsigned next_epoch=1;
    std::string fault;
    std::map<std::string,std::string,std::less<>> faults;
    void summarize_faults(){fault=faults.empty()?std::string{}:faults.begin()->first+": "+faults.begin()->second;}
    explicit State(Package p):package(std::move(p)){}
    std::string entry(std::string_view role) const {
        const auto mappings=package.manifest.value("immediate_entrypoints",Json::object());
        return mappings.value(std::string(role),std::string(role));
    }
    Json present(View &view,const Json &event) const {
        auto plan=view.policy->present(view.observed,event,package.manifest);
        validate_immediate_plan(plan);validate_immediate_services(plan,view.observed.value("native_services",Json::object()));return plan;
    }
    View make_view(std::string_view role,Json observed,unsigned epoch) const {
        View view;view.role=role;view.epoch=epoch;view.observed=std::move(observed);
        view.observed["epoch"]=view.epoch;view.observed["revision"]=view.revision;
        view.policy=std::make_unique<Policy>(package.immediate.at(entry(role)));
        view.plan=present(view,{{"type","mount"}});
        if(!view.plan.at("requests").empty())throw std::runtime_error("Widget initialization must only present observations");
        return view;
    }
};
ImmediateHost::ImmediateHost(Package package):state_(std::make_unique<State>(std::move(package))){}
ImmediateHost::~ImmediateHost(){clear();}
namespace {
void close_popups(const std::vector<unsigned> &ids) {
    if(!ImGui::GetCurrentContext())return;
    auto &stack=GImGui->OpenPopupStack;
    for(int i=0;i<stack.Size;++i)if(std::find(ids.begin(),ids.end(),stack[i].PopupId)!=ids.end()){ImGui::ClosePopupToLevel(i,true);break;}
}
}
void ImmediateHost::begin_frame() {
    std::erase_if(state_->faults,[&](const auto &entry){const auto view=state_->views.find(entry.first);return view==state_->views.end() || !view->second.seen;});
    state_->summarize_faults();
    for(auto &[key,view]:state_->views) {
        if(!view.seen)close_popups(view.popups);
        std::erase_if(view.popups,[](unsigned id){return std::none_of(GImGui->OpenPopupStack.begin(),GImGui->OpenPopupStack.end(),[&](const auto &entry){return entry.PopupId==id;});});
        view.seen=false;
    }
}
bool ImmediateHost::frame(std::string_view key,std::string_view role,Observe observe,Admit admit,const ImmediateServices &services) {
    auto &s=*state_;
    if(!s.package.immediate.contains(s.entry(role)))return false;
    auto found=s.views.find(key);
    bool drawn=false;
    try {
        const auto native_services=[&] {
            Json result={{"editors",Json::array()},{"canvases",Json::array()},{"tables",Json::array()}};
            for(const auto &[name,callback]:services.editors)result["editors"].push_back(name);
            for(const auto &[name,callback]:services.canvases)result["canvases"].push_back(name);
            for(const auto &[name,callback]:services.tables)result["tables"].push_back(name);
            return result;
        };
        const auto refresh=[&](State::View &view) {
            view.observed=observe();view.observed["epoch"]=view.epoch;view.observed["revision"]=view.revision;
            view.observed["viewport"]=immediate_viewport();view.observed["native_services"]=native_services();validate_json(view.observed,131072);
        };
        if(found==s.views.end()) {
            auto observed=observe();observed["viewport"]=immediate_viewport();observed["native_services"]=native_services();
            found=s.views.emplace(std::string(key),s.make_view(role,std::move(observed),s.next_epoch++)).first;
        }
        auto &view=found->second;view.seen=true;refresh(view);
        const auto interact=[&](const Json &event) {
            auto plan=s.present(view,event);
            if(!plan.at("requests").empty()) {
                Json result;
                try {
                    const auto &request=plan.at("requests")[0];validate_json(request,32768);
                    if(request.at("epoch")!=view.epoch || request.at("revision")!=view.revision)
                        throw std::runtime_error("Widget request belongs to an expired observation");
                    const auto &caps=view.observed.at("capabilities");
                    if(!caps.is_array() || std::find(caps.begin(),caps.end(),request.at("type"))==caps.end())
                        throw std::runtime_error("Widget request capability is unavailable");
                    result=admit(request);
                    if(result.value("accepted",false)){++view.revision;refresh(view);}
                } catch(const std::exception &error){result={{"accepted",false},{"message",error.what()}};}
                result["type"]="result";result["request_type"]=plan.at("requests")[0].at("type");
                plan=s.present(view,result);
                if(!plan.at("requests").empty())throw std::runtime_error("A widget result cannot submit another native command");
            }
            view.plan=std::move(plan);
        };
        auto &pending=s.pending[std::string(key)];
        while(!pending.empty()){auto event=std::move(pending.front());pending.pop_front();interact(event);}
        auto plan=s.present(view,{{"type","refresh"}});
        if(!plan.at("requests").empty())throw std::runtime_error("Widget refresh must only present observations");
        view.plan=std::move(plan);
        auto drawing=services;drawing.popup=[&](unsigned id){
            if(std::find(view.popups.begin(),view.popups.end(),id)==view.popups.end()) {
                if(view.popups.size()>=64)throw std::runtime_error("Widget popup inventory exceeds its budget");
                view.popups.push_back(id);
            }
        };
        drawing.measurement=[&](std::string_view id,const Json &value) {
            if(view.measurements.size()>=64 && !view.measurements.contains(id))throw std::runtime_error("Widget measurements exceed their budget");
            view.measurements[std::string(id)]=value;
            if(services.measurement)services.measurement(id,value);
        };
        view.measurements=Json::object();drawn=true;auto event=draw_immediate_plan(view.plan,key,drawing);
        if(!event.empty())interact(event);
        s.faults.erase(std::string(key));s.summarize_faults();return true;
    } catch(const std::exception &error) {
        const auto identity=std::string(key);const auto prior=s.faults.find(identity);
        if(prior==s.faults.end() || prior->second!=error.what())SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,"Interface widgets (%s): %s",identity.c_str(),error.what());
        s.faults[identity]=error.what();s.summarize_faults();
        if(!drawn && found!=s.views.end()) {
            auto &view=found->second;view.seen=true;auto retained=services;view.measurements=Json::object();
            retained.popup=[&](unsigned id){
                if(std::find(view.popups.begin(),view.popups.end(),id)==view.popups.end()) {
                    if(view.popups.size()>=64)throw std::runtime_error("Widget popup inventory exceeds its budget");view.popups.push_back(id);
                }
            };
            retained.measurement=[&](std::string_view id,const Json &value){
                if(view.measurements.size()>=64 && !view.measurements.contains(id))throw std::runtime_error("Widget measurements exceed their budget");
                view.measurements[std::string(id)]=value;
            };
            // Retain the last valid picture. Faulted presenter input is ignored
            // until it recovers or a valid package reload replaces its VM.
            try{(void)draw_immediate_plan(view.plan,key,retained);}catch(...){close_popups(view.popups);}
        }
        return true;
    }
}
void ImmediateHost::enqueue(std::string_view key,Json event) {
    validate_json(event,32768);auto &pending=state_->pending[std::string(key)];
    if(pending.size()>=64)throw std::runtime_error("Widget input queue exceeds its budget");
    pending.push_back(std::move(event));
}
Json ImmediateHost::output(std::string_view key) const {
    const auto view=state_->views.find(key);
    if(view==state_->views.end())return Json::object();
    auto result=view->second.plan.value("output",Json::object());result["metrics"]=view->second.measurements;return result;
}
std::unique_ptr<ImmediateHost> ImmediateHost::stage(Package package) const {
    auto replacement=std::make_unique<ImmediateHost>(std::move(package));
    auto &candidate=*replacement->state_;candidate.next_epoch=state_->next_epoch;
    for(const auto &[key,view]:state_->views)if(candidate.package.immediate.contains(candidate.entry(view.role)))
        candidate.views.emplace(key,candidate.make_view(view.role,view.observed,candidate.next_epoch++));
    return replacement;
}
void ImmediateHost::clear(){for(const auto &[key,view]:state_->views)close_popups(view.popups);state_->views.clear();state_->pending.clear();state_->faults.clear();state_->fault.clear();}
const std::string &ImmediateHost::error() const{return state_->fault;}
} // namespace curved::interface_ui
