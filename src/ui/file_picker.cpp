#include "ui/file_picker.hpp"
#include "app/window_thread.hpp"
#include <SDL3/SDL.h>
#include <mutex>
#include <stdexcept>
namespace curved {
struct FilePicker::State {
    std::mutex mutex;
    bool done=false;
    Result result;
    std::vector<Filter> filters;
    std::vector<SDL_DialogFileFilter> choices;
    static void SDLCALL receive(void *context,const char *const *files,int) {
        const std::unique_ptr<std::shared_ptr<State>> reference(static_cast<std::shared_ptr<State> *>(context));
        const auto state=*reference;const std::lock_guard lock(state->mutex);
        if(!files)state->result.error=SDL_GetError();else if(*files)state->result.path=*files;
        state->done=true;
    }
};
void FilePicker::open(SDL_Window *window,std::vector<Filter> filters) {
    if(state_)throw std::runtime_error("A native file chooser is already open");
    if(filters.empty() || filters.size()>8)throw std::runtime_error("Invalid file chooser filters");
    for(const auto &filter:filters)if(filter.label.empty() || filter.label.size()>80 || filter.pattern.empty() || filter.pattern.size()>64 ||
        filter.label.find('\0')!=std::string::npos || filter.pattern.find('\0')!=std::string::npos)throw std::runtime_error("Invalid file chooser filter");
    state_=std::make_shared<State>();
    state_->filters=std::move(filters);
    post_window_command([state=state_,window] {
        for(const auto &filter:state->filters)state->choices.push_back({filter.label.c_str(),filter.pattern.c_str()});
        SDL_ShowOpenFileDialog(State::receive,new std::shared_ptr<State>(state),window,state->choices.data(),static_cast<int>(state->choices.size()),nullptr,false);
    });
}
bool FilePicker::busy() const {return state_!=nullptr;}
std::optional<FilePicker::Result> FilePicker::poll() {
    if(!state_)return {};
    auto state=state_;const std::lock_guard lock(state->mutex);if(!state->done)return {};
    auto result=std::move(state->result);state_.reset();return result;
}
}
