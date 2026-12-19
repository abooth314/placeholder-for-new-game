#include "ui/character_hud.hpp"
#include "content/visuals_content.hpp"
#include "app/input.hpp"
#include "sim/world.hpp"
#include "ui/icons.hpp"
#include "ui/map_marker.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <imgui.h>
#include <string>
#include <string_view>

namespace curved {
namespace {
constexpr auto ink = IM_COL32(230, 244, 229, 255);
constexpr auto muted = IM_COL32(183, 211, 193, 255);
constexpr auto brass = IM_COL32(200, 181, 119, 255);
constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
    ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;

float margin(float font) { return std::max(8.f, font * .7f); }
float panel_width(ImVec2 display, float font) { return std::min(font * 17.1f, display.x * .43f); }
void text(ImDrawList &draw, ImVec2 p, float size, ImU32 color, const char *value) {
    draw.AddText(ImGui::GetFont(), size, p, color, value);
}

// An unassigned subject receives one neutral missing-art symbol.
void fallback_icon(ImDrawList &draw, ImVec2 origin, float side) {
    const ImVec2 center{origin.x+side*.5f,origin.y+side*.5f};
    draw.AddCircle(center,side*.34f,IM_COL32(235,231,220,255),24,std::max(1.1f,side*.045f));
}

const char *pool_name(Pool pool) {
    switch (pool) {
    case Pool::Mana: return "Mana";
    case Pool::Rage: return "Rage";
    case Pool::Focus: return "Focus";
    case Pool::Energy: return "Energy";
    default: return "Resource";
    }
}
ImU32 pool_color(Pool pool) {
    switch (pool) {
    case Pool::Health: return IM_COL32(116, 202, 123, 255);
    case Pool::Mana: return IM_COL32(115, 184, 248, 255);
    case Pool::Rage: return IM_COL32(231, 102, 90, 255);
    case Pool::Focus: return IM_COL32(244, 163, 76, 255);
    case Pool::Energy: return IM_COL32(230, 205, 92, 255);
    default: return IM_COL32(99, 209, 187, 255);
    }
}

void resource_row(ImDrawList &draw, ImVec2 origin, float width, float font, const char *name,
                  Pool pool, double current, double maximum, double absorb = 0) {
    if (maximum <= 0)
        return;
    const float small = font * .78f;
    char amount[80];
    if (absorb > 0)
        std::snprintf(amount, sizeof(amount), "%.0f / %.0f  +%.0f", current, maximum, absorb);
    else
        std::snprintf(amount, sizeof(amount), "%.0f / %.0f", current, maximum);
    text(draw, origin, small, muted, name);
    const auto number = ImGui::GetFont()->CalcTextSizeA(small, FLT_MAX, 0, amount);
    text(draw, {origin.x + std::max(0.f, width - number.x), origin.y}, small, ink, amount);
    const float top = origin.y + font * .88f, bottom = top + std::max(3.f, font * .32f);
    const float progress = static_cast<float>(std::clamp(current / maximum, 0., 1.));
    draw.AddRectFilled({origin.x, top}, {origin.x + width, bottom}, IM_COL32(4, 23, 17, 210));
    draw.AddRect({origin.x, top}, {origin.x + width, bottom}, IM_COL32(159, 200, 176, 125));
    const float filled = origin.x + width * progress;
    if (filled > origin.x)
        draw.AddRectFilled({origin.x + 1, top + 1}, {filled, bottom - 1}, pool_color(pool));
    if (absorb <= 0)
        return;
    const float absorbed = static_cast<float>(std::clamp(absorb / maximum, 0., 1.));
    const float end = std::min(origin.x + width, filled + width * absorbed);
    const float overflow = std::max(0.f, progress + absorbed - 1.f);
    const auto stripes = [&](float left, float right) {
        if (right <= left)
            return;
        draw.AddRectFilled({left, top + 1}, {right, bottom - 1}, IM_COL32(146, 201, 241, 195));
        draw.PushClipRect({left, top + 1}, {right, bottom - 1}, true);
        const float step = std::max(4.f, font * .30f);
        for (float x = left - (bottom - top); x < right; x += step)
            draw.AddLine({x, bottom}, {x + bottom - top, top}, IM_COL32(239, 251, 255, 230), std::max(1.f, font * .075f));
        draw.PopClipRect();
    };
    stripes(filled, end);
    if (overflow > 0) {
        stripes(origin.x + width * std::max(0.f, 1.f - overflow), origin.x + width);
        const float x = origin.x + width;
        draw.AddTriangleFilled({x - font * .25f, top - font * .16f}, {x, top - font * .16f},
                               {x, bottom + font * .16f}, IM_COL32(226, 247, 255, 255));
    }
}

struct Slot {
    unsigned index;
    const AbilityDef *ability;
    const AttackDef *attack;
    std::string name;
    double cost, cooldown, available, duration;
    bool hidden, primed;
};

void tooltip(const Slot &slot, const Actor &actor, const World &world, const char *binding, const char *pool) {
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4{.045f,.09f,.075f,.98f});
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4{.70f,.65f,.42f,1.f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 17.f);
    ImGui::TextColored({.99f,.89f,.64f,1}, "%s", slot.name.c_str());
    if (slot.index == extra_ability_slots) {
        ImGui::TextWrapped("Mount for 100%% increased base movement speed. Stand still for the three-second cast.");
        ImGui::TextWrapped("Press again or attempt an attack to dismount.");
        if (actor.mount.casting())
            ImGui::TextColored({.93f,.85f,.57f,1}, "Mounting");
        else if (actor.mount.riding())
            ImGui::TextColored({.93f,.85f,.57f,1}, "Mounted");
        else if (world.indoors(actor.position))
            ImGui::TextDisabled("Requires an outdoor area");
        else if (actor.combat_state.active(world.stats().ticks))
            ImGui::TextDisabled("Requires being out of combat");
        if (*binding)
            ImGui::TextDisabled("%s", binding);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
        return;
    }
    if (slot.ability && !slot.ability->description.empty())
        ImGui::TextWrapped("%s", slot.ability->description.c_str());
    else if (slot.attack)
        ImGui::TextWrapped("Launches a projectile.");
    if (slot.cost > 0)
        ImGui::TextColored({.69f,.86f,.82f,1}, "%.0f %s   |   %.1f s cooldown", slot.cost, pool, slot.duration);
    else
        ImGui::TextColored({.69f,.86f,.82f,1}, "No resource cost   |   %.1f s cooldown", slot.duration);
    if (slot.ability && slot.ability->range > 0)
        ImGui::TextDisabled("Range %.1f m", slot.ability->range);
    else if (slot.attack && slot.attack->range > 0)
        ImGui::TextDisabled("Range %.1f m", slot.attack->reach(actor.values));
    if (slot.hidden)
        ImGui::TextColored({.93f,.85f,.57f,1}, "Hidden for %.1f s", actor.camouflage_until - world.time());
    else if (slot.primed)
        ImGui::TextColored({.93f,.85f,.57f,1}, "Primed");
    else if (slot.cooldown > 0)
        ImGui::TextColored({.93f,.85f,.57f,1}, "Ready in %.1f s", slot.cooldown);
    else if (!actor.god && slot.available + 1e-9 < slot.cost)
        ImGui::TextColored({1.f,.68f,.49f,1}, "Needs %.0f %s", slot.cost, pool);
    else
        ImGui::TextDisabled("Aim and ability conditions apply");
    if (*binding)
        ImGui::TextDisabled("%s", binding);
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
}
} // namespace

