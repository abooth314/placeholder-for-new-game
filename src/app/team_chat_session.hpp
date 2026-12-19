#pragma once

#include <filesystem>
#include <memory>

namespace curved {
class World;

class TeamChatSession {
  public:
    TeamChatSession();
    ~TeamChatSession();
    void configure(const std::filesystem::path &manifest);
    void attach(World &world, const std::filesystem::path &profile);
    void advance(World &world);
    void finish();
    std::filesystem::path log_directory() const;

  private:
    struct State;
    std::unique_ptr<State> state_;
};
} // namespace curved
