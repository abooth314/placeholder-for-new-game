#pragma once
#include "immediate.hpp"
#include <memory>

namespace curved::interface_ui {
class ImmediateHost {
  public:
    using Observe=std::function<Json()>;
    using Admit=std::function<Json(const Json &)>;
    explicit ImmediateHost(Package package);
    ~ImmediateHost();
    bool frame(std::string_view key,std::string_view role,Observe observe,Admit admit,const ImmediateServices &services);
    void enqueue(std::string_view key,Json event);
    Json output(std::string_view key) const;
    void begin_frame();
    std::unique_ptr<ImmediateHost> stage(Package package) const;
    void clear();
    const std::string &error() const;
  private:
    struct State;
    std::unique_ptr<State> state_;
};
} // namespace curved::interface_ui
