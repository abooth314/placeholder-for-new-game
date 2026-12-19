#pragma once
#include "ui/console.hpp"
namespace curved {
class ContentInterface;
ConsoleResult draw_content_console(ContentInterface &,ConsoleOverlay &,World *,Handle,const ConsolePolicy &);
}
