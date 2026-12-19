#include "ui/team_chat.hpp"
#include "ui/content_interface.hpp"
#include "sim/limits.hpp"
#include <stdexcept>
#include <utility>

namespace curved {
namespace {
const char *chat_result_name(ChatSendResult result) {
    switch(result) {
    case ChatSendResult::NoSpeaker:return "no_speaker";
    case ChatSendResult::TooLong:return "too_long";
    case ChatSendResult::InvalidText:return "invalid_text";
    case ChatSendResult::Cooldown:return "cooldown";
    case ChatSendResult::Empty:return "empty";
    default:return "sent";
    }
}
}
void TeamChatOverlay::draw_content(ContentInterface &interface,World &world,const Input &input,int team,bool available,
    const std::function<ChatSendResult(std::string_view)> &submit,const char *hint) {
    using Json=nlohmann::json;
    if(open_ && (!available || !world.possessed()))close();
    if(!available || team<0)return;
    const bool focus=std::exchange(focus_,false);
    const auto observe=[&] {
        Json messages=Json::array();
        for(const auto &message:world.team_chat(team))
            messages.push_back({{"sender",message.sender},{"text",message.text},{"sequence",message.sequence},
                {"age_seconds",(world.stats().ticks-message.tick)*limits::step}});
        return Json{{"capabilities",Json::array({"chat.draft","chat.send","chat.close"})},
            {"open",open_},{"focus",focus},{"draft",draft_.data()},{"maximum",team_chat_text_limit},
            {"messages",std::move(messages)},{"error",chat_result_name(last_send_)},{"hint",hint?hint:""},
            {"binding",SDL_GetScancodeName(input.binding(Action::Chat))}};
    };
    const auto admit=[&](const Json &request) {
        const auto type=request.at("type").get<std::string>();
        if(type=="chat.close")close();
        else {
            if(!open_ || !available || !world.possessed())throw std::runtime_error("Team chat has no active speaker");
            const auto text=request.at("text").get<std::string>();
            if(text.size()>team_chat_text_limit || text.find('\0')!=std::string::npos)throw std::runtime_error("Team chat draft exceeds its bounds");
            if(type=="chat.draft") {
                SDL_strlcpy(draft_.data(),text.c_str(),draft_.size());last_send_=ChatSendResult::Sent;
            } else if(type=="chat.send") {
                SDL_strlcpy(draft_.data(),text.c_str(),draft_.size());
                last_send_=submit?submit(text):world.submit_team_chat(world.possessed(),text);
                const bool sent=last_send_==ChatSendResult::Sent || last_send_==ChatSendResult::Empty;
                if(sent)close();else focus_=true;
                return Json{{"accepted",sent},{"message",chat_result_name(last_send_)}};
            } else throw std::runtime_error("Unknown team chat service request");
        }
        return Json{{"accepted",true},{"message",""}};
    };
    interface.widgets("team-chat","chat",observe,admit);
}
} // namespace curved
