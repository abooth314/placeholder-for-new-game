#include "ai/typed_observation.hpp"
#include "ai/autonomous_policy.hpp"
#include "ai/typed_io.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace curved::combat_ai {
namespace {
using Z = std::complex<float>;
constexpr float pi = std::numbers::pi_v<float>;
float finite(float x) { return std::isfinite(x) ? x : 0.f; }
float boolean(bool x) { return x ? 1.f : -1.f; }
// Raw categories are stored as floats. Use the existing unknown bucket
// instead of truncating fractions or converting an out-of-range float.
unsigned category_index(float value,unsigned count) {
    return value>=0 && value<count && value==std::floor(value)?static_cast<unsigned>(value):count;
}
struct Writer {
    std::span<Z> output;
    std::vector<TypedFeature> *schema = nullptr;
    std::string prefix;
    unsigned at = 0;
    void put(std::string_view name, Z value, TypedFeatureKind kind, bool real, bool known=true) {
        if (at >= output.size()) throw std::logic_error("Typed feature schema overflow: " + prefix + std::string(name));
        output[at++] = known ? value : Z{};
        if (schema) schema->push_back({prefix + std::string(name),kind,real});
    }
    void scalar(std::string_view name,float x,float scale=1.f,bool wide=false,bool known=true) {
        put(name,{wide?typed_compress(x,scale):finite(x)/scale,0},TypedFeatureKind::Scalar,true,known);
    }
    void flag(std::string_view name,bool value,bool known=true) {
        put(name,{boolean(value),0},TypedFeatureKind::Boolean,true,known);
    }
    void angle(std::string_view name,float angle,bool known=true) {
        put(name,std::polar(1.f,finite(angle)),TypedFeatureKind::Angle,false,known);
    }
    void vector(std::string_view name,float forward,float right,float scale,bool known=true) {
        put(name,{finite(forward)/scale,finite(right)/scale},TypedFeatureKind::Vector,false,known);
    }
    void category(std::string_view name,unsigned value,unsigned count,bool known=true) {
        const unsigned selected=std::min(value,count);
        for(unsigned i=0;i<=count;++i) {
            std::string label;
            if(schema) label=std::string(name)+"."+std::to_string(i);
            put(label,{boolean(i==selected),0},TypedFeatureKind::Category,true,known);
        }
        flag(schema?std::string(name)+".known":"",known);
    }
    void bits(std::string_view name,std::uint32_t mask,unsigned count,bool known=true) {
        for(unsigned i=0;i<count;++i) {
            std::string label;
            if(schema) label=std::string(name)+"."+std::to_string(i);
            flag(label,(mask&(1U<<i))!=0,known);
        }
    }
    void key(std::string_view name,std::uint64_t id,bool known=true) {
        for(unsigned stream=0;stream<2;++stream) {
            std::string label;
            if(schema) label=std::string(name)+"."+std::to_string(stream);
            put(label,typed_identity(id,stream),TypedFeatureKind::Identity,false,known && id!=0);
        }
        flag(schema?std::string(name)+".known":"",known && id!=0);
    }
    void pool(std::string_view name,float current,float capacity,float scale,bool known=true) {
        put(name,typed_pool(current,capacity,scale),TypedFeatureKind::Pool,false,known && capacity>0);
        flag(schema?std::string(name)+".present":"",capacity>0,known);
        scalar(schema?std::string(name)+".excess":"",current-std::clamp(current,0.f,std::max(0.f,capacity)),scale,true,known);
    }
    void timer(std::string_view name,const TypedInterval &t,bool observed=true) {
        put(name,typed_timer(t.remaining,t.duration,1.f),TypedFeatureKind::Timer,false,observed && t.duration_known);
        scalar(schema?std::string(name)+".remaining":"",t.remaining,1.f,true,observed);
        flag(schema?std::string(name)+".duration_known":"",t.duration_known!=0,observed);
        flag(schema?std::string(name)+".active":"",t.active!=0,observed);
    }
    void pad() {
        while(at<output.size()) {
            const auto label=schema?"padding."+std::to_string(at):std::string{};
            put(label,{},TypedFeatureKind::Padding,true);
        }
    }
};

unsigned self_features(const AutonomousObservation &o,std::span<Z> out,std::vector<TypedFeature> *schema) {
    const auto &s=o.self;const auto &f=o.typed.self;
    Writer w{out,schema,schema?"self.":""};
    w.pool("health",s[AutoHealth],s[AutoMaxHealth],100);
    w.pool("resource",s[AutoResource],s[AutoMaxResource],100);
    w.category("resource_kind",f.resource,7,f.valid!=0);
    w.pool("stamina",s[AutoStamina],s[AutoMaxStamina],100);
    w.angle("yaw",s[AutoYaw]);w.angle("pitch",s[AutoPitch]);
    w.vector("velocity.fr",s[AutoVelocityForward],s[AutoVelocityRight],8);
    w.scalar("velocity.up",s[AutoVelocityUp],8);w.flag("grounded",s[AutoGrounded]!=0);
    w.vector("platform.velocity.fr",s[AutoPlatformForward],s[AutoPlatformRight],8,f.valid && s[AutoPlatformPresent]!=0);
    w.scalar("platform.velocity.up",s[AutoPlatformUp],8,false,f.valid && s[AutoPlatformPresent]!=0);
    w.flag("platform.present",s[AutoPlatformPresent]!=0);
    w.scalar("speed.base",s[AutoBaseWalkSpeed]);
    w.scalar("speed.forward",s[AutoBaseWalkSpeed]+s[AutoEffectiveForwardSpeed]);
    w.scalar("speed.side",s[AutoEffectiveSideSpeed]);w.scalar("look.rate_limit",s[AutoLookRateLimit],pi);
    for(unsigned i=0;i<4;++i) {
        static constexpr std::array names{"jump","sprint","swim","air"};
        const float value=s[AutoJumpCapacity+i];
        w.scalar(names[i],value,8);w.flag(schema?std::string(names[i])+".available":"",value>0);
    }
    w.put("mount.state",{boolean(s[AutoMounted]!=0),boolean(s[AutoMountCasting]!=0)},TypedFeatureKind::Boolean,false);
    w.flag("mount.available",s[AutoMountAvailable]!=0);
    w.scalar("water.depth",s[AutoWaterDepth],4,true,f.valid && f.water_present);
    w.flag("water.present",f.water_present,f.valid);w.flag("water.submerged",f.submerged,f.valid);
    w.category("water.mode",f.water_mode,6,f.valid);
    w.pool("breath",s[AutoBreath],f.breath_capacity,180,f.valid);
    w.put("control.vehicle_seat",{boolean(s[AutoVehicle]!=0),boolean(s[AutoSeat]!=0)},TypedFeatureKind::Boolean,false);
    static constexpr std::array timer_names{"mount.cast","weapon.windup","weapon.recovery","weapon.phase",
        "disable","recoil","ability.rb.cooldown","ability.lb.cooldown","ability.both.cooldown",
        "primary.cooldown","secondary.cooldown","rune.hold"};
    for(unsigned i=0;i<typed_timer_count;++i) w.timer(timer_names[i],f.timers[i],f.valid);
    w.scalar("guard.amount",s[AutoGuard]);
    // Unknown duration never erases the actually observed elapsed measurement.
    w.scalar("weapon.elapsed",s[AutoDraw],1,true);
    w.scalar("previous.look.yaw",s[AutoLastLookYaw],pi);w.scalar("previous.look.pitch",s[AutoLastLookPitch],pi);
    w.vector("previous.move.fr",s[AutoLastMoveForward],s[AutoLastMoveRight],1);
    const bool measured=typed_measurement_known(o);
    w.scalar("measured.yaw_change",s[AutoMeasuredYaw],pi,false,measured);
    w.scalar("measured.pitch_change",s[AutoMeasuredPitch],pi,false,measured);
    w.vector("measured.displacement.fr",s[AutoMeasuredForward],s[AutoMeasuredRight],1,measured);
    w.scalar("measured.displacement.up",s[AutoMeasuredUp],1,false,measured);
    w.flag("command.valid",s[AutoCommandAccepted]>0);
    w.scalar("measurement.interval",f.measurement_seconds,1,false,measured);
    w.scalar("measurement.age",s[AutoOutcomeBegin+autonomous_triggers],1,true,measured);
    w.flag("measurement.known",measured,f.valid);
    w.bits("requests.previous",f.requested,typed_requests,f.valid);
    w.bits("requests.accepted",f.accepted,typed_requests,measured);
    w.bits("requests.eligible",typed_request_mask(o),typed_requests);
    w.category("body.class",category_index(s[AutoClass],7),7);
    w.key("team.identity",f.faction,f.valid);
    w.scalar("life.seed.real",s[AutoLifeSeedReal]);w.scalar("life.seed.imag",s[AutoLifeSeedImag]);
    for(unsigned i=0;i<24;++i) {
        const float height=s[AutoTerrainBegin+2*i];const bool clear=s[AutoTerrainBegin+2*i+1]!=0;
        const bool supported=f.valid && f.support[i];
        const auto prefix=schema?"terrain."+std::to_string(i):std::string{};
        w.put(prefix,typed_terrain(height,clear),TypedFeatureKind::Terrain,false,supported);
        w.flag(schema?prefix+".support":"",supported,f.valid);
        w.flag(schema?prefix+".clear":"",clear,supported);
    }
    for(unsigned i=0;i<4;++i) {
        const auto &a=f.abilities[i];const unsigned at=AutoAbilityBegin+std::min(i,2U)*8;
        const auto prefix=schema?"ability."+std::to_string(i):std::string{};
        w.flag(schema?prefix+".present":"",a.present,f.valid);
        w.scalar(schema?prefix+".cost_fraction":"",a.capacity>0?a.cost/a.capacity:0.f,1,false,a.cost_known && a.capacity>0);
        w.scalar(schema?prefix+".cost_amount":"",a.cost,100,true,a.cost_known);
        w.flag(schema?prefix+".cost_known":"",a.cost_known,f.valid);
        w.flag(schema?prefix+".cost_pool_present":"",a.capacity>0,a.cost_known);
        w.category(schema?prefix+".resource":"",a.resource,7,a.cost_known);
        w.pool(schema?prefix+".cost_pool":"",a.current,a.capacity,100,a.cost_known && a.resource!=0);
        w.category(schema?prefix+".kind":"",a.kind,25,a.present);
        w.key(schema?prefix+".identity":"",a.identity,a.present);
        if(i<3) {
            w.scalar(schema?prefix+".reach":"",s[at+2],8,true,a.present);
            w.scalar(schema?prefix+".radius":"",s[at+3],8,true,a.present);
            w.flag(schema?prefix+".ready":"",s[at+4]!=0,a.present);
        }
    }
    w.category("weapon.phase",category_index(s[AutoAbilityBegin+25],6),6);
    w.category("weapon.style",category_index(s[AutoAbilityBegin+26],5),5);
    w.scalar("weapon.reach",s[AutoAbilityBegin+27],8,true);
    w.scalar("weapon.minimum_range",s[AutoAbilityBegin+28],8,true);
    w.scalar("projectile.speed",s[AutoAbilityBegin+29],16,true);
    w.flag("projectile.present",s[AutoAbilityBegin+29]>0);
    w.bits("capability",f.capabilities,32,f.valid);
    w.flag("mechanical",s[AutoAbilityBegin+33]!=0);w.scalar("body.radius",s[AutoAbilityBegin+34],1);
    w.flag("combat.active",f.in_combat,f.valid);w.scalar("combat.elapsed",f.combat_seconds,1,true,f.valid);
    w.scalar("idle.elapsed",f.idle_seconds,1,true,f.valid);
    w.flag("route.failed",s[AutoAbilityBegin+37]!=0);w.flag("route.awaiting",s[AutoAbilityBegin+38]!=0);
    w.flag("goal.present",s[AutoContextBegin]!=0);w.flag("use.accepted",s[AutoContextBegin+1]!=0);
    const float cap=s[AutoContextBegin+6];
    w.pool("score.own",s[AutoContextBegin+2]*std::max(1.f,cap),cap,100,cap>0);
    w.pool("score.opposing",s[AutoContextBegin+3]*std::max(1.f,cap),cap,100,cap>0);
    w.scalar("score.own.uncapped",s[AutoContextBegin+2],100,true,cap<=0);
    w.scalar("score.opposing.uncapped",s[AutoContextBegin+3],100,true,cap<=0);
    w.flag("score.cap_known",cap>0);w.scalar("match.seconds_left",s[AutoContextBegin+4],60,true);
    w.flag("match.duration_known",false);w.flag("carrying",s[AutoContextBegin+5]!=0);
    const auto used=w.at;w.pad();return used;
}

unsigned object_features(const AutonomousObservation &o,unsigned index,std::span<Z> out,
                         std::vector<TypedFeature> *schema) {
    const auto &r=o.objects[index];const auto &f=o.typed.objects[index];
    const bool present=r[AutoPresent]>0, actor=f.valid && f.actor, state=f.valid && f.state_known;
    if(!present && !schema) { std::fill(out.begin(),out.end(),Z{});return typed_object_columns; }
    Writer w{out,schema,schema?"object."+std::to_string(index)+".":""};
    w.flag("present",true,present);
    w.category("kind",category_index(r[AutoKind]-1,7),7,present);
    w.vector("position.fr",r[AutoForward],r[AutoRight],16,present && f.direction_known);
    w.scalar("position.up",r[AutoUp],8,true,present && f.direction_known);
    w.scalar("distance.ambient",r[AutoDistance],16,true,present);
    w.flag("direction.known",f.direction_known,present);
    w.vector("velocity.fr",r[AutoObjectVelocityForward],r[AutoObjectVelocityRight],8,present && f.velocity_known);
    w.scalar("velocity.up",r[AutoObjectVelocityUp],8,false,present && f.velocity_known);
    w.flag("velocity.known",f.velocity_known,present);
    w.scalar("observation.age",std::max(0.f,r[AutoAge]),1,true,present && r[AutoAge]>=0);
    w.flag("observation.age_known",r[AutoAge]>=0,present);
    const unsigned relation=r[AutoRelation]<0?0:r[AutoRelation]>0?2:1;
    w.category("relation",relation,3,present && (actor || state));w.flag("visible",r[AutoVisible]!=0,present);
    w.pool("health",r[AutoHealthFraction]*r[AutoHealthCapacity],r[AutoHealthCapacity],100,present && state && r[AutoHealthCapacity]>0);
    w.angle("health.fraction",pi*r[AutoHealthFraction],present && state && r[AutoHealthCapacity]<=0);
    w.flag("health.capacity_known",r[AutoHealthCapacity]>0,present && state);
    w.angle("facing.yaw",r[AutoFacingYaw],present && f.orientation_known && f.direction_known);
    w.angle("facing.pitch",r[AutoFacingPitch],present && f.orientation_known);
    w.flag("facing.known",f.orientation_known,present);
    w.scalar("body.radius",r[AutoRadius],1,false,present && actor && state);
    w.scalar("interaction.radius",r[AutoRadius],4,true,present && !actor);
    w.scalar("weapon.reach",r[AutoReach],8,true,present && actor && state);
    w.category("body.class",category_index(r[AutoClassId]-1,7),7,present && actor && state);
    w.category("weapon.style",category_index(r[AutoWeaponKind],5),5,present && actor && state);
    w.scalar("guard.amount",r[AutoGuardRaised],1,false,present && actor && state);
    w.scalar("weapon.elapsed",r[AutoDrawing],1,true,present && actor && state);
    w.category("weapon.phase",category_index(r[AutoStateBegin+2],6),6,present && actor && state);
    const auto interval=[&](float remaining,float duration,bool known) {
        return TypedInterval{remaining,duration,known?1U:0U,remaining>0?1U:0U};
    };
    w.timer("weapon.windup",interval(r[AutoWindupLeft],f.windup_duration,f.windup_known),present && actor && state);
    w.timer("weapon.recovery",interval(r[AutoRecoveryLeft],f.recovery_duration,f.recovery_known),present && actor && state);
    w.timer("weapon.phase",interval(std::max(0.f,f.phase_duration-r[AutoDrawing]),f.phase_duration,f.phase_known),present && actor && state);
    w.flag("airborne",r[AutoAirborne]!=0,present && actor && state);
    w.flag("mounted",r[AutoMountedContact]!=0,present && actor && state);
    w.flag("focus.eligible",r[AutoFocusEligible]>0,present);
    w.flag("goal.eligible",r[AutoGoalEligible]>0,present);
    w.flag("use.eligible",r[AutoUseEligible]>0,present);
    w.flag("occupied",r[AutoOccupied]!=0,present && state);
    w.key("identity",f.identity,present && f.valid);
    w.bits("actor.capability",f.capabilities,32,present && actor && state);
    w.flag("actor.mechanical",r[AutoStateBegin+1]!=0,present && actor && state);
    w.timer("actor.cooldown",interval(r[AutoStateBegin+3],0,false),present && actor && state);
    w.pool("actor.stamina",r[AutoStateBegin+4],f.stamina_capacity,100,present && actor && state && f.stamina_capacity>0);
    w.scalar("actor.stamina.amount",r[AutoStateBegin+4],100,true,present && actor && state && f.stamina_capacity<=0);
    w.flag("actor.mount_casting",r[AutoStateBegin+5]!=0,present && actor && state);
    w.flag("actor.combat.active",f.in_combat,present && actor && state);
    w.scalar("actor.combat.elapsed",f.combat_seconds,1,true,present && actor && state);
    w.scalar("actor.idle.elapsed",f.idle_seconds,1,true,present && actor && state);
    w.flag("actor.sneaking",r[AutoStateBegin+7]!=0,present && actor && state);
    w.scalar("actor.height",r[AutoStateBegin+8],2,false,present && actor && state);
    for(unsigned i=0;i<3;++i) w.timer(schema?"actor.status."+std::to_string(i):"",interval(r[AutoStateBegin+9+i],0,false),present && actor && state);
    w.scalar("actor.ward_health",r[AutoStateBegin+12],100,true,present && actor && state);
    w.flag("actor.ward_capacity_known",false,present && actor && state);
    w.category("scene.kind",f.fine_kind,13,present && !actor && f.valid);
    constexpr unsigned scene=typed_scene_state;
    w.flag("state.known",state,present);
    for(unsigned i=0;i<5;++i) {
        static constexpr std::array names{"scene.available","scene.contested","scene.carried","scene.dropped","scene.breached"};
        w.flag(names[i],r[scene+1+i]!=0,present && !actor && state);
    }
    w.angle("scene.progress",pi*r[scene+6],present && !actor && state);
    w.scalar("scene.seconds",f.scene_seconds,1,true,present && !actor && state);
    w.flag("scene.timer_duration_known",false,present && !actor && state);
    w.category("scene.variant",f.variant>=0?static_cast<unsigned>(f.variant):16,16,present && !actor && f.valid);
    // Preserve out-of-range variant identities without introducing an ordering.
    w.key("scene.variant_identity",0x5641520000000000ULL|static_cast<std::uint32_t>(f.variant),present && !actor && f.valid);
    w.category("scene.knowledge",f.knowledge,3,present && !actor && f.valid);
    w.flag("current.goal",f.current_goal,present && f.valid);w.flag("current.focus",f.current_focus,present && f.valid);
    w.key("parent.identity",f.parent,present && !actor && state);
    w.flag("parent.is_goal",r[scene+14]!=0,present && !actor && state);
    w.scalar("scene.move_capacity",r[scene+15],8,false,present && !actor && state);
    w.scalar("scene.weapon_range",r[scene+16],8,true,present && !actor && state);
    w.flag("scene.mobile",r[scene+17]!=0,present && !actor && state);
    w.flag("scene.launcher",r[scene+18]!=0,present && !actor && state);
    const auto used=w.at;w.pad();if(!present) std::fill(out.begin(),out.end(),Z{});return used;
}
} // namespace

