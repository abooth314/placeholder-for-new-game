#include "content/visuals_content.hpp"
#include "content/catalog.hpp"
#include "content/pack_inputs.hpp"
#include "content/visual_icon.hpp"
#include "content/combat_content.hpp"
#include <algorithm>
#include <cmath>
#include <memory>
#include <nlohmann/json.hpp>
#include <set>
#include <stdexcept>

namespace curved {
namespace {
using nlohmann::json;
void fields(const json &j, std::initializer_list<std::string_view> names) {
    if (!j.is_object()) throw std::runtime_error("expected visual record");
    for (const auto &[key, value] : j.items()) {
        (void)value;
        if (std::find(names.begin(), names.end(), key) == names.end())
            throw std::runtime_error("unknown visual field " + key);
    }
}
json parse(const std::string &source) {
    std::vector<std::set<std::string>> keys;
    return json::parse(source, [&](int, json::parse_event_t event, json &value) {
        if (event == json::parse_event_t::object_start) keys.emplace_back();
        else if (event == json::parse_event_t::object_end) keys.pop_back();
        else if (event == json::parse_event_t::key && !keys.back().insert(value.get<std::string>()).second)
            throw std::runtime_error("duplicate visual JSON key " + value.get<std::string>());
        return true;
    });
}
std::string id(const json &j) {
    const auto value = j.get<std::string>();
    const auto colon = value.find(':');
    if (value.empty() || value.size() > 128 || colon == 0 || colon == std::string::npos || colon + 1 == value.size() ||
        value.find(':', colon + 1) != std::string::npos || value.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_:-") != std::string::npos)
        throw std::runtime_error("invalid visual ID " + value);
    return value;
}
double number(const json &j, double low, double high) {
    if (!j.is_number()) throw std::runtime_error("expected visual number");
    const double value = j.get<double>();
    if (!std::isfinite(value) || value < low || value > high) throw std::runtime_error("visual number outside bound");
    return value;
}
unsigned integer(const json &j, unsigned low, unsigned high) {
    if (!j.is_number_integer()) throw std::runtime_error("expected visual integer");
    return static_cast<unsigned>(number(j, low, high));
}
VisualScalar scalar(const json &j) {
    return prepare_visual_scalar(j.is_number() ? j.dump() : j.get<std::string>());
}
std::array<VisualScalar, 3> triple(const json &j) {
    if (!j.is_array() || j.size() != 3) throw std::runtime_error("expected visual triple");
    return {scalar(j[0]), scalar(j[1]), scalar(j[2])};
}
std::array<double, 3> pose_triple(const json &j, double bound) {
    if (!j.is_array() || j.size() != 3) throw std::runtime_error("expected pose triple");
    return {number(j[0], -bound, bound), number(j[1], -bound, bound), number(j[2], -bound, bound)};
}
GestureHand hand(const json &j) {
    fields(j, {"offset", "rotation"});
    return {pose_triple(j.at("offset"), 2), pose_triple(j.at("rotation"), 3.2)};
}
GesturePose pose(const json &j) {
    fields(j, {"right", "left", "torso"});
    const auto torso = pose_triple(j.at("torso"), 1.6);
    return {hand(j.at("right")), hand(j.at("left")), torso[0], torso[1], torso[2]};
}
VisualOp operation(const json &j) {
    fields(j, {"op", "repeat", "a", "b", "color", "radius", "y", "size", "width", "rotation", "sides", "inner", "outer",
        "spokes", "spark_rise", "spark_color", "visual", "facing", "rim", "spark_rim", "ground", "tail_fraction"});
    VisualOp out;
    const auto name = j.at("op").get<std::string>();
    const std::map<std::string, VisualOpKind> kinds{{"ring",VisualOpKind::Ring}, {"rays",VisualOpKind::Rays},
        {"particle",VisualOpKind::Particle}, {"stroke",VisualOpKind::Stroke}, {"cross",VisualOpKind::Cross},
        {"link",VisualOpKind::Link}, {"surface",VisualOpKind::Surface}};
    const auto kind = kinds.find(name);
    if (kind == kinds.end()) throw std::runtime_error("unknown visual operation " + name);
    out.kind = kind->second;
    out.repeat = integer(j.value("repeat", json(1)), 1, 128);
    out.width = scalar(j.value("width", json(1)));
    out.size = scalar(j.value("size", json(.16)));
    out.sides = scalar(j.value("sides", json("if(low,10,16)")));
    out.radius = scalar(j.value("radius", json(.5)));
    out.y = scalar(j.value("y", json(0)));
    out.rotation = scalar(j.value("rotation", json(0)));
    out.inner = scalar(j.value("inner", json(.2)));
    out.outer = scalar(j.value("outer", json(.8)));
    out.spokes = scalar(j.value("spokes", json(0)));
    out.spark_rise = scalar(j.value("spark_rise", json(0)));
    out.tail_fraction = scalar(j.value("tail_fraction", json(0)));
    out.color = triple(j.value("color", json::array({1,1,1})));
    out.spark_color = triple(j.value("spark_color", json::array({1,1,1})));
    if (j.contains("a")) out.a = triple(j.at("a"));
    if (j.contains("b")) out.b = triple(j.at("b"));
    if (j.contains("visual")) out.visual = id(j.at("visual"));
    out.facing = j.value("facing", false); out.rim = j.value("rim", false);
    out.spark_rim = j.value("spark_rim", false); out.ground = j.value("ground", false);
    return out;
}
std::vector<VisualOp> operations(const json &j, bool glyph = false) {
    if (!j.is_array() || j.empty() || j.size() > 64) throw std::runtime_error("visual operation budget exceeded");
    std::vector<VisualOp> out;
    unsigned budget = 0;
    for (const auto &entry : j) {
        auto op = operation(entry);
        if (glyph && op.kind != VisualOpKind::Ring && op.kind != VisualOpKind::Stroke)
            throw std::runtime_error("rune glyph admits ring and stroke operations only");
        budget += op.repeat * (op.kind == VisualOpKind::Ring || op.kind == VisualOpKind::Rays || op.kind == VisualOpKind::Surface ? 128 : 2);
        if (budget > 4096U) throw std::runtime_error("visual expanded operation budget exceeded");
        out.push_back(std::move(op));
    }
    return out;
}
template<class T> void insert(std::map<std::string, T, std::less<>> &book, const std::string &key, T value, bool replace) {
    if (book.contains(key) && !replace) throw std::runtime_error("duplicate visual definition " + key);
    book.insert_or_assign(key, std::move(value));
}
void definitions(VisualsContent &out, const json &j, bool replace) {
    fields(j, {"schema", "effects", "gestures", "bindings", "runes", "projections"});
    if (j.at("schema") != 1) throw std::runtime_error("unsupported visual schema");
    const auto collection = [&](const char *key, auto read) {
        if (!j.contains(key)) return;
        const auto &rows = j.at(key);
        if (!rows.is_array() || rows.size() > 256) throw std::runtime_error("visual collection budget exceeded");
        for (const auto &row : rows) {
            const auto key_id = id(row.at("id"));
            try { read(row, key_id); }
            catch (const std::exception &error) { throw std::runtime_error(key_id + ": " + error.what()); }
        }
    };
    collection("effects", [&](const json &row, const std::string &key) {
        fields(row, {"id", "envelope", "field", "operations"});
        SpellVisualRecipe effect{key, row.value("envelope", true), row.value("field", false), operations(row.at("operations"))};
        insert(out.effects, key, std::move(effect), replace);
    });
    collection("gestures", [&](const json &row, const std::string &key) {
        fields(row, {"id", "preparation", "release", "prepare_at", "release_at", "allow_staff_recovery"});
        GestureProfile profile{pose(row.at("preparation")), pose(row.at("release"))};
        profile.prepare_at = number(row.value("prepare_at", json(.24)), .05, .8);
        profile.release_at = number(row.value("release_at", json(.58)), profile.prepare_at + .05, .95);
        profile.allow_staff_recovery = row.value("allow_staff_recovery", false);
        insert(out.gestures, key, std::move(profile), replace);
    });
    collection("bindings", [&](const json &row, const std::string &key) {
        fields(row, {"id", "cast", "impact", "gesture", "icon", "rune", "legacy_kind", "projection", "fallback"});
        VisualBinding b; b.id = key;
        if (row.contains("cast")) b.cast = id(row.at("cast"));
        if (row.contains("impact")) b.impact = id(row.at("impact"));
        if (row.contains("gesture")) b.gesture = id(row.at("gesture"));
        if (row.contains("icon")) b.icon = id(row.at("icon"));
        if (row.contains("rune")) b.rune = id(row.at("rune"));
        if (row.contains("projection")) b.projection = id(row.at("projection"));
        if (row.contains("fallback")) b.fallback = id(row.at("fallback"));
        if (row.contains("legacy_kind")) b.legacy_kind = integer(row.at("legacy_kind"), 1, 255);
        insert(out.bindings, key, std::move(b), replace);
    });
    collection("runes", [&](const json &row, const std::string &key) {
        fields(row, {"id", "blast_radius", "trigger_radius", "operations", "preview_rim", "preview_glyph", "invalid_rim",
            "invalid_glyph", "active_rim", "active_glyph", "blast_tuning", "trigger_tuning"});
        RuneGlyph glyph; glyph.id = key;
        glyph.blast_radius = number(row.value("blast_radius", json(4)), .1, 12);
        glyph.trigger_radius = number(row.value("trigger_radius", json(3)), .1, glyph.blast_radius);
        for (const auto &[name,target] : {std::pair{"blast_tuning",&glyph.blast_tuning},std::pair{"trigger_tuning",&glyph.trigger_tuning}}) {
            *target=row.value(name,std::string{});
            if (target->size()>80 || target->find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789._-")!=target->npos)
                throw std::runtime_error("invalid rune tuning reference");
        }
        glyph.operations = operations(row.at("operations"), true);
        const auto color = [&](const char *name, std::array<float,3> &target) {
            if (!row.contains(name)) return;
            const auto &value = row.at(name);
            if (!value.is_array() || value.size() != 3) throw std::runtime_error("invalid rune palette");
            for (int k = 0; k < 3; ++k) target[k] = static_cast<float>(number(value[k], 0, 1));
        };
        color("preview_rim", glyph.preview_rim); color("preview_glyph", glyph.preview_glyph);
        color("invalid_rim", glyph.invalid_rim); color("invalid_glyph", glyph.invalid_glyph);
        color("active_rim", glyph.active_rim); color("active_glyph", glyph.active_glyph);
        insert(out.runes, key, std::move(glyph), replace);
    });
    collection("projections", [&](const json &row, const std::string &key) {
        fields(row,{"id","anchor_height","strokes"});
        ProjectionRecipe projection;
        projection.anchor_height = number(row.value("anchor_height",json(0)),0,8);
        const auto &strokes = row.at("strokes");
        if (!strokes.is_array() || strokes.empty() || strokes.size()>32) throw std::runtime_error("projection stroke budget exceeded");
        for (const auto &stroke : strokes) {
            fields(stroke,{"type","points","color","width","closed","radius","minimum_width","segments"});
            ProjectionStroke line;
            const auto type=stroke.value("type",std::string{"polyline"});
            if (type=="circle") line.kind=ProjectionStroke::Kind::Circle;
            else if (type=="bezier") line.kind=ProjectionStroke::Kind::Bezier;
            else if (type!="polyline") throw std::runtime_error("unknown projection primitive");
            const auto &points=stroke.at("points"), &color=stroke.at("color");
            if (!points.is_array() || points.size()<(line.kind==ProjectionStroke::Kind::Circle ? 1U : 2U) || points.size()>64 ||
                (line.kind==ProjectionStroke::Kind::Circle && points.size()!=1) ||
                (line.kind==ProjectionStroke::Kind::Bezier && points.size()!=4) || !color.is_array() || color.size()!=4)
                throw std::runtime_error("invalid projection geometry");
            for (const auto &p : points) {
                if (!p.is_array() || p.size()!=2) throw std::runtime_error("invalid projection point");
                line.points.push_back({static_cast<float>(number(p[0],-64,64)),static_cast<float>(number(p[1],-64,64))});
            }
            for (int k=0;k<4;++k) line.color[k]=static_cast<float>(number(color[k],0,1));
            line.width=static_cast<float>(number(stroke.value("width",json(1)),.001,12));
            line.minimum_width=static_cast<float>(number(stroke.value("minimum_width",json(0)),0,12));
            line.radius=static_cast<float>(number(stroke.value("radius",json(0)),0,64));
            line.segments=integer(stroke.value("segments",json(24)),8,128);
            line.closed=stroke.value("closed",false); projection.strokes.push_back(std::move(line));
        }
        insert(out.projections,key,std::move(projection),replace);
    });
    if (out.effects.size() > 256 || out.bindings.size() > 256 || out.gestures.size() > 128 || out.runes.size() > 32 || out.projections.size()>128)
        throw std::runtime_error("combined visual content budget exceeded");
}
void validate(VisualsContent &out, const Catalog &catalog) {
    for (const auto &[key, b] : out.bindings) {
        const auto check = [&](const auto &book, const std::string &reference) {
            if (!reference.empty() && !book.contains(reference)) throw std::runtime_error(key + ": missing visual reference " + reference);
        };
        check(out.effects, b.cast); check(out.effects, b.impact); check(out.gestures, b.gesture);
        check(out.icons, b.icon); check(out.runes, b.rune); check(out.projections,b.projection); check(out.projections,b.fallback);
        if (b.legacy_kind) {
            auto &prior = out.legacy[b.legacy_kind];
            if (!prior.empty()) throw std::runtime_error(key + ": duplicate legacy presentation identity");
            prior = key;
        }
    }
    std::size_t instruction_count=0;
    const auto count_programs = [&](const VisualOp &op) {
        for (const auto *scalar : {&op.radius,&op.y,&op.size,&op.width,&op.rotation,&op.sides,&op.inner,&op.outer,&op.spokes,&op.spark_rise,&op.tail_fraction})
            instruction_count+=scalar->program.size();
        for (const auto *triple : {&op.a,&op.b,&op.color,&op.spark_color})
            for (const auto &scalar : *triple) instruction_count+=scalar.program.size();
        if (instruction_count>262144) throw std::runtime_error("combined prepared visual scalar budget exceeded");
    };
    for (const auto &[key, effect] : out.effects)
        for (const auto &op : effect.operations) {
            count_programs(op);
            const auto mesh=op.visual.empty() ? (op.kind==VisualOpKind::Particle ? "core:effect" : "core:rune_stroke") : op.visual;
            if (!catalog.visuals.contains(mesh)) throw std::runtime_error(key + ": missing mesh " + mesh);
            if (op.kind==VisualOpKind::Surface && !catalog.visuals.contains("core:effect"))
                throw std::runtime_error(key + ": missing surface sparkle mesh core:effect");
        }
    for (const auto &[key,glyph] : out.runes) {
        for (const auto &op : glyph.operations) count_programs(op);
        for (const auto *tuning : {&glyph.blast_tuning,&glyph.trigger_tuning})
            if (!tuning->empty() && (!catalog.combat_content || !catalog.combat_content->tuning.contains(*tuning)))
                throw std::runtime_error(key + ": missing combat tuning " + *tuning);
    }
}
}
void prepare_visuals_content(Catalog &catalog, PackInputs &inputs) {
    auto candidate = std::make_shared<VisualsContent>();
    for (const auto &pack : catalog.pack_sources) {
        try {
            const auto module = inputs.read_optional(pack, "modules/visuals.json", 65536);
            if (!module) continue;
            const auto manifest = parse(*module);
            fields(manifest, {"schema", "files", "icons"});
            if (manifest.at("schema") != 1) throw std::runtime_error("unsupported visuals module schema");
            if (manifest.contains("files")) {
                const auto &files = manifest.at("files");
                if (!files.is_array() || files.size() > 16) throw std::runtime_error("visual file budget exceeded");
                for (const auto &file : files) {
                    const auto path = file.get<std::string>();
                    try { definitions(*candidate, parse(inputs.read_required(pack, path, 2 * 1024 * 1024)), pack.replace); }
                    catch (const std::exception &error) { throw std::runtime_error(path + ": " + error.what()); }
                }
            }
            if (manifest.contains("icons")) {
                const auto &book = manifest.at("icons"); fields(book, {"recipes", "frame"});
                const auto path = book.at("recipes").get<std::string>(), frame = book.at("frame").get<std::string>();
                auto icons = prepare_icon_book(inputs.read_required(pack, path, 1024 * 1024), inputs.read_required(pack, frame, 4096));
                for (auto &[key, svg] : icons) insert(candidate->icons, key, std::move(svg), pack.replace);
                if (candidate->icons.size() > 256) throw std::runtime_error("combined icon budget exceeded");
            }
        } catch (const std::exception &error) { throw std::runtime_error(pack.id + "/modules/visuals.json: " + error.what()); }
    }
    validate(*candidate, catalog);
    catalog.visuals_content = std::move(candidate);
}
} // namespace curved
