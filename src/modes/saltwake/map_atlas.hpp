#pragma once
#include "world/terrain.hpp"

namespace curved::saltwake {
// A presentation raster of the existing native terrain, framed on the island.
class MapAtlas {
  public:
    explicit MapAtlas(const Terrain &);
    ~MapAtlas();
    MapAtlas(const MapAtlas &)=delete;
    MapAtlas &operator=(const MapAtlas &)=delete;
    unsigned texture() const {return texture_;}
  private:
    unsigned texture_=0;
};
}
