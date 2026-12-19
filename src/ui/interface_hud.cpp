#include "ui/interface_hud.hpp"
#include "ui/content_interface.hpp"
#include "ui/interface_settings.hpp"
#include "ui/interface_actor.hpp"
#include "app/runtime.hpp"
#include "app/settings.hpp"
#include "content/visuals_content.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <stdexcept>

namespace curved {
using Json=nlohmann::json;
void draw_content_character_hud(AppRuntime &runtime,World &world,Handle viewed,const Input &input,const Settings &settings,
    bool gamepad,bool interactive,Handle target) {
    const auto *actor=world.inspect(viewed);if(!actor)return;
    const auto &catalog=world.catalog();const auto &definition=catalog.units.at(actor->base);
    const bool controlled=viewed==world.possessed();
    const auto icon = [&](std::string_view subject) {
        if (!catalog.visuals_content) return std::string{};
        const auto key = catalog.visuals_content->icon(visual_binding_id(catalog,subject));
        const auto found = catalog.visuals_content->icons.find(key);
        return found == catalog.visuals_content->icons.end() ? std::string{} : runtime.content_ui().vector_image(found->second);
    };
    const auto observe=[&] {
        auto observed=observe_interface_settings(settings,input,runtime);
        auto &caps=observed["capabilities"]=Json::array();
        if(interactive && controlled) {caps.push_back("player.ability");caps.push_back("player.mount");}
        observed["session"]={{"label",world.terrain().recipe().name},{"started",true}};
        auto &hud=observed["hud"];
        hud={{"name",definition.name},{"role",actor->faction>=0?catalog.factions[actor->faction].short_name:""},
            {"controlled",controlled},{"interactive",interactive},{"combat",actor->combat_state.active(world.stats().ticks)},
            {"absorb",world.damage_absorb(viewed)},{"sprinting",actor->sprinting},{"portrait",icon(definition.id)},{"pools",Json::array()},{"abilities",Json::array()}};
        hud["identity"]=std::to_string(viewed.ref);hud["time"]=world.time();
        hud["cast"]=observe_actor_cast(world,*actor);
        if(hud["cast"].value("active",false))hud["cast"]["icon"]=icon(hud["cast"].at("subject").get<std::string>());
        const auto pool=[&](std::string id,Pool kind,double current,double maximum) {
            hud["pools"].push_back({{"id",id},{"kind",static_cast<unsigned>(kind)},{"current",current},{"maximum",maximum}});
        };
        pool("health",Pool::Health,actor->values.health(),actor->values.effective(Value::MaxHealth));
        const auto resource=actor->values.ability_pool();
        if(resource) {
            const auto &values=pool_values[static_cast<unsigned>(*resource)];
            pool("resource",*resource,actor->values.effective(values.current),actor->values.effective(values.capacity));
        }
        pool("stamina",Pool::Stamina,actor->values.stamina(),actor->values.effective(Value::MaxStamina));
        if(actor->water.mouth_wet || actor->water.breath.remaining<179.999)pool("breath",Pool::Mana,actor->water.breath.remaining,180);
        hud["breath_wet"]=actor->water.mouth_wet;
        hud["statuses"]=Json::array();
        for(const auto &effect:actor->debuffs)if(effect.active(world.stats().ticks))
            hud["statuses"].push_back({{"id",effect.id},{"dazed",effect.id==dazed_effect},
                {"remaining",(effect.expires-world.stats().ticks)*limits::step}});
        for(unsigned i=0;i<definition.extra_abilities.size();++i) {
            const auto &id=definition.extra_abilities[i];if(id.empty())continue;
            const auto a=catalog.abilities.find(id);const auto b=catalog.attacks.find(id);
            const auto *ability=a==catalog.abilities.end()?nullptr:&a->second;
            const auto *attack=b==catalog.attacks.end()?nullptr:&b->second;
            if(!ability && !attack)continue;
            const auto separator=id.find(':');
            const double available=ability?(resource?actor->values.effective(pool_values[static_cast<unsigned>(*resource)].current):0):actor->values.mana();
            const auto action=class_ability_actions[i];
            hud["abilities"].push_back({{"slot",i},{"id",id},{"label",ability?ability->name:id.substr(separator==std::string::npos?0:separator+1)},
                {"description",ability?ability->description:""},{"mount",false},{"icon",icon(id)},
                {"binding",controlled?(gamepad?(i==0?"RB":i==1?"LB":"LB+RB"):SDL_GetScancodeName(input.binding(action))):""},
                {"cost",ability?ability->cost:attack->mana_cost},{"available",available},
                {"duration",(ability?ability->cooldown:attack->cooldown)*actor->values.effective(Value::CooldownMultiplier)},
                {"range",ability?ability->range:attack->reach(actor->values)},
                {"cooldown",std::max(0.,actor->ability_ready_at[i]-world.time())},{"god",actor->god},
                {"hidden",ability && ability->kind==AbilityKind::Camouflage && actor->camouflage_until>world.time()},
                {"primed",ability && ((ability->kind==AbilityKind::ConcussiveShot && actor->primed_arrow_until>world.time()) ||
                    (ability->kind==AbilityKind::WoundPoison && actor->primed_poison_until>world.time()))}});
        }
        if(!definition.mount.empty()) {
            const double remaining=actor->mount.casting()?std::max(0.,(actor->mount.since+limits::mount_cast_ticks-world.stats().ticks)*limits::step):0;
            hud["abilities"].push_back({{"slot",extra_ability_slots},{"id",definition.mount},{"label",catalog.mounts.at(definition.mount).name},
                {"description",""},{"mount",true},{"mounted",actor->mount.riding()},{"icon",icon(definition.mount)},
                {"binding",controlled?(gamepad?"D-RIGHT":SDL_GetScancodeName(input.binding(Action::Mount))):""},
                {"cost",0},{"available",0},{"duration",3},{"range",0},{"cooldown",remaining},{"god",false},{"hidden",false},{"primed",false}});
        }
        const auto object=world.object(target);hud["target"]=object?object->name:"";
        hud["cursor_key"]=SDL_GetScancodeName(input.binding(Action::HudCursor));
        return observed;
    };
    const auto admit=[&](const Json &request)->Json {
        if(!interactive || !controlled || world.possessed()!=viewed || !world.inspect(viewed))throw std::runtime_error("This actor cannot receive player commands");
        const auto type=request.at("type").get<std::string>();bool accepted=false;
        if(type=="player.mount")accepted=world.queue_player_mount(viewed);
        else if(type=="player.ability") {
            if(!request.at("slot").is_number_integer() || request.at("slot")<0 || request.at("slot")>=definition.extra_abilities.size())
                throw std::runtime_error("Invalid ability slot index");
            const auto slot=request.at("slot").get<unsigned>();
            if(slot>=definition.extra_abilities.size() || definition.extra_abilities[slot].empty())throw std::runtime_error("This ability slot is unavailable");
            accepted=world.queue_player_ability(viewed,static_cast<AbilitySlot>(slot));
        } else throw std::runtime_error("Unknown player HUD command");
        return {{"accepted",accepted},{"message",accepted?"":"The actor cannot perform that action now"}};
    };
    runtime.content_ui().frame("character","hud",observe,admit,settings.ui_scale,false);
}
} // namespace curved
