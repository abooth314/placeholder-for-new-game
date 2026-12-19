#include "world/landscape_data.hpp"
#include "content/catalog.hpp"
#include "content/pack_inputs.hpp"
#include "world/terrain.hpp"
#include <algorithm>
#include <bit>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <nlohmann/json.hpp>
#include <set>

namespace curved {
namespace {
using Json = nlohmann::json;
constexpr std::size_t attachment_limit = 32 * 1024 * 1024, total_limit = 96 * 1024 * 1024;
thread_local std::shared_ptr<const LandscapeContent> evaluation_content;
thread_local bool authoring = false;
using SchemaKey = std::pair<std::string,std::type_index>;
auto &schemas() {
    static std::map<SchemaKey,void (*)(std::string_view)> values;
    return values;
}
auto &schemas_mutex() { static std::mutex value; return value; }
auto &authors() {
    static std::map<std::string,std::function<std::vector<LandscapeValue>()>> values;
    return values;
}
void validate_schemas(const LandscapeContent &content) {
    std::map<SchemaKey,void (*)(std::string_view)> selected;
    { std::lock_guard lock(schemas_mutex()); selected = schemas(); }
    for (const auto &[key, validate] : selected) if (content.tables.contains(key.first)) {
        try { validate(key.first); }
        catch(const std::exception &e) { throw std::runtime_error(key.first+": "+e.what()); }
    }
}
[[noreturn]] void invalid(std::string_view why) { throw std::runtime_error("Landscape: " + std::string(why)); }
Json parse(std::string_view bytes, unsigned max_depth = 16) {
    std::size_t values = 0;
    std::vector<std::set<std::string>> object_keys;
    return Json::parse(bytes, [&](int depth, Json::parse_event_t event, Json &value) {
        if (depth > int(max_depth) || ++values > 8000000) invalid("JSON nesting/value budget exceeded");
        if (event == Json::parse_event_t::object_start) object_keys.emplace_back();
        else if (event == Json::parse_event_t::object_end) object_keys.pop_back();
        else if (event == Json::parse_event_t::key &&
                 !object_keys.back().insert(value.get<std::string>()).second)
            invalid("duplicate JSON key " + value.get<std::string>());
        return true;
    });
}
void module_shape(const Json &module) {
    if (!module.is_object() || module.at("schema") != 1) invalid("unsupported module schema");
    for (const auto &[key,value] : module.items()) {
        (void)value;
        if (key != "schema" && key != "attachments" && key != "definitions" && key != "layouts" &&
            key != "required_visuals" && key != "required_units" && key != "required_attacks" && key != "required_tables")
            invalid("unknown module key " + key);
    }
}
struct Reader {
    std::string_view bytes;
    std::size_t offset = 0;
    std::string_view take(std::size_t n) {
        if (n > bytes.size() - offset) invalid("truncated attachment");
        const auto result = bytes.substr(offset, n); offset += n; return result;
    }
    std::uint32_t integer(unsigned n) {
        const auto value = take(n); std::uint32_t result = 0;
        for (unsigned i = 0; i < n; ++i) result |= std::uint32_t(static_cast<unsigned char>(value[i])) << (8 * i);
        return result;
    }
};
LandscapeValue record(const Json &j, unsigned depth, std::size_t &count) {
    if (++count > 4000000 || depth > 12) invalid("record budget exceeded");
    LandscapeValue value;
    if (j.is_boolean()) value.number = j.get<bool>() ? 1 : 0;
    else if (j.is_number()) {
        value.number = j.get<double>();
        if (!std::isfinite(value.number)) invalid("nonfinite record scalar");
    } else if (j.is_string()) {
        value.kind = LandscapeValue::Kind::String; value.string = j.get<std::string>();
        if (value.string.size() > 512 || value.string.find('\0') != std::string::npos) invalid("invalid record string");
    } else if (j.is_array()) {
        value.kind = LandscapeValue::Kind::Array; value.array.reserve(j.size());
        for (const auto &v : j) value.array.push_back(record(v, depth + 1, count));
    } else invalid("records require scalars, strings and arrays");
    return value;
}
void attachment(LandscapeContent &content, std::string_view bytes, bool replace, std::set<std::string> &declared) {
    Reader reader{bytes};
    if (reader.take(4) != "CWL1") invalid("unsupported attachment version");
    const auto tables = reader.integer(4);
    if (!tables || tables > 1024) invalid("table count outside budget");
    for (unsigned i = 0; i < tables; ++i) {
        LandscapeTableStorage table;
        const auto name_size = reader.integer(2);
        if (!name_size || name_size > 192) invalid("invalid table identity");
        table.id = reader.take(name_size);
        if (table.id.find('/') == std::string::npos || table.id.find("..") != std::string::npos) invalid("invalid table identity");
        if(!declared.insert(table.id).second)invalid("duplicate table within pack " + table.id);
        table.scalar = reader.integer(1); const auto rank = reader.integer(1);
        table.rows = reader.integer(4); const auto payload = reader.integer(4);
        if (table.scalar > 6 || rank > 4 || !table.rows || table.rows > 2000000 || payload > attachment_limit)
            invalid("table shape outside budget");
        std::size_t scalars = table.rows;
        for (unsigned d = 0; d < rank; ++d) {
            const auto size = reader.integer(4);
            if (!size || size > 16384 || scalars > 8000000 / size) invalid("table dimensions outside budget");
            scalars *= size;
        }
        const auto data = reader.take(payload);
        if (table.scalar) {
            constexpr std::array<unsigned, 7> widths{0, 1, 2, 2, 4, 4, 8};
            if (payload != scalars * widths[table.scalar]) invalid("numeric payload length mismatch");
            table.bytes.resize(data.size()); std::memcpy(table.bytes.data(), data.data(), data.size());
            std::size_t cursor = 0;
            while (cursor < table.bytes.size())
                if (!std::isfinite(landscape_detail::scalar(table, cursor))) invalid("nonfinite numeric attachment");
        } else {
            if (rank) invalid("record table rank must be zero");
            const auto parsed = parse(data);
            if (!parsed.is_array() || parsed.size() != table.rows) invalid("record row count mismatch");
            std::size_t count = 0;
            for (const auto &row : parsed) table.records.push_back(record(row, 0, count));
        }
        const auto existing = content.tables.find(table.id);
        if (existing != content.tables.end() && !replace) invalid("duplicate table " + table.id);
        content.tables.insert_or_assign(table.id, std::move(table));
    }
    if (reader.offset != bytes.size()) invalid("trailing attachment bytes");
}
template<class F> auto retained(F field, const std::shared_ptr<const LandscapeContent> &content) {
    const bool authored = landscape_authoring();
    return [field = std::move(field), content, authored](auto... args) {
        // A retained callback already running inside its exact, immutable
        // catalog frame can borrow it. Avoid touching a shared reference
        // counter at every sample along each ray. Preserve authoring scopes.
        if (!authored && evaluation_content.get() == content.get())
            return field(args...);
        LandscapeEvaluation scope(content);
        if (authored) {
            LandscapeAuthoring author;
            return field(args...);
        }
        return field(args...);
    };
}
void read_module(LandscapeContent &content, const PackSource &source, PackInputs &inputs, std::size_t &selected) {
    const auto bytes = inputs.read_optional(source, "modules/landscape.json", 256 * 1024);
    if (!bytes) return;
    const auto module = parse(*bytes); module_shape(module);
    if (module.at("schema") != 1 || !module.value("attachments", Json::array()).is_array()) invalid("invalid module schema");
    const auto files = module.value("attachments", Json::array());
    if (files.size() > 128) invalid("attachment inventory exceeds budget");
    std::set<std::string> declared;
    for (const auto &file : files) {
        if (landscape_authoring() && file.get<std::string>().starts_with("landscape/generated-controls")) continue;
        const auto data = inputs.read_required(source, file.get<std::string>(), attachment_limit);
        if (selected > total_limit - data.size()) invalid("aggregate attachment budget exceeded");
        selected += data.size();
        try { attachment(content, data, source.replace, declared); }
        catch(const std::exception &e) { throw std::runtime_error(source.id+"/"+file.get<std::string>()+": "+e.what()); }
    }
}
void layouts(Catalog &catalog, const Json &module, bool replace) {
    const auto definitions = module.value("layouts", Json::array());
    if (!definitions.is_array() || definitions.size() > 12) invalid("layout inventory exceeds budget");
    std::set<std::string> declared;
    for (const auto &definition : definitions) {
        const std::string id = definition.at("map");
        if(!declared.insert(id).second)invalid("duplicate layout within pack " + id);
        const auto found = std::ranges::find(catalog.maps, id, &MapRecipe::id);
        if (found == catalog.maps.end()) invalid("layout references unknown map " + id);
        if(found->geometry==h3::Geometry::Spherical)invalid("Fermi grid layout requires a hyperbolic or flat map");
        if (found->layout && !replace) invalid("duplicate layout " + id);
        if(definition.contains("curvature_radius")) {
            const double radius=definition.at("curvature_radius");
            if(!std::isfinite(radius)||radius<4||radius>1024)invalid("layout curvature outside native range");
            found->curvature_radius=radius;
        }
        if(definition.contains("radius")) {
            const double radius=definition.at("radius");
            if(!std::isfinite(radius)||radius<1||radius>4096)invalid("layout radius outside native range");
            found->radius=radius;
        }
        if(found->area_scale!=1)invalid("Fermi grid layouts require unit area scale");
        const auto &grid = definition.at("grid");
        const unsigned columns = grid.at("columns"), rows = grid.at("rows");
        const double east = grid.at("east"), north = grid.at("north"), de = grid.at("east_step"), dn = grid.at("north_step");
        if (columns < 2 || columns > 1025 || rows < 2 || rows > 1025 || columns * rows > 80000 ||
            !std::isfinite(east + north + de + dn) || de < .001 || dn < .001)
            invalid("invalid native Fermi layout grid");
        const auto content = catalog.landscape_content;
        const auto field = [&](const char *key, double fallback, bool nearest = false) -> TerrainLayout::Field {
            if (!definition.contains(key)) return [fallback](double, double) { return fallback; };
            const std::string table = definition.at(key);
            const auto source = content->tables.find(table);
            if (source == content->tables.end() || source->second.rows != std::size_t(columns) * rows || !source->second.scalar)
                invalid("layout grid table shape mismatch " + table);
            // Decode once while the candidate is still transactional.
            const auto &values = LandscapeTable<double>::evaluate(table);
            const auto *samples = &values;
            return [content, samples, columns, rows, east, north, de, dn, nearest](double e, double n) {
                const auto u = std::clamp((e - east) / de, 0., double(columns - 1));
                const auto v = std::clamp((n - north) / dn, 0., double(rows - 1));
                if (nearest) return (*samples)[std::size_t(std::lround(v)) * columns + std::size_t(std::lround(u))];
                const auto x = std::min(unsigned(u), columns - 2), y = std::min(unsigned(v), rows - 2);
                const auto at = [&](unsigned a, unsigned b) { return (*samples)[std::size_t(b) * columns + a]; };
                return std::lerp(std::lerp(at(x,y), at(x+1,y), u-x), std::lerp(at(x,y+1), at(x+1,y+1), u-x), v-y);
            };
        };
        TerrainLayout layout{};
        layout.height = field("height", 0); layout.trail = field("trail", 0);
        layout.water_region = field("water_region", 0, true);
        layout.water_elevation = field("water_elevation", found->water_level.value_or(.18));
        layout.shallow_depth = field("shallow_depth", 0);
        layout.homes = found->home_sites;
        FermiStrip strip{[](double) { return 0.; }, {}, {}};
        // Authored samples and native navigation knots have separate roles.
        // A 2x2/3x3 data grid otherwise has no connected interior after the
        // physical boundary margin. Retain every authored knot and subdivide
        // its intervals until each axis has at least five native knots.
        const auto axis=[](unsigned count,double start,double step) {
            std::vector<double> result;
            const unsigned intervals=count-1;
            const unsigned divisions=std::max(1u,(4u+intervals-1u)/intervals);
            result.reserve(intervals*divisions+1);
            for(unsigned i=0;i<intervals;++i)
                for(unsigned part=0;part<divisions;++part)
                    result.push_back(start+i*step+part*(step/divisions));
            result.push_back(start+intervals*step);
            return result;
        };
        strip.east=axis(columns,east,de);strip.north=axis(rows,north,dn);
        if(strip.east.size()*strip.north.size()>80000)invalid("native layout knot budget exceeded");
        layout.strip = std::move(strip);
        found->layout = std::move(layout);
        found->landscape_placements.clear();
        const auto placements = definition.value("placements", Json::array());
        if (!placements.is_array() || placements.size() > 8192) invalid("placement budget exceeded");
        for (const auto &p : placements) {
            LandscapePlacement value;
            value.visual = p.at("visual"); value.name = p.value("name", value.visual);
            value.site = p.at("site").get<std::array<double,3>>();
            value.yaw = p.value("yaw", 0.); value.scale = p.value("scale", 1.);
            value.faction = p.value("faction", -1); value.enabled = p.value("enabled", true);
            value.snap_to_ground = p.value("snap_to_ground", false);
            if (!catalog.visuals.contains(value.visual) || value.name.size() > 192 ||
                value.faction < -1 || value.faction >= int(catalog.factions.size()) ||
                !std::isfinite(value.site[0] + value.site[1] + value.site[2] + value.yaw + value.scale) ||
                value.scale < .01 || value.scale > 4.) invalid("invalid or unresolved native placement");
            found->landscape_placements.push_back(std::move(value));
        }
        *found = retain_landscape(std::move(*found));
    }
}
} // namespace

namespace landscape_detail {
double scalar(const LandscapeTableStorage &table, std::size_t &offset) {
    constexpr std::array<unsigned, 7> widths{0, 1, 2, 2, 4, 4, 8};
    if (table.scalar == 0 || table.scalar > 6) invalid("invalid numeric scalar type");
    const auto width = widths[table.scalar];
    if (offset > table.bytes.size() || width > table.bytes.size() - offset) invalid("numeric shape mismatch");
    std::uint64_t value = 0;
    for (unsigned i = 0; i < width; ++i) value |= std::uint64_t(std::to_integer<unsigned char>(table.bytes[offset++])) << (8 * i);
    switch (table.scalar) {
    case 1: case 2: return double(value);
    case 3: return std::bit_cast<std::int16_t>(std::uint16_t(value));
    case 4: return std::bit_cast<std::int32_t>(std::uint32_t(value));
    case 5: return std::bit_cast<float>(std::uint32_t(value));
    default: return std::bit_cast<double>(value);
    }
}
} // namespace landscape_detail

void register_landscape_schema(std::string_view id, std::type_index type, void (*validate)(std::string_view)) {
    std::lock_guard lock(schemas_mutex());
    schemas().try_emplace(SchemaKey{std::string(id),type},validate);
}
void register_landscape_author(std::string_view id, std::function<std::vector<LandscapeValue>()> build) {
    std::lock_guard lock(schemas_mutex()); authors().try_emplace(std::string(id),std::move(build));
}
std::map<std::string,std::vector<LandscapeValue>> author_landscape_tables() {
    if (!landscape_authoring()) invalid("numeric authoring requires an explicit export scope");
    std::map<std::string,std::function<std::vector<LandscapeValue>()>> selected;
    { std::lock_guard lock(schemas_mutex()); selected=authors(); }
    std::map<std::string,std::vector<LandscapeValue>> result;
    for(const auto &[id,build]:selected)result.emplace(id,build());
    return result;
}

std::vector<std::string> landscape_definition_files(const PackSource &source, PackInputs &inputs) {
    const auto bytes = inputs.read_optional(source, "modules/landscape.json", 256 * 1024);
    if (!bytes) return {};
    const auto module = parse(*bytes); module_shape(module);
    if (module.at("schema") != 1) invalid("unsupported module version");
    auto files = module.value("definitions", std::vector<std::string>{});
    if (files.size() > 128) invalid("definition file inventory exceeds budget");
    if (landscape_authoring()) std::erase_if(files,[](const auto &file){
        return file.starts_with("landscape/generated-art-")||file=="landscape/arsenal.json";
    });
    return files;
}
bool landscape_authoring() { return authoring; }
LandscapeAuthoring::LandscapeAuthoring() : previous_(authoring) { authoring = true; }
LandscapeAuthoring::~LandscapeAuthoring() { authoring = previous_; }

void prepare_landscape_content(Catalog &catalog, PackInputs &inputs) {
    auto content = std::make_shared<LandscapeContent>();
    std::size_t selected = 0;
    for (const auto &source : catalog.pack_sources) read_module(*content, source, inputs, selected);
    catalog.landscape_content = std::move(content);
    LandscapeEvaluation scope(catalog.landscape_content);
    validate_schemas(*catalog.landscape_content);
    for (const auto &source : catalog.pack_sources) {
        const auto bytes = inputs.read_optional(source, "modules/landscape.json", 256 * 1024);
        if (!bytes) continue;
        const auto module = parse(*bytes);
        layouts(catalog, module, source.replace);
        if (landscape_authoring()) continue;
        const auto references = [&](const char *key, const auto &definitions) {
            const auto ids = module.value(key, std::vector<std::string>{});
            if (ids.size() > 512) invalid("required reference inventory exceeds budget");
            for (const auto &id : ids) if (!definitions.contains(id)) invalid("unresolved prepared reference " + id);
        };
        references("required_visuals",catalog.visuals); references("required_units",catalog.units); references("required_attacks",catalog.attacks);
        references("required_tables",catalog.landscape_content->tables);
    }
}

std::shared_ptr<const LandscapeContent> default_landscape_content() {
    // Compatibility for existing native tools with no Catalog argument. Normal
    // session construction passes its actual prepared catalog explicitly.
    static const auto content = [] {
        auto result = std::make_shared<LandscapeContent>();
        std::vector<PackSource> sources;
        const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
        for (const auto name : {"core", "gulch", "valley"}) {
            const auto path = root / "assets" / name;
            if (std::filesystem::exists(path / "modules" / "landscape.json")) sources.push_back({name, path, false});
        }
        for (const auto name : {"coppermere", "cinderlock", "kilnwater", "tideglass", "stormglass", "saltwake"}) {
            auto path = root / "src" / "modes" / name / "content";
            if (std::filesystem::exists(path / "modules" / "landscape.json")) sources.push_back({name, path, false});
        }
        PackInputs inputs(sources); std::size_t selected = 0;
        for (const auto &source : sources) read_module(*result, source, inputs, selected);
        LandscapeEvaluation scope(result); validate_schemas(*result);
        return result;
    }();
    return content;
}
std::shared_ptr<const LandscapeContent> current_landscape_content() {
    return evaluation_content ? evaluation_content : default_landscape_content();
}
const LandscapeContent *current_landscape_identity() {
    return evaluation_content ? evaluation_content.get() : default_landscape_content().get();
}
LandscapeEvaluation::LandscapeEvaluation(std::shared_ptr<const LandscapeContent> content)
    : previous_(std::move(evaluation_content)) { evaluation_content = content ? std::move(content) : default_landscape_content(); }
LandscapeEvaluation::~LandscapeEvaluation() { evaluation_content = std::move(previous_); }

MapRecipe retain_landscape(MapRecipe recipe) {
    if (!recipe.layout) return recipe;
    auto &layout = *recipe.layout;
    const auto content = current_landscape_content();
    if (layout.landscape_content == content) return recipe;
    layout.landscape_content = content;
    const auto wrap = [&](auto &field) { if (field) field = retained(std::move(field), content); };
    wrap(layout.height); wrap(layout.trail); wrap(layout.shallow_depth); wrap(layout.water_region);
    wrap(layout.water_elevation); wrap(layout.fatigue_region); wrap(layout.ground_cover); wrap(layout.grass_cover);
    wrap(layout.inside_boundary); wrap(layout.ground_rim); wrap(layout.surface_detail); wrap(layout.surface_color);
    wrap(layout.surface_color_weight);
    if (layout.strip) wrap(layout.strip->center);
    if (layout.suspended_land) { wrap(layout.suspended_land->rim); wrap(layout.suspended_land->thickness); }
    return recipe;
}
MapRecipe evaluate_landscape(const Catalog &catalog, const std::function<MapRecipe()> &make) {
    LandscapeEvaluation scope(catalog.landscape_content); return retain_landscape(make());
}
MapRecipe evaluate_landscape(std::shared_ptr<const LandscapeContent> content, const std::function<MapRecipe()> &make) {
    LandscapeEvaluation scope(std::move(content)); return retain_landscape(make());
}
namespace {
Json landscape_json_record(const LandscapeValue &value) {
    if(value.kind==LandscapeValue::Kind::String)return value.string;
    if(value.kind==LandscapeValue::Kind::Number)return value.number;
    Json result=Json::array();for(const auto &child:value.array)result.push_back(landscape_json_record(child));return result;
}
void landscape_write(const std::filesystem::path &path,std::string_view data) {
    std::filesystem::create_directories(path.parent_path());std::ofstream stream(path,std::ios::binary);
    stream.write(data.data(),std::streamsize(data.size()));if(!stream)invalid("failed writing authored landscape output");
}
void landscape_integer(std::string &bytes,std::uint64_t value,unsigned width) {
    for(unsigned i=0;i<width;++i)bytes.push_back(char((value>>(8*i))&255));
}
}
void export_landscape_control_files(const std::filesystem::path &root) {
    if(!landscape_authoring())invalid("numeric export requires an explicit authoring scope");
    LandscapeEvaluation scope(default_landscape_content());
    std::map<std::string,std::string> archives;
    std::map<std::string,unsigned> counts;
    std::map<std::string,Json> inventories;
    for(const auto &[id,records]:author_landscape_tables()) {
        const auto mode=id.substr(0,id.find('/'));
        if(mode!="gulch"&&mode!="valley"&&mode!="cinderlock"&&mode!="coppermere"&&mode!="kilnwater"&&mode!="tideglass"&&mode!="stormglass"&&mode!="saltwake")invalid("unknown native landscape author");
        auto &archive=archives[mode];if(archive.empty()){archive="CWL1";landscape_integer(archive,0,4);}
        const auto data=landscape_json_record(LandscapeValue{LandscapeValue::Kind::Array,0,{},records}).dump();
        landscape_integer(archive,id.size(),2);archive+=id;landscape_integer(archive,0,1);landscape_integer(archive,0,1);
        landscape_integer(archive,records.size(),4);landscape_integer(archive,data.size(),4);archive+=data;++counts[mode];
        if(!inventories[mode].is_array())inventories[mode]=Json::array();
        inventories[mode].push_back({{"id",id},{"rows",records.size()},{"bytes",data.size()}});
    }
    for(auto &[mode,archive]:archives) {
        for(unsigned i=0;i<4;++i)archive[4+i]=char((counts[mode]>>(8*i))&255);
        const auto pack=(mode=="gulch"||mode=="valley")?root/"assets"/mode:root/"src/modes"/mode/"content";
        Json module;{std::ifstream stream(pack/"modules/landscape.json");stream>>module;}
        auto files=module.value("attachments",std::vector<std::string>{});
        if(std::ranges::find(files,"landscape/generated-controls.lnd")==files.end())files.push_back("landscape/generated-controls.lnd");
        module["attachments"]=files;module["required_tables"]=Json::array();
        for(const auto &item:inventories[mode])module["required_tables"].push_back(item.at("id"));
        landscape_write(pack/"landscape/generated-controls.lnd",archive);
        landscape_write(pack/"landscape/generated-controls.json",Json({{"schema",1},{"native_generated",true},{"attachment_bytes",archive.size()},{"tables",inventories[mode]}}).dump(2)+'\n');
        landscape_write(pack/"modules/landscape.json",module.dump(2)+'\n');

    }
    Json result={{"state","exported"},{"tables",counts},{"inventories",inventories}};
    landscape_write(root/"out/content-migration-20261118/landscape/native-control-export.json",result.dump(2)+'\n');
}
} // namespace curved
