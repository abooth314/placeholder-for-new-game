#include "content/visual_icon.hpp"
#include <algorithm>
#include <initializer_list>
#include <nlohmann/json.hpp>
#include <cctype>
#include <set>
#include <stdexcept>

namespace curved {
namespace {
using nlohmann::json;
void icon_fields(const json &j, std::initializer_list<std::string_view> names) {
    if (!j.is_object()) throw std::runtime_error("Expected icon record");
    for (const auto &[key,value] : j.items()) {
        (void)value;
        if (std::find(names.begin(),names.end(),key)==names.end()) throw std::runtime_error("Unknown icon field " + key);
    }
}
const std::string &color(const json &value, bool allow_none = false) {
    const auto &paint = value.get_ref<const std::string &>();
    if (allow_none && paint == "none")
        return paint;
    if (paint.size() != 7 || paint.front() != '#' || paint.find_first_not_of("0123456789abcdefABCDEF", 1) != paint.npos)
        throw std::runtime_error("Invalid icon color");
    return paint;
}

void attribute(std::string &svg, const char *name, std::string_view value) {
    if (value.size() > 1000 || value.find_first_of("\"<>&") != value.npos || value.find('\0') != value.npos)
        throw std::runtime_error("Invalid icon geometry");
    svg.append(" ").append(name).append("=\"").append(value).append("\"");
}

void geometry(std::string &svg, const json &layer, std::initializer_list<const char *> fields) {
    for (const auto *field : fields) {
        const auto value = layer.at(field).get<double>();
        if (!(value >= -100 && value <= 200))
            throw std::runtime_error("Icon geometry outside view box limits");
        attribute(svg, field, layer.at(field).dump());
    }
}

void svg_layers(std::string &svg, const json &layers, unsigned &count, unsigned depth = 0) {
    if (!layers.is_array() || layers.empty() || layers.size() > 100 || depth > 5)
        throw std::runtime_error("Invalid icon layer list");
    for (const auto &layer : layers) {
        if (++count>2048) throw std::runtime_error("Icon geometry budget exceeded");
        const auto &type = layer.at("type").get_ref<const std::string &>();
        if (type == "group") {
            icon_fields(layer,{"type","transform","children"});
            svg += "<g";
            attribute(svg, "transform", layer.at("transform").get_ref<const std::string &>());
            svg += ">";
            svg_layers(svg, layer.at("children"), count, depth + 1);
            svg += "</g>";
            continue;
        }
        icon_fields(layer,{"type","d","cx","cy","r","rx","ry","x","y","width","height","fill","stroke","stroke_width","opacity"});
        svg += "<" + type;
        if (type == "path")
            attribute(svg, "d", layer.at("d").get_ref<const std::string &>());
        else if (type == "circle")
            geometry(svg, layer, {"cx", "cy", "r"});
        else if (type == "ellipse")
            geometry(svg, layer, {"cx", "cy", "rx", "ry"});
        else if (type == "rect")
            geometry(svg, layer, {"x", "y", "width", "height", "rx"});
        else
            throw std::runtime_error("Unknown icon layer type");
        attribute(svg, "fill", color(layer.at("fill"), true));
        attribute(svg, "stroke", color(layer.at("stroke"), true));
        const auto &width = layer.at("stroke_width");
        const auto &opacity = layer.at("opacity");
        if (!(width.get<double>() >= 0 && width.get<double>() <= 12 &&
              opacity.get<double>() >= 0 && opacity.get<double>() <= 1))
            throw std::runtime_error("Invalid icon stroke or opacity");
        attribute(svg, "stroke-width", width.dump());
        attribute(svg, "opacity", opacity.dump());
        svg += " stroke-linejoin=\"round\" stroke-linecap=\"round\"/>";
    }
}

std::string icon_svg(std::string svg, const json &recipe) {
    const auto replace = [&](std::string_view token, const std::string &value) {
        const auto at = svg.find(token);
        if (at == svg.npos)
            throw std::runtime_error("Invalid icon frame template");
        svg.replace(at, token.size(), value);
    };
    const auto &palette = recipe.at("palette");
    if (!palette.is_array() || palette.size()!=3) throw std::runtime_error("Invalid icon palette");
    replace("{dark}", color(palette.at(0)));
    replace("{middle}", color(palette.at(1)));
    replace("{light}", color(palette.at(2)));
    std::string layers;
    unsigned count=0;
    svg_layers(layers, recipe.at("layers"),count);
    replace("{layers}", layers);
    return svg;
}


} // namespace
std::map<std::string, std::string, std::less<>> prepare_icon_book(std::string_view source, std::string_view frame) {
    auto frame_lower=std::string(frame);
    std::transform(frame_lower.begin(),frame_lower.end(),frame_lower.begin(),[](unsigned char c){ return static_cast<char>(std::tolower(c)); });
    for (const auto token : {"<image", "<script", "<!", "href=", "href =", "foreignobject", "data:"})
        if (frame_lower.find(token)!=frame_lower.npos) throw std::runtime_error("Icon frame must contain procedural vector geometry only");
    std::vector<std::set<std::string>> keys;
    const auto book = json::parse(source,[&](int,json::parse_event_t event,json &value) {
        if (event==json::parse_event_t::object_start) keys.emplace_back();
        else if (event==json::parse_event_t::object_end) keys.pop_back();
        else if (event==json::parse_event_t::key && !keys.back().insert(value.get<std::string>()).second)
            throw std::runtime_error("Duplicate icon JSON key");
        return true;
    });
    icon_fields(book,{"schema","view_box","description","icons"});
    const auto &icons = book.at("icons");
    if (book.at("schema") != 1 || book.at("view_box") != json::array({0,0,100,100}) || !icons.is_array() || icons.size() > 256)
        throw std::runtime_error("Unknown icon recipe format");
    std::map<std::string, std::string, std::less<>> result;
    for (const auto &recipe : icons) {
        icon_fields(recipe,{"id","category","subject","also_represents","name","palette","layers"});
        const auto category = recipe.at("category").get<std::string>();
        if (category!="class" && category!="ability" && category!="mount" && category!="status" && category!="structure" && category!="neutral" && category!="tree")
            throw std::runtime_error("Unknown icon category " + category);
        if (category != "class" && category != "ability" && category != "mount" && category != "status") continue;
        const auto subject = recipe.at("subject").get<std::string>();
        if (subject.empty() || subject.size() > 128 || (category != "mount" && subject.find(':') == std::string::npos) ||
            subject.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_:-") != subject.npos)
            throw std::runtime_error("Invalid icon subject " + subject);
        if (!result.emplace(subject, icon_svg(std::string(frame), recipe)).second)
            throw std::runtime_error("Duplicate icon subject " + subject);
    }
    return result;
}
} // namespace curved
