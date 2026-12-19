#pragma once
#include <memory>
#include <optional>
#include <string>
#include <vector>
struct SDL_Window;
namespace curved {
// Window-thread service. Presentation owns the button, draft and follow-up action.
class FilePicker {
  public:
    struct Result {std::string path,error;};
    struct Filter {std::string label,pattern;};
    void open(SDL_Window *,std::vector<Filter>);
    bool busy() const;
    std::optional<Result> poll();
  private:
    struct State;
    std::shared_ptr<State> state_;
};
}
