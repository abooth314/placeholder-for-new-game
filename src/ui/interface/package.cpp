#include "package.hpp"
#include "policy.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <set>
#include <regex>
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#endif

namespace curved::interface_ui {
namespace {
void regular_path(const std::filesystem::path &path) {
    auto cursor = path.root_path();
    for (const auto &part : path.relative_path()) {
        cursor /= part;
        const auto status = std::filesystem::symlink_status(cursor);
        if (std::filesystem::is_symlink(status))
            throw std::runtime_error("Interface path contains a symbolic link: " + cursor.string());
#ifdef _WIN32
        const auto attributes = GetFileAttributesW(cursor.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            WIN32_FIND_DATAW data{};
            const auto handle = FindFirstFileW(cursor.c_str(), &data);
            if (handle == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot inspect interface path: " + cursor.string());
            FindClose(handle);
            const auto tag = data.dwReserved0;
            const bool cloud = (tag & ~0x0000f000u) == 0x9000001au || tag == 0x80000021u || tag == 0x80000015u;
            if (!cloud) throw std::runtime_error("Interface path contains a redirected reparse point: " + cursor.string());
        }
#endif
    }
}
void check_markup(std::string_view value) {
    std::string lower(value);
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    for (const auto *blocked : {"<script", "<link", "<iframe", "<object", "@import", "url(",
         "javascript:", "http:", "https:", "file:", "onclick=", "onload=", "onchange="})
        if (lower.find(blocked) != std::string::npos)
            throw std::runtime_error("Executable or external resource in interface markup");
    if (std::regex_search(lower, std::regex(R"(<img\b[^>]*\bsrc\s*=)")))
        throw std::runtime_error("Interface images require a validated image patch");
}
} // namespace

bool identifier(std::string_view text) {
    return !text.empty() && text.size() <= 80 && std::all_of(text.begin(), text.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
    });
}
std::string bounded_read(const std::filesystem::path &root, std::string_view relative, std::size_t limit) {
    const std::filesystem::path rel{std::string(relative)};
    if (rel.empty() || rel.is_absolute() || rel.has_root_name() || relative.find(':') != std::string::npos || relative.find('\\') != std::string::npos)
        throw std::runtime_error("Interface resource must be a contained relative path");
    for (const auto &part : rel)
        if (part == ".." || part == ".") throw std::runtime_error("Interface resource traversal rejected");
    const auto base = std::filesystem::absolute(root).lexically_normal();
    const auto path = (base / rel).lexically_normal();
    regular_path(path);
    if (!std::filesystem::is_regular_file(path) || std::filesystem::file_size(path) > limit)
        throw std::runtime_error("Missing or oversized interface resource: " + path.string());
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot read interface resource: " + path.string());
    std::string bytes{std::istreambuf_iterator<char>(input), {}};
    if (bytes.size() > limit) throw std::runtime_error("Interface resource grew during read");
    return bytes;
}
std::string escape_rml(std::string_view text) {
    std::string result;
    for (char c : text) {
        switch (c) {
        case '&': result += "&amp;"; break;
        case '<': result += "&lt;"; break;
        case '>': result += "&gt;"; break;
        case '\"': result += "&quot;"; break;
        case '\'': result += "&#39;"; break;
        default: result += c; break;
        }
    }
    return result;
}
void validate_json(const Json &value, std::size_t limit) {
    if (value.dump().size() > limit) throw std::runtime_error("Interface message exceeds its byte budget");
    const auto visit = [&](auto &&self, const Json &node, unsigned depth) -> void {
        if (depth > 12) throw std::runtime_error("Interface message nesting exceeds its budget");
        if (node.is_array() || node.is_object()) {
            if (node.size() > 256) throw std::runtime_error("Interface collection exceeds its budget");
            for (const auto &item : node) self(self, item, depth + 1);
        }
        if (node.is_number_float() && !std::isfinite(node.get<double>()))
            throw std::runtime_error("Nonfinite interface number");
    };
    visit(visit, value, 0);
}
Package Package::load(const std::filesystem::path &path) {
    Package p;
    p.root = std::filesystem::absolute(path).lexically_normal();
    p.manifest = Json::parse(bounded_read(p.root, "interface.json", 32768));
    validate_json(p.manifest, 32768);
    if (p.manifest.at("schema") != 1 || p.manifest.at("protocol") != "asterhallow.interface/1")
        throw std::runtime_error("Unsupported interface package protocol");
    const auto name = p.manifest.at("name").get<std::string>();
    if (name.empty() || name.size() > 120) throw std::runtime_error("Invalid interface package name");
    p.shell = bounded_read(p.root, p.manifest.at("shell").get<std::string>(), 65536);
    p.style = bounded_read(p.root, p.manifest.at("style").get<std::string>(), 65536);
    p.script = bounded_read(p.root, p.manifest.at("presenter").get<std::string>(), 65536);
    if(p.manifest.contains("report")) {
        const auto &manifest=p.manifest.at("report");auto report=std::make_shared<ReportDefinition>();
        report->document=bounded_read(p.root,manifest.at("document").get<std::string>(),65536);check_markup(report->document);
        const auto &styles=manifest.at("styles");if(!styles.is_array() || styles.size()>4)throw std::runtime_error("Invalid report style inventory");
        std::string style;for(const auto &file:styles){auto source=bounded_read(p.root,file.get<std::string>(),65536);check_markup(source);style+=source;}
        const auto slot=report->document.find("{{style}}");if(slot==std::string::npos)throw std::runtime_error("Report document requires its style slot");report->document.replace(slot,9,style);
        report->script=bounded_read(p.root,manifest.at("presenter").get<std::string>(),32768);Policy validate(report->script);
        report->bindings=Json::parse(bounded_read(p.root,manifest.at("bindings").get<std::string>(),32768));validate_json(report->bindings,32768);
        const auto &controls=report->bindings.at("controls");if(!controls.is_object() || controls.size()>96)throw std::runtime_error("Invalid report control bindings");
        std::set<std::string> identities;for(const auto &[role,id]:controls.items()) {
            if(!identifier(role) || !id.is_string() || !identifier(id.get<std::string>()) || !identities.insert(id.get<std::string>()).second)throw std::runtime_error("Invalid report control identity");
            if(report->document.find("id=\""+id.get<std::string>()+"\"")==std::string::npos)throw std::runtime_error("Report binding references a missing control");
        }
        for(const auto *field:{"feedbackTitle","feedbackDescription","feedbackSubmit","feedbackCancel","feedbackCloseButton","feedbackIncludeScreenshot","feedbackIncludeDiagnostics","feedbackKeyboardKeys"})
            if(!controls.contains(field))throw std::runtime_error("Report editor service binding is missing");
        for(const auto *list:{"navigation","keyboard_actions"}) {
            const auto &items=report->bindings.at(list);if(!items.is_array() || items.empty() || items.size()>96)throw std::runtime_error("Invalid report navigation inventory");
            for(const auto &role:items)if(!role.is_string() || !controls.contains(role.get<std::string>()))throw std::runtime_error("Report navigation references an unavailable control");
        }
        const auto &letters=report->bindings.at("keyboard_letters");if(!letters.is_string() || letters.get_ref<const std::string &>().empty() || letters.get_ref<const std::string &>().size()>64)throw std::runtime_error("Invalid report keyboard inventory");
        p.report=std::move(report);
    }
    const auto immediate = p.manifest.value("immediate", Json::object());
    if (!immediate.is_object() || immediate.size()>48) throw std::runtime_error("Invalid widget presenter inventory");
    const auto prelude=p.manifest.contains("widget_prelude")?bounded_read(p.root,p.manifest.at("widget_prelude").get<std::string>(),16384):std::string{};
    for (const auto &[key,value]:immediate.items()) {
        if (!identifier(key)) throw std::runtime_error("Invalid widget presenter identity");
        auto source=prelude+"\n"+bounded_read(p.root,value.get<std::string>(),65536);
        Policy validate(source);
        p.immediate.emplace(key,std::move(source));
    }
    const auto widget_roles=p.manifest.value("immediate_entrypoints",Json::object());
    if(!widget_roles.is_object() || widget_roles.size()>48)throw std::runtime_error("Invalid widget entrypoint inventory");
    for(const auto &[role,presenter]:widget_roles.items())
        if(!identifier(role) || !presenter.is_string() || !p.immediate.contains(presenter.get<std::string>()))throw std::runtime_error("Widget entrypoint references an unavailable presenter");
    const auto vectors = p.manifest.value("vectors", Json::object());
    if (!vectors.is_object() || vectors.size() > 16) throw std::runtime_error("Invalid interface vector inventory");
    for (const auto &[key, value] : vectors.items()) {
        if (!identifier(key)) throw std::runtime_error("Invalid interface vector identity");
        const auto svg = bounded_read(p.root, value.get<std::string>(), 32768);
        std::string source = "data:image/svg+xml,";
        constexpr char hex[] = "0123456789ABCDEF";
        for (unsigned char c : svg) {
            if (std::isalnum(c) || c=='-' || c=='_' || c=='.' || c=='~') source += char(c);
            else { source += '%'; source += hex[c>>4]; source += hex[c&15]; }
        }
        if (source.size() > 65536) throw std::runtime_error("Encoded interface vector exceeds its byte budget");
        p.manifest["vectors"][key] = std::move(source);
    }
    if (!p.manifest.at("documents").is_object() || p.manifest.at("documents").empty() || p.manifest.at("documents").size() > 48)
        throw std::runtime_error("Interface document inventory must contain 1..48 entries");
    for (const auto &[key, value] : p.manifest.at("documents").items()) {
        if (!identifier(key)) throw std::runtime_error("Invalid interface document identity");
        p.documents.emplace(key, bounded_read(p.root, value.at("file").get<std::string>(), 65536));
    }
    const auto template_manifest = p.manifest.value("templates", Json::object());
    for (const auto &[key, value] : template_manifest.items()) {
        if (!identifier(key)) throw std::runtime_error("Invalid interface template identity");
        p.templates.emplace(key, bounded_read(p.root, value.get<std::string>(), 16384));
    }
    if (!p.documents.contains(p.manifest.at("entry").get<std::string>()))
        throw std::runtime_error("Interface entry document is missing");
    if (p.shell.find("{{style}}") == std::string::npos || p.shell.find("id=\"content\"") == std::string::npos)
        throw std::runtime_error("Interface shell requires a style slot and content mount");
    check_markup(p.shell);
    check_markup(p.style);
    for (const auto &[key, value] : p.documents) { (void)key; check_markup(value); }
    for (const auto &[key, value] : p.templates) { (void)key; check_markup(value); }
    return p;
}
std::string Package::expand(std::string_view name, const Json &rows) const {
    const auto found = templates.find(name);
    if (found == templates.end() || !rows.is_array() || rows.size() > 128)
        throw std::runtime_error("Invalid interface repeated template");
    std::string result;
    for (const auto &row : rows) {
        if (!row.is_object()) throw std::runtime_error("Template row must be an object");
        std::string text = found->second;
        std::size_t cursor = 0;
        while ((cursor = text.find("{{", cursor)) != std::string::npos) {
            const auto end = text.find("}}", cursor + 2);
            if (end == std::string::npos) throw std::runtime_error("Unclosed interface template field");
            const auto field = text.substr(cursor + 2, end - cursor - 2);
            const auto value = row.value(field, Json(""));
            if (!value.is_primitive()) throw std::runtime_error("Template fields must be scalar");
            const auto escaped = escape_rml(value.is_string() ? value.get<std::string>() : value.dump());
            text.replace(cursor, end + 2 - cursor, escaped);
            cursor += escaped.size();
        }
        result += text;
        if (result.size() > 262144) throw std::runtime_error("Repeated interface markup exceeds its budget");
    }
    return result;
}
void Package::validate_plan(const Json &plan) const {
    validate_json(plan, 262144);
    if (!plan.is_object() || !documents.contains(plan.at("document").get<std::string>()))
        throw std::runtime_error("Presenter selected an unknown document");
    if (!plan.at("patches").is_array() || plan.at("patches").size() > 192)
        throw std::runtime_error("Invalid presentation patch inventory");
    std::set<std::string> writers;
    for (const auto &patch : plan.at("patches")) {
        if (!identifier(patch.at("id").get<std::string>())) throw std::runtime_error("Invalid patch element identity");
        const auto type = patch.at("op").get<std::string>();
        const auto key = patch.at("id").get<std::string>() + ":" +
            ((type == "text" || type == "repeat") ? "content" : type) +
            ((type == "class" || type == "property") ? ":" + patch.at("name").get<std::string>() : "");
        if (!writers.insert(key).second) throw std::runtime_error("Multiple presentation patches write the same target");
        if (type == "repeat") (void)expand(patch.at("template").get<std::string>(), patch.at("rows"));
        else if (type != "text" && type != "value" && type != "visible" && type != "enabled" && type != "class" && type != "meter" && type != "property" && type != "image" && type != "checked")
            throw std::runtime_error("Unsupported presentation patch operation");
        if ((type == "class" || type == "property") && !identifier(patch.at("name").get<std::string>())) throw std::runtime_error("Invalid style class/property");
        if ((type == "text" || type == "value" || type == "property") && !patch.at("value").is_string()) throw std::runtime_error("Text/value/property patches require strings");
        if (type == "image") {
            const auto &source = patch.at("value").get_ref<const std::string &>();
            if (source.size() > 65536 || (!source.empty() && !source.starts_with("interface-vector:") && !source.starts_with("data:image/svg+xml,")))
                throw std::runtime_error("Interface image must name a prepared or inline vector recipe");
        }
        if (type == "property" && patch.at("value").get_ref<const std::string &>().size() > 256) throw std::runtime_error("Property value exceeds its budget");
        if ((type == "visible" || type == "enabled" || type == "class" || type == "checked") && !patch.at("value").is_boolean()) throw std::runtime_error("Visibility/enabled/class/checked patches require booleans");
        if (type == "meter" && (!patch.at("value").is_number() || patch.at("value").get<double>() < 0 || patch.at("value").get<double>() > 1))
            throw std::runtime_error("Invalid meter fraction");
    }
    if (!plan.at("requests").is_array() || plan.at("requests").size() > 8)
        throw std::runtime_error("Invalid native request inventory");
    if (plan.contains("capture_key") && !plan.at("capture_key").is_boolean()) throw std::runtime_error("Invalid key capture value");
    if (plan.contains("focus") && !plan.at("focus").is_string()) throw std::runtime_error("Invalid focus identity");
}
} // namespace curved::interface_ui
