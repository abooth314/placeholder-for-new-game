// Regular depth fields, independent fixed-grid topology. No source mesh/UV/image.
const LandscapeTable<std::uint16_t,1742023> surface_depths{"cinderlock/terrain_grids/surface_depths"};
const LandscapeTable<std::uint8_t,1742023> surface_paint{"cinderlock/terrain_grids/surface_paint"};
const LandscapeTable<std::uint8_t,1487106> surface_cells{"cinderlock/terrain_grids/surface_cells"};
const LandscapeTable<TerrainSurfacePaint,9> surface_palette{"cinderlock/terrain_grids/surface_palette"};
const LandscapeTable<GridDescriptor,15126> surface_descriptors{"cinderlock/terrain_grids/surface_descriptors"};
const LandscapeTable<std::uint16_t,225423> floor_depths{"cinderlock/terrain_grids/floor_depths"};
const LandscapeTable<FloorTile,207> floor_tiles{"cinderlock/terrain_grids/floor_tiles"};
constexpr int floor_tx0=14,floor_ty0=-2,floor_nx=21,floor_ny=21;
const LandscapeTable<int,441> floor_lookup{"cinderlock/terrain_grids/floor_lookup"};
