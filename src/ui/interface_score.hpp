#pragma once
#include "ui/arena_score.hpp"
namespace curved {
class ContentInterface;
class AppRuntime;struct UiState;struct UiRequests;
UiRequests draw_content_arena_results(UiState &,const World &,AppRuntime &);
void draw_content_battle_score(ContentInterface &,const World &,bool paused,ImVec2 controls_end,float right_edge);
ArenaScoreRequest draw_content_arena_score(ContentInterface &,const World &,bool paused,ImVec2 controls_end,float right_edge,bool interactive);
}