float character_hud_resource_height(float font) { return font * 7.15f; }

double content_projection_height(const Catalog &catalog, std::string_view id) {
    const auto *recipe = catalog.visuals_content ? catalog.visuals_content->projection(visual_binding_id(catalog,id)) : nullptr;
    return recipe ? recipe->anchor_height : 0;
}
static bool draw_projection_recipe(ImDrawList &draw,const ProjectionRecipe *recipe,const ImVec2 &mark,float unit) {
    if (!recipe) return false;
    for (const auto &line : recipe->strokes) {
        std::array<ImVec2,64> points;
        for (unsigned i=0;i<line.points.size();++i) points[i]={mark.x+unit*line.points[i][0],mark.y+unit*line.points[i][1]};
        const auto &c=line.color;
        const auto color=IM_COL32(static_cast<int>(c[0]*255+.5f),static_cast<int>(c[1]*255+.5f),
                                 static_cast<int>(c[2]*255+.5f),static_cast<int>(c[3]*255+.5f));
        const float width=std::max(line.minimum_width,line.width*unit);
        if (line.kind==ProjectionStroke::Kind::Circle) draw.AddCircle(points[0],line.radius*unit,color,static_cast<int>(line.segments),width);
        else if (line.kind==ProjectionStroke::Kind::Bezier) draw.AddBezierCubic(points[0],points[1],points[2],points[3],color,width);
        else draw.AddPolyline(points.data(),static_cast<int>(line.points.size()),color,line.closed ? ImDrawFlags_Closed : ImDrawFlags_None,width);
    }
    return true;
}
bool draw_content_projection(ImDrawList &draw, const Catalog &catalog, std::string_view id, const ImVec2 &mark, float unit) {
    const auto *recipe=catalog.visuals_content ? catalog.visuals_content->projection(visual_binding_id(catalog,id)) : nullptr;
    return draw_projection_recipe(draw,recipe,mark,unit);
}
void draw_content_icon_fallback(ImDrawList &draw,const Catalog &catalog,std::string_view id,const ImVec2 &at,float side,bool portrait) {
    const auto *recipe=catalog.visuals_content ? catalog.visuals_content->fallback(visual_binding_id(catalog,id),portrait) : nullptr;
    if (!draw_projection_recipe(draw,recipe,at,side)) fallback_icon(draw,at,side);
}

