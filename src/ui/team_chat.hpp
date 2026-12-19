#pragma once
#include "app/input.hpp"
#include "sim/world.hpp"
#include <array>
#include <functional>

namespace curved {
class ContentInterface;
float chat_reading_opacity(const ChatReading *reading);
void draw_chat_reading(const ChatReading &reading, float opacity);

class TeamChatOverlay {
  public:
    bool open() const { return open_; }
    bool shortcut(const SDL_Event &event, const Input &input, bool available);
    void close();
    void draw(World &world, const Input &input, int team, bool available,
              const std::function<ChatSendResult(std::string_view)> &submit = {}, const char *hint = nullptr);
    void draw_content(ContentInterface &,World &,const Input &,int team,bool available,
              const std::function<ChatSendResult(std::string_view)> &submit = {},const char *hint=nullptr);

  private:
    std::array<char, team_chat_text_limit + 1> draft_{};
    std::uint64_t shown_sequence_ = 0;
    ChatSendResult last_send_ = ChatSendResult::Sent;
    bool open_ = false, focus_ = false;
};
} // namespace curved
