#include "content/visuals_content.hpp"
#include "content/catalog.hpp"
#include "content/combat_content.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace curved {
namespace {
using Code = VisualScalar::Code;
class Parser {
    std::string_view source;
    std::size_t at = 0;
    unsigned depth = 0;
    VisualScalar result;
    [[noreturn]] void fail() const { throw std::runtime_error("invalid visual scalar: " + std::string(source)); }
    void white() { while (at < source.size() && source[at] == ' ') ++at; }
    bool take(char c) { white(); if (at == source.size() || source[at] != c) return false; ++at; return true; }
    void emit(Code code, double value = 0) {
        if (result.program.size() >= 128) fail();
        result.program.push_back({code, value});
    }
    void expression() {
        term();
        for (;;) {
            if (take('+')) { term(); emit(Code::Add); }
            else if (take('-')) { term(); emit(Code::Subtract); }
            else return;
        }
    }
    void term() {
        primary();
        for (;;) {
            if (take('*')) { primary(); emit(Code::Multiply); }
            else if (take('/')) { primary(); emit(Code::Divide); }
            else if (take('%')) { primary(); emit(Code::Modulo); }
            else return;
        }
    }
    void primary() {
        if (++depth > 24) fail();
        if (take('-')) { primary(); emit(Code::Negate); }
        else if (take('+')) primary();
        else if (take('(')) { expression(); if (!take(')')) fail(); }
        else {
            white();
            if (at < source.size() && ((source[at] >= '0' && source[at] <= '9') || source[at] == '.')) {
                double value = 0;
                const auto parsed = std::from_chars(source.data() + at, source.data() + source.size(), value);
                if (parsed.ec != std::errc{} || !std::isfinite(value) || std::abs(value) > 1000000) fail();
                at = static_cast<std::size_t>(parsed.ptr - source.data()); emit(Code::Constant, value);
            } else {
                const auto begin = at;
                while (at < source.size() && ((source[at] >= 'a' && source[at] <= 'z') || source[at] == '_')) ++at;
                const auto name = source.substr(begin, at - begin);
                if (name.empty()) fail();
                if (take('(')) {
                    const bool binary = name == "min" || name == "max";
                    const bool ternary = name == "if";
                    if (!binary && !ternary && name != "sin" && name != "cos" && name != "ease") fail();
                    expression();
                    if (binary || ternary) { if (!take(',')) fail(); expression(); }
                    if (ternary) { if (!take(',')) fail(); expression(); }
                    if (!take(')')) fail();
                    emit(name == "min" ? Code::Min : name == "max" ? Code::Max : name == "if" ? Code::Choose :
                         name == "sin" ? Code::Sin : name == "cos" ? Code::Cos : Code::Ease);
                } else if (name == "pi") emit(Code::Constant, std::numbers::pi);
                else if (name == "t") emit(Code::T);
                else if (name == "age") emit(Code::Age);
                else if (name == "radius") emit(Code::Radius);
                else if (name == "i") emit(Code::Index);
                else if (name == "impact") emit(Code::Impact);
                else if (name == "low") emit(Code::Low);
                else if (name == "blast") emit(Code::Blast);
                else if (name == "trigger") emit(Code::Trigger);
                else fail();
            }
        }
        --depth;
    }
  public:
    explicit Parser(std::string_view text) : source(text) {}
    VisualScalar run() {
        if (source.empty() || source.size() > 512) fail();
        result.program.clear(); expression(); white(); if (at != source.size()) fail();
        return std::move(result);
    }
};
}
VisualScalar prepare_visual_scalar(std::string_view source) { return Parser(source).run(); }
double evaluate_visual_scalar(const VisualScalar &expression, const VisualClock &c) {
    std::array<double, 128> stack{};
    unsigned count = 0;
    const auto push = [&](double v) { stack[count++] = std::isfinite(v) ? std::clamp(v, -1e6, 1e6) : 0.; };
    const auto pop = [&]() { return stack[--count]; };
    for (const auto &instruction : expression.program) {
        const auto code = instruction.code;
        switch (code) {
        case Code::Constant: push(instruction.value); break;
        case Code::T: push(c.t); break;
        case Code::Age: push(c.age); break;
        case Code::Radius: push(c.radius); break;
        case Code::Index: push(c.index); break;
        case Code::Impact: push(c.impact); break;
        case Code::Low: push(c.low); break;
        case Code::Blast: push(c.blast); break;
        case Code::Trigger: push(c.trigger); break;
        case Code::Negate: { const auto a = pop(); push(-a); break; }
        case Code::Sin: { const auto a = pop(); push(std::sin(a)); break; }
        case Code::Cos: { const auto a = pop(); push(std::cos(a)); break; }
        case Code::Ease: { const auto a = std::clamp(pop(), 0., 1.); push(a * a * (3 - 2 * a)); break; }
        case Code::Choose: { const auto b = pop(), a = pop(), condition = pop(); push(condition != 0 ? a : b); break; }
        default: {
            const auto b = pop(), a = pop();
            switch (code) {
            case Code::Add: push(a + b); break;
            case Code::Subtract: push(a - b); break;
            case Code::Multiply: push(a * b); break;
            case Code::Divide: push(std::abs(b) < 1e-12 ? 0 : a / b); break;
            case Code::Modulo: push(std::abs(b) < 1e-12 ? 0 : std::fmod(a, b)); break;
            case Code::Min: push(std::min(a, b)); break;
            case Code::Max: push(std::max(a, b)); break;
            default: throw std::logic_error("unprepared visual scalar");
            }
        }
        }
    }
    return count == 1 ? stack[0] : 0;
}
const VisualBinding *VisualsContent::binding(std::string_view id, AbilityKind fallback) const {
    if (!id.empty()) {
        const auto found = bindings.find(id);
        return found == bindings.end() ? nullptr : &found->second;
    }
    const auto found = bindings.find(legacy[static_cast<unsigned>(fallback)]);
    return found == bindings.end() ? nullptr : &found->second;
}
const SpellVisualRecipe *VisualsContent::effect(std::string_view id, AbilityKind fallback, AbilityStage stage) const {
    const auto *b = binding(id, fallback);
    if (!b) return nullptr;
    const auto found = effects.find(stage == AbilityStage::Impact ? b->impact : b->cast);
    return found == effects.end() ? nullptr : &found->second;
}
const GestureProfile *VisualsContent::gesture(std::string_view id, AbilityKind fallback) const {
    const auto *b = binding(id, fallback);
    if (!b) return nullptr;
    const auto found = gestures.find(b->gesture);
    return found == gestures.end() ? nullptr : &found->second;
}
const RuneGlyph *VisualsContent::rune(std::string_view id) const {
    const auto *b = binding(id);
    if (!b) return nullptr;
    const auto found = runes.find(b->rune);
    return found == runes.end() ? nullptr : &found->second;
}
const ProjectionRecipe *VisualsContent::projection(std::string_view id) const {
    const auto *b = binding(id);
    if (!b) return nullptr;
    const auto found = projections.find(b->projection);
    return found == projections.end() ? nullptr : &found->second;
}
const ProjectionRecipe *VisualsContent::fallback(std::string_view id, bool portrait) const {
    const auto *b=binding(id);
    if (!b || b->fallback.empty()) b=binding(portrait ? "core:missing_character" : "core:missing_ability");
    if (!b) return nullptr;
    const auto found=projections.find(b->fallback);
    return found==projections.end() ? nullptr : &found->second;
}
std::string_view VisualsContent::icon(std::string_view subject) const {
    if (const auto *b = binding(subject); b && !b->icon.empty()) return b->icon;
    return subject;
}
std::string_view visual_binding_id(const Catalog &catalog, std::string_view id) {
    if (const auto *ability=combat_ability(catalog,id)) return ability->presentation_id;
    if (const auto *status=combat_status(catalog,id)) return status->presentation_id;
    return id;
}
} // namespace curved
