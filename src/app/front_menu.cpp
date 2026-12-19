#include "app/front_menu.hpp"
#include "app/content_front_menu.hpp"
#include "app/runtime.hpp"
#include "ui/content_interface.hpp"
#include "app/window_thread.hpp"
#include <SDL3/SDL_opengl.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>

namespace curved {
std::optional<FrontMenuSelection> choose_play_mode(AppRuntime &runtime,const FrontMenuOptions &options,
    std::span<const SessionDef> modes,ArenaModeLibrary &arena) {
    return choose_content_play_mode(runtime,options,modes,arena);
}
void show_battlefield_loading(AppRuntime &runtime,const std::string &name,const std::string &message) {
    if(window_flags(runtime.window()) & SDL_WINDOW_MINIMIZED)return;
    runtime.new_frame();ImGui::NewFrame();
    runtime.content_ui().frame("loading","loading",[&] {
        return nlohmann::json{{"capabilities",nlohmann::json::array()},
            {"loading",{{"label",name},{"message",message}}}};
    },[](const nlohmann::json &) {
        return nlohmann::json{{"accepted",false},{"message","Loading is observational"}};
    },1.f);
    ImGui::Render();int width=0,height=0;drawable_size(runtime.window(),&width,&height);
    glViewport(0,0,width,height);glClearColor(.04f,.07f,.05f,1);glClear(GL_COLOR_BUFFER_BIT);
    runtime.draw_content_ui();ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());runtime.swap();
    runtime.content_ui().dismiss();
}
} // namespace curved
