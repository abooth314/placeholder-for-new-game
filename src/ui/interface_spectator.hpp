#pragma once
namespace curved {
class AppRuntime;class World;class Input;struct Settings;struct UiState;struct SpectatorHud;
SpectatorHud draw_content_spectator_hud(AppRuntime &,UiState &,const World &,Settings &,const Input &,bool offer_selection=true);
}
