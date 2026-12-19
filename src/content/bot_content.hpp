#pragma once
#include <memory>

namespace curved {
struct Catalog;
class PackInputs;
class Terrain;
class ActorControlSource;
namespace bots { struct Package; }

// Prepared within the ordinary catalog transaction. No script identities or
// entry paths cross into the native World or its physical control interface.
void prepare_bot_content(Catalog &, PackInputs &);
std::shared_ptr<ActorControlSource> make_scripted_controls(const Catalog &, const Terrain &);
} // namespace curved
