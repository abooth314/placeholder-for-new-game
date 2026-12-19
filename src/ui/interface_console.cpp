#include "ui/interface_console.hpp"
#include "ui/content_interface.hpp"
#include "ui/interface/immediate.hpp"
#include "ui/ref_id.hpp"
#include <SDL3/SDL_stdinc.h>
#include <imgui.h>
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace curved {
ConsoleResult draw_content_console(ContentInterface &interface,ConsoleOverlay &console,World *world,Handle selected,const ConsolePolicy &policy) {
    using Json=nlohmann::json;
    ConsoleResult result{};
    const bool focus=std::exchange(console.focus,false);
    const auto observe=[&] {
        auto view=Json{{"capabilities",Json::array({"console.draft","console.submit","console.close"})},
            {"open",console.open},{"focus",focus},{"has_world",world!=nullptr},{"draft",console.command},
            {"maximum",sizeof(console.command)-1},{"lines",console.buffer.lines},{"target",nullptr},
            {"suggestions",console.command[0]?console_suggestions(world,console.command,selected,policy):std::vector<std::string>{}}};
        if(const auto target=world?world->object(selected):std::nullopt)
            view["target"]={{"name",target->name},{"ref",format_ref_id(target->handle.ref)}};
        return view;
    };
    const auto admit=[&](const Json &request) {
        const auto type=request.at("type").get<std::string>();
        if(type=="console.close")console.set_open(false);
        else {
            const auto text=request.at("text").get<std::string>();
            if(text.size()>=sizeof(console.command) || text.find('\0')!=std::string::npos)
                throw std::runtime_error("Console editor text exceeds its bounds");
            if(type=="console.draft") {
                if(request.contains("focus") && !request.at("focus").is_boolean())throw std::runtime_error("Invalid console editor focus request");
                SDL_strlcpy(console.command,text.c_str(),sizeof(console.command));
                console.focus=request.value("focus",false);
            } else if(type=="console.submit") {
                result=console.buffer.submit(world,text,selected,policy);
                if(world && result.selection_changed)console.select_target(*world,result.selection);
                console.command[0]='\0';console.set_open(!result.close);
            } else throw std::runtime_error("Unknown console service request");
        }
        return Json{{"accepted",true},{"message",""}};
    };
    interface_ui::ImmediateServices services;
    services.editors["commands"]=[&](ImGuiInputTextCallbackData *data) {
        if(data->EventFlag==ImGuiInputTextFlags_CallbackHistory) {
            const auto recalled=console.buffer.recall(data->EventKey==ImGuiKey_UpArrow?-1:1);
            data->DeleteChars(0,data->BufTextLen);data->InsertChars(0,recalled.c_str());
        } else if(data->EventFlag==ImGuiInputTextFlags_CallbackCompletion) {
            const auto choices=console_suggestions(world,data->Buf,selected,policy);
            if(!choices.empty()) {
                auto prefix=choices.front();
                for(const auto &choice:choices) {
                    std::size_t length=0;while(length<prefix.size() && length<choice.size() && prefix[length]==choice[length])++length;
                    prefix.resize(length);
                }
                if(prefix.size()>static_cast<std::size_t>(data->BufTextLen)){data->DeleteChars(0,data->BufTextLen);data->InsertChars(0,prefix.c_str());}
            }
        }
        return 0;
    };
    interface.widgets("console","console",observe,admit,services);
    return result;
}
} // namespace curved
