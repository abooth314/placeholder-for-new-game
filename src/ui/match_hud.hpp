#pragma once
namespace curved {
class PackMatchSession;
class World;
class Input;
class ContentInterface;
// Observes native objective state; Activate and pointer requests share the
// session's validated interaction entry.
void draw_pack_match_hud(ContentInterface &,PackMatchSession &, const World &, const Input &);
} // namespace curved
