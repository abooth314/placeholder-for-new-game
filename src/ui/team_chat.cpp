#include "ui/team_chat.hpp"
#include <algorithm>
#include <imgui.h>

namespace curved {
namespace {
void draw_message(const TeamMessage &message) {
    ImGui::PushTextWrapPos(0);
    const auto line = message.sender + ": " + message.text;
    ImGui::TextUnformatted(line.c_str());
    ImGui::PopTextWrapPos();
}

const char *send_error(ChatSendResult result) {
    switch (result) {
    case ChatSendResult::NoSpeaker: return "Take control of a character to send team chat.";
    case ChatSendResult::TooLong: return "Team chat is limited to 160 bytes.";
    case ChatSendResult::InvalidText: return "Use printable text on a single line.";
    case ChatSendResult::Cooldown: return "Wait a moment before sending again.";
    default: return nullptr;
    }
}
} // namespace

float chat_reading_opacity(const ChatReading *reading) {
    if (!reading)
        return 0;
    const double age = std::chrono::duration<double>(std::chrono::steady_clock::now() - reading->received).count();
    return static_cast<float>(std::clamp((6. - age) / 1.6, 0., 1.));
}

void draw_chat_reading(const ChatReading &reading, float opacity) {
    const auto width = std::min(28 * ImGui::GetFontSize(), ImGui::GetIO().DisplaySize.x * .29f);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ImGui::TextColored({.75f, .88f, .81f, opacity}, "Chat · %s — %s", reading.sender.c_str(), reading.text.c_str());
    ImGui::PopTextWrapPos();
}

bool TeamChatOverlay::shortcut(const SDL_Event &event, const Input &input, bool available) {
    if (event.type != SDL_EVENT_KEY_DOWN || event.key.repeat || input.binding())
        return false;
    if (open_ && event.key.scancode == SDL_SCANCODE_ESCAPE) {
        close();
        return true;
    }
    const auto binding = input.binding(Action::Chat);
    if (open_ || !available ||
        (event.key.scancode != binding && !(binding == SDL_SCANCODE_RETURN &&
                                             event.key.scancode == SDL_SCANCODE_KP_ENTER)))
        return false;
    open_ = focus_ = true;
    return true;
}

void TeamChatOverlay::close() {
    if (!open_)
        return;
    open_ = focus_ = false;
    last_send_ = ChatSendResult::Sent;
    draft_[0] = '\0';
    shown_sequence_ = 0;
    ImGui::SetWindowFocus(nullptr);
}

void TeamChatOverlay::draw(World &world, const Input &input, int team, bool available,
                           const std::function<ChatSendResult(std::string_view)> &submit, const char *hint) {
    if (open_ && (!available || !world.possessed()))
        close();
    if (!available || team < 0)
        return;
    const auto messages = world.team_chat(team);
    constexpr std::uint64_t linger_ticks = 13 * 30;
    const auto last = messages.empty() ? 0 : messages.back().sequence;
    const bool fresh_chat = !messages.empty() && world.stats().ticks - messages.back().tick <= linger_ticks;
    if (!open_ && !fresh_chat)
        return;

    const auto display = ImGui::GetIO().DisplaySize;
    const float unit = ImGui::GetFontSize() / 17.f;
    const float width = std::min(395 * unit, display.x * .46f);
    constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                                       ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize;
    ImGui::SetNextWindowPos({16 * unit, display.y - 165 * unit}, ImGuiCond_Always, {0, 1});
    ImGui::SetNextWindowSize({width, 0});
    ImGui::SetNextWindowBgAlpha(open_ ? .93f : .78f);
    bool sent = false;
    if (open_ && focus_)
        ImGui::SetNextWindowFocus();
    if (ImGui::Begin("##team-chat", nullptr, flags | (open_ ? 0 : ImGuiWindowFlags_NoInputs |
                                                                ImGuiWindowFlags_NoFocusOnAppearing))) {
        if (open_) {
            ImGui::TextUnformatted("Team chat");
            if (ImGui::BeginChild("##history", {0, 114 * unit})) {
                for (const auto &message : messages)
                    draw_message(message);
                if ((shown_sequence_ != last || focus_) && !messages.empty())
                    ImGui::SetScrollHereY(1);
            }
            ImGui::EndChild();
            shown_sequence_ = last;
            if (focus_) {
                ImGui::SetKeyboardFocusHere();
                focus_ = false;
            }
            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputTextWithHint("##draft", hint ? hint : "Message your team", draft_.data(), draft_.size(),
                                         ImGuiInputTextFlags_EnterReturnsTrue)) {
                const std::string_view text(draft_.data());
                last_send_ = submit ? submit(text) : world.submit_team_chat(world.possessed(), text);
                sent = last_send_ == ChatSendResult::Sent || last_send_ == ChatSendResult::Empty;
                focus_ = !sent;
            } else if (ImGui::IsItemEdited())
                last_send_ = ChatSendResult::Sent;
            if (const auto reason = send_error(last_send_))
                ImGui::TextDisabled("%s", reason);
        } else if (fresh_chat) {
            ImGui::TextDisabled("%s  Team chat", SDL_GetScancodeName(input.binding(Action::Chat)));
            for (const auto &message : messages.last(std::min<std::size_t>(4, messages.size())))
                if (world.stats().ticks - message.tick <= linger_ticks)
                    draw_message(message);
        }
    }
    ImGui::End();
    if (sent)
        close();
}
} // namespace curved