float typed_compress(float value,float scale) { return .5f*std::asinh(finite(value)/scale); }
Z typed_pool(float current,float capacity,float scale) {
    if(!(capacity>0) || !std::isfinite(capacity)) return {};
    return std::polar(typed_compress(capacity,scale),pi*std::clamp(finite(current)/capacity,0.f,1.f));
}
Z typed_timer(float remaining,float duration,float scale) {
    if(!(duration>0) || !std::isfinite(duration)) return {};
    return std::polar(typed_compress(duration,scale),pi*std::clamp(1.f-finite(remaining)/duration,0.f,1.f));
}
Z typed_terrain(float height,bool clear) {
    const float x=finite(height)/4.f,r=.25f+typed_compress(std::abs(height),4.f);
    const float length=std::sqrt(x*x+1.f);
    if(std::isfinite(length)) return r*Z{x,boolean(clear)}/length;
    return (r/std::hypot(x,1.f))*Z{x,boolean(clear)};
}
Z typed_identity(std::uint64_t key,unsigned stream) {
    if(!key) return {};
    auto h=key+0x9e3779b97f4a7c15ULL*(stream+1);
    h=(h^(h>>30))*0xbf58476d1ce4e5b9ULL;h=(h^(h>>27))*0x94d049bb133111ebULL;h^=h>>31;
    const double unit=static_cast<double>(h>>11)*(1./9007199254740992.);
    return std::polar(1.f,static_cast<float>(2*std::numbers::pi*unit));
}
void encode_typed_observation(const AutonomousObservation &o,std::span<Z> output) {
    if(output.size()!=typed_input_columns) throw std::invalid_argument("Typed observation size mismatch");
    if(!finite_typed_observation(o)) throw std::invalid_argument("Nonfinite typed observation");
    self_features(o,output.first(typed_self_columns),nullptr);
    for(unsigned row=0;row<typed_object_count;++row)
        object_features(o,row,output.subspan(typed_self_columns+row*typed_object_columns,typed_object_columns),nullptr);
}
const std::vector<TypedFeature> &typed_feature_schema() {
    static const auto schema=[] {
        std::vector<TypedFeature> fields;fields.reserve(typed_input_columns);
        auto packet=std::make_unique<TypedPacket>();auto observation=std::make_unique<AutonomousObservation>();
        self_features(*observation,std::span(*packet).first(typed_self_columns),&fields);
        for(unsigned row=0;row<typed_object_count;++row)
            object_features(*observation,row,std::span(*packet).subspan(typed_self_columns+row*typed_object_columns,typed_object_columns),&fields);
        return fields;
    }();return schema;
}
std::array<unsigned,2> typed_used_columns() {
    auto packet=std::make_unique<TypedPacket>();auto observation=std::make_unique<AutonomousObservation>();
    observation->objects[0][AutoPresent]=1;
    return {self_features(*observation,std::span(*packet).first(typed_self_columns),nullptr),
        object_features(*observation,0,std::span(*packet).subspan(typed_self_columns,typed_object_columns),nullptr)};
}
void typed_retain_slots(std::span<std::uint64_t> slots,std::span<const std::uint64_t> admitted) {
    for(auto &id:slots) if(id && std::ranges::find(admitted,id)==admitted.end()) id=0;
}
unsigned typed_bind_slot(std::span<std::uint64_t> slots,std::uint64_t id) {
    if(!id) throw std::invalid_argument("A typed slot requires a lifetime identity");
    auto at=std::ranges::find(slots,id);if(at!=slots.end()) return static_cast<unsigned>(at-slots.begin());
    at=std::ranges::find(slots,std::uint64_t{0});
    if(at==slots.end()) throw std::logic_error("Typed object admission exceeded its slot capacity");
    *at=id;return static_cast<unsigned>(at-slots.begin());
}
} // namespace curved::combat_ai