void draw_character_hud(World &world, Handle viewed, const Input &input, const UiIcons &icons, bool gamepad, bool interactive) {
    const auto *actor = world.inspect(viewed);
    if (!actor)
        return;
    const bool controlled = viewed == world.possessed();
    const auto &catalog = world.catalog();
    const auto &definition = catalog.units.at(actor->base);
    const auto display = ImGui::GetIO().DisplaySize;
    const float font = ImGui::GetFontSize(), edge = margin(font), width = panel_width(display, font);
    const bool show_breath = actor->water.mouth_wet || actor->water.breath.remaining < 179.999;
    const float height = character_hud_resource_height(font) + (show_breath ? font * 1.37f : 0.f);
    const ImVec2 pos{edge, std::max(edge, display.y - edge - height)};

    ImGui::SetNextWindowPos(pos);
    ImGui::SetNextWindowSize({width, height});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{0,0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4{.045f,.14f,.11f,.85f});
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4{.60f,.76f,.66f,.62f});
    ImGui::Begin("##shared-character-resources", nullptr, flags);
    auto &draw = *ImGui::GetWindowDrawList();
    draw.AddRectFilled({pos.x, pos.y}, {pos.x + std::max(2.f,font*.13f),pos.y+height}, brass);
    const ImVec2 crest{pos.x+font*.75f,pos.y+font*.55f};
    const float crest_size = font * 1.25f;
    if (!icons.draw(draw, definition.id, crest, crest_size, &catalog)) {
        draw.AddRect(crest, {crest.x + crest_size, crest.y + crest_size}, brass);
        draw_content_icon_fallback(draw,catalog,definition.id,{crest.x + crest_size * .18f, crest.y + crest_size * .18f},
                              crest_size * .64f,true);
    }
    const auto title_end = definition.name.find_first_of("\r\n");
    const float header_left = pos.x + font * 2.25f, header_right = pos.x + width - font * .45f;
    draw.PushClipRect({header_left, pos.y}, {header_right, pos.y + font * 2.12f}, true);
    const auto title = definition.name.substr(0,title_end);
    text(draw, {header_left, pos.y + font * .42f}, font * .95f, ink, title.c_str());
    const float subtitle_y = pos.y + font * 1.43f, subtitle_size = font * .68f;
    float faction_right = header_right;
    const auto dazed = std::ranges::find_if(actor->debuffs, [&](const auto &effect) {
        return effect.id == dazed_effect && effect.active(world.stats().ticks);
    });
    char status[48]{};
    if (dazed != actor->debuffs.end())
        std::snprintf(status, sizeof(status), "Dazed %.1fs", (dazed->expires - world.stats().ticks) * limits::step);
    else if (actor->combat_state.active(world.stats().ticks))
        std::snprintf(status, sizeof(status), "In combat");
    if (*status) {
        const auto size = ImGui::GetFont()->CalcTextSizeA(subtitle_size, FLT_MAX, 0, status);
        const float x = std::max(header_left, header_right - size.x);
        text(draw, {x, subtitle_y}, subtitle_size, IM_COL32(255, 178, 128, 255), status);
        faction_right = std::max(header_left, x - font * .4f);
    }
    if (actor->faction >= 0 && static_cast<std::size_t>(actor->faction) < catalog.factions.size()) {
        draw.PushClipRect({header_left, subtitle_y}, {faction_right, pos.y + font * 2.12f}, true);
        text(draw, {header_left, subtitle_y}, subtitle_size, muted, catalog.factions[actor->faction].short_name.c_str());
        draw.PopClipRect();
    }
    draw.PopClipRect();
    const float left = pos.x+font*.78f, inner = std::max(1.f,width-font*1.45f);
    const double absorb = world.damage_absorb(actor->handle);
    resource_row(draw,{left,pos.y+font*2.35f},inner,font,"HEALTH",Pool::Health,actor->values.health(),
                 actor->values.effective(Value::MaxHealth),absorb);
    if (const auto pool=actor->values.ability_pool()) {
        const auto &values=pool_values[static_cast<unsigned>(*pool)];
        std::string label=pool_name(*pool);
        std::transform(label.begin(),label.end(),label.begin(),[](unsigned char c){return static_cast<char>(std::toupper(c));});
        resource_row(draw,{left,pos.y+font*3.72f},inner,font,label.c_str(),*pool,
                     actor->values.effective(values.current),actor->values.effective(values.capacity));
    }
    resource_row(draw,{left,pos.y+font*5.09f},inner,font,actor->sprinting ? "SPRINTING" : "STAMINA",Pool::Stamina,
                 actor->values.stamina(),actor->values.effective(Value::MaxStamina));
    if (show_breath) {
        char label[64];
        std::snprintf(label, sizeof(label), actor->water.breath.remaining <= 0 ? "DROWNING - FIND AIR" :
            actor->water.mouth_wet ? "BREATH (SECONDS)" : "BREATH - RECOVERING");
        resource_row(draw,{left,pos.y+font*6.46f},inner,font,label,Pool::Mana,actor->water.breath.remaining,180);
    }
    if (absorb > 0) {
        ImGui::SetCursorScreenPos({left,pos.y+font*2.35f});
        ImGui::InvisibleButton("##absorption",{inner,font*1.2f});
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Ward: %.1f damage absorption",absorb);
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);

    std::array<Slot,extra_ability_slots + 1> slots{};
    unsigned count = 0;
    const auto pool=actor->values.ability_pool();
    for (unsigned i=0;i<definition.extra_abilities.size();++i) {
        const auto &id=definition.extra_abilities[i];
        if (id.empty()) continue;
        const auto a=catalog.abilities.find(id);
        const auto b=catalog.attacks.find(id);
        const auto *ability=a==catalog.abilities.end()?nullptr:&a->second;
        const auto *attack=b==catalog.attacks.end()?nullptr:&b->second;
        if (!ability && !attack) continue;
        const double cost=ability?ability->cost:attack->mana_cost;
        const double available=ability ? (pool?actor->values.effective(pool_values[static_cast<unsigned>(*pool)].current):0.)
                                       : actor->values.mana();
        const double duration=(ability?ability->cooldown:attack->cooldown)*actor->values.effective(Value::CooldownMultiplier);
        const auto separator=id.find(':');
        slots[count++]={i,ability,attack,ability?ability->name:id.substr(separator==std::string::npos?0:separator+1),cost,
                        std::max(0.,actor->ability_ready_at[i]-world.time()),available,duration,
                        ability && ability->kind==AbilityKind::Camouflage && actor->camouflage_until>world.time(),
                        ability && ((ability->kind==AbilityKind::ConcussiveShot && actor->primed_arrow_until>world.time()) ||
                                    (ability->kind==AbilityKind::WoundPoison && actor->primed_poison_until>world.time()))};
    }
    if (!definition.mount.empty()) {
        const double remaining = actor->mount.casting()
            ? std::max(0., (actor->mount.since + limits::mount_cast_ticks - world.stats().ticks) * limits::step) : 0;
        slots[count++] = {extra_ability_slots, nullptr, nullptr, catalog.mounts.at(definition.mount).name,
                           0, remaining, 0, 3, false, false};
    }
    if (!count)
        return;
    const float gap=font*.35f, pad=font*.35f;
    // Leave the right-hand minimap a safe area at large UI scales too.
    const float map_size=sandbox_minimap_size(font,display);
    const float right_limit=display.x-map_size-ImGui::GetStyle().WindowPadding.x*2-edge;
    const float available=right_limit-(pos.x+width+edge)-pad*2-gap*(count-1);
    const float tile=std::clamp(available/count,font*.85f,font*3.2f);
    const float bar_width=tile*count+gap*(count-1)+pad*2;
    const float bar_height=tile+pad*2+font*.72f;
    float bar_x=(display.x-bar_width)*.5f;
    float bar_y=display.y-edge-bar_height;
    if (bar_x < pos.x+width+edge) {
        if (pos.x+width+edge+bar_width <= right_limit+.5f)
            bar_x=pos.x+width+edge;
        else {
            bar_x=std::max(edge,std::min(bar_x,right_limit-bar_width));
            bar_y=std::max(edge,pos.y-edge-bar_height);
        }
    }
    ImGui::SetNextWindowPos({bar_x,bar_y});
    ImGui::SetNextWindowSize({bar_width,bar_height});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2{pad,pad});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,2.f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg,ImVec4{.04f,.15f,.12f,.88f});
    ImGui::PushStyleColor(ImGuiCol_Border,ImVec4{.60f,.78f,.66f,.74f});
    ImGui::Begin("##shared-character-abilities",nullptr,flags);
    auto &buttons=*ImGui::GetWindowDrawList();
    buttons.AddRectFilled({bar_x,bar_y},{bar_x+bar_width,bar_y+std::max(1.f,font*.09f)},brass);
    constexpr const char *pad_keys[]{"RB","LB","LB+RB"};
    for (unsigned i=0;i<count;++i) {
        if (i) ImGui::SameLine(0,gap);
        const auto &slot=slots[i];
        const bool mount_slot = slot.index == extra_ability_slots;
        ImGui::PushID(static_cast<int>(slot.index));
        const auto at=ImGui::GetCursorScreenPos();
        const bool clicked=ImGui::InvisibleButton("##ability",{tile,tile});
        const bool hovered=ImGui::IsItemHovered();
        const char *binding = !controlled ? "" : gamepad ? (mount_slot ? "D-RIGHT" : pad_keys[slot.index]) :
            SDL_GetScancodeName(input.binding(mount_slot ? Action::Mount : class_ability_actions[slot.index]));
        if (!binding) binding="";
        if (controlled && !*binding) binding="--";
        const bool low_resource = !actor->god && slot.available + 1e-9 < slot.cost;
        const ImVec2 end{at.x + tile, at.y + tile};
        const auto &subject = mount_slot ? definition.mount : definition.extra_abilities[slot.index];
        if (!icons.draw(buttons, subject, at, tile, &catalog)) {
            buttons.AddRectFilled(at, end, IM_COL32(32, 39, 50, 255), 3.f);
            buttons.AddRect(at, end, IM_COL32(153, 159, 173, 255), 3.f);
            draw_content_icon_fallback(buttons,catalog,subject,{at.x + tile * .20f, at.y + tile * .16f},tile * .60f);
        }
        if (hovered || low_resource)
            buttons.AddRect(at, end, hovered ? IM_COL32(255, 235, 185, 255) : IM_COL32(213, 126, 91, 255),
                            3.f, ImDrawFlags_None, 1.5f);
        if (mount_slot && actor->mount.riding())
            buttons.AddRect(at, end, IM_COL32(200, 239, 159, 255), 3.f, ImDrawFlags_None, 2.f);
        if (mount_slot && actor->mount.casting()) {
            const float progress = static_cast<float>(1 - slot.cooldown / slot.duration);
            buttons.AddRectFilled({at.x, end.y - font * .19f}, {at.x + tile * progress, end.y},
                                  IM_COL32(223, 194, 105, 255));
        }
        if (slot.cooldown>0 && !slot.hidden && !slot.primed) {
            char remaining[24];
            std::snprintf(remaining,sizeof(remaining),slot.cooldown<10?"%.1f":"%.0f",slot.cooldown<10?slot.cooldown:std::ceil(slot.cooldown));
            const float size=font*.9f;
            const auto extent=ImGui::GetFont()->CalcTextSizeA(size,FLT_MAX,0,remaining);
            const ImVec2 label{at.x + (tile - extent.x) * .5f, at.y + (tile - size) * .5f};
            buttons.AddRectFilled({label.x - 2, label.y}, {label.x + extent.x + 2, label.y + size},
                                  IM_COL32(20, 22, 27, 235), 2.f);
            text(buttons, label, size, IM_COL32_WHITE, remaining);
        } else if (slot.hidden || slot.primed) {
            text(buttons,{at.x+font*.15f,at.y+font*.15f},font*.52f,ink,slot.hidden?"HIDDEN":"PRIMED");
        }
        if (*binding) {
            float key_size=font*.57f;
            auto key_extent=ImGui::GetFont()->CalcTextSizeA(key_size,FLT_MAX,0,binding);
            if (key_extent.x > tile - font * .3f) {
                key_size *= (tile - font * .3f) / key_extent.x;
                key_extent=ImGui::GetFont()->CalcTextSizeA(key_size,FLT_MAX,0,binding);
            }
            const ImVec2 key_at{at.x+tile-key_extent.x-font*.36f,at.y+tile-key_size-font*.22f};
            buttons.AddRectFilled({key_at.x-font*.10f,key_at.y-font*.04f},{key_at.x+key_extent.x+font*.10f,key_at.y+key_size+font*.04f},brass,2.f);
            text(buttons,key_at,key_size,IM_COL32(255,255,244,255),binding);
        }
        if (hovered)
            tooltip(slot,*actor,world,binding,slot.ability&&pool?pool_name(*pool):"Mana");
        if (clicked && interactive && controlled) {
            if (mount_slot)
                world.queue_player_mount(actor->handle);
            else
                world.queue_player_ability(actor->handle,static_cast<AbilitySlot>(slot.index));
        }
        ImGui::PopID();
    }
    const auto inspect_key=SDL_GetScancodeName(input.binding(Action::HudCursor));
    if (controlled && inspect_key && *inspect_key) {
        const std::string hint=std::string("Hold ")+inspect_key+" to inspect";
        const float hint_size=font*.54f;
        const auto extent=ImGui::GetFont()->CalcTextSizeA(hint_size,FLT_MAX,0,hint.c_str());
        text(buttons,{bar_x+(bar_width-extent.x)*.5f,bar_y+pad+tile+font*.12f},hint_size,muted,hint.c_str());
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
}
} // namespace curved
