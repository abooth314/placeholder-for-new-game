#pragma once
namespace curved {
class World;class Renderer;class Input;class AppRuntime;class Audio;
struct UiState;struct Camera;struct CameraRig;
void draw_content_native_inspector(UiState &,World &,const Renderer &,const Camera &,CameraRig &,const Input &,AppRuntime &,float top,double frame_ms);
void draw_content_diplomacy(UiState &,World &,Audio &,AppRuntime &);
void draw_content_field_guide(UiState &,const Input &,AppRuntime &);
}
