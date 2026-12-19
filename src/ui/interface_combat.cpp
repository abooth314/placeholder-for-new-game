#include "ui/interface_combat.hpp"
#include "ui/combat_inspection_schema.hpp"
#include "ui/combat_target_debug.hpp"
#include "ui/combat_signal.hpp"
#include "ui/ref_id.hpp"
#include "ui/content_interface.hpp"
#include "ui/interface/immediate.hpp"
#include "app/runtime.hpp"
#include "ai/typed_io.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <numbers>
#include <stdexcept>
namespace curved {
namespace {
using Json=nlohmann::json;using namespace combat_ai;using namespace combat_inspection;
template<class... Args>std::string text(const char *format,Args... args){char buffer[512]{};std::snprintf(buffer,sizeof(buffer),format,args...);return buffer;}
struct Rows {
    Json data=Json::array();
    void value(std::string_view label,float real,std::string_view help,std::optional<float> imaginary={},bot_ui::Form form=bot_ui::Form::Rectangular) {
        data.push_back({{"label",label},{"real",real},{"imaginary",imaginary?Json(*imaginary):Json()},{"polar",form==bot_ui::Form::Polar},{"help",help}});
    }
    void score(unsigned index,std::string_view label,float score,bool allowed,bool chosen,std::string_view help) {
        data.push_back({{"index",index},{"label",label},{"score",score},{"state",chosen?2:allowed?1:0},{"help",help}});
    }
};
// These adapters describe saved native channels, never rerun inference or
// change weights. Only the visible bounded table range reaches the presenter.
Json scalar_rows(const Observation &,const NetworkLayout &,unsigned,unsigned);
Json perception_rows(const DecisionTrace &);
Json ground_rows(const Observation &,const NetworkLayout &,unsigned);
Json effect_rows(const Observation &,unsigned,unsigned);
Json contact_rows(const DecisionTrace &,const std::array<const char *,classes> &,unsigned);
struct VectorSource {std::span<const float> values;unsigned components=1,polar=0;std::string help;};
struct Inspection {
    const World &world;const Actor &actor;const Profile *profile;const DecisionTrace *trace;const Learner *learner;CombatInspectorState &state;
    std::array<const char *,classes> class_names{};std::map<std::string,VectorSource,std::less<>> vectors;
    Json descriptors=Json::array();std::map<std::string,Json,std::less<>> cache;
    std::unique_ptr<TypedPacket> packet;std::map<std::string,std::vector<unsigned>,std::less<>> typed_visible;
    bool layers_available=true;
    Inspection(const World &w,const Actor &a,const Profile *p,const DecisionTrace *t,const Learner *l,CombatInspectorState &s):world(w),actor(a),profile(p),trace(t),learner(l),state(s) {
        if(learner)for(const auto &[base,unit]:world.catalog().units){unsigned index=0;if(learner->profile(base,index) && index<classes)class_names[index]=unit.name.c_str();}
        if(!trace)return;
        if(trace->autonomous) {
            const auto &a=*trace->autonomous;const auto memory=std::span(a.output.memory);
            if(learner && learner->field_policy())for(unsigned stage=0;stage<3;++stage) {
                const auto id=std::to_string(stage),name="LSTM "+std::to_string(stage+1);
                vector("memory","hidden-"+id,name+" hidden (8 complex)",memory.subspan(32*stage,16),2,"Complex output for this stage after the periodic update.");
                vector("memory","cell-"+id,name+" cell (8 complex)",memory.subspan(32*stage+16,16),2,"Persistent complex state for this pilot and stage.");
            } else if(a.output.typed_clocked)for(unsigned stage=0;stage<3;++stage) {
                vector("memory","hidden-"+std::to_string(stage),"LSTM "+std::to_string(stage+1)+" hidden (384 complex)",memory.subspan(2*stage*typed_width,2*typed_width),2,"Complex hidden output. The deeper layers blend updates using learned periodic real gates.");
                vector("memory","cell-"+std::to_string(stage),"LSTM "+std::to_string(stage+1)+" cell (384 complex)",memory.subspan(2*typed_state_cells+2*stage*typed_width,2*typed_width),2,"Independent complex cell memory for this pilot and layer.");
            } else {
                vector("memory","fast-hidden","Fast hidden (384 complex)",memory.first(768),2,"Fast recurrent output; updated on every decision.");
                vector("memory","slow-hidden","Slow hidden (256 complex)",memory.subspan(768,512),2,"Slow recurrent output; also updated on every decision.");
                vector("memory","fast-cell","Fast cell",memory.subspan(1280,768),2,"Internal fast complex memory.");
                vector("memory","slow-cell","Slow cell",memory.subspan(2048,512),2,"Internal slow complex memory.");
            }
        } else {
            const auto &l=trace->layers;const auto &layout=network_layout(combat_model(learner->weight_set()).size);const auto c=l.components;const std::span input(l.dense_input);
            layers_available=(c==1 || c==2) && c==layout.components() && input.size()>=layout.encoded_features*c && l.encoded.size()>=layout.width*c && l.decision.size()>=layout.width*c;
            for(const auto *values:{&l.previous_hidden,&l.previous_cell,&l.input_gate,&l.forget_gate,&l.candidate,&l.output_gate,&l.hidden,&l.cell})layers_available&=values->size()>=layout.memory_words();
            if(c==2)layers_available&=l.residual.size()>=layout.residual_width*c;
            if(!layers_available)return;
            const auto channels=[&](unsigned offset,unsigned count){return input.subspan(c*offset,c*count);};
            constexpr std::array names{"Friendly contact pool","Hostile contact pool","Own buff pool","Own debuff pool","Inspected buff pool","Inspected debuff pool"};unsigned offset=scalar_features;
            for(unsigned i=0;i<names.size();++i){const auto count=i<2?contact_width:effect_width;vector("input","pool-"+std::to_string(i),names[i],channels(offset,count),c,layout.duel && i<2?"Phase-aware attention over contact rows.":"Shared row encoder summed across the corresponding observations.");offset+=count;}
            if(input.size()/c>=offset+2*contact_width){vector("input","current-enemy","Current enemy",channels(offset,contact_width),c,"Encoded current target when visible.");vector("input","other-enemy","Other nearby enemy",channels(offset+contact_width,contact_width),c,"Encoded nearest other visible enemy.");}
            if(c==2)vector("input","neutral-pool","Neutral contact pool",channels(offset+2*contact_width,contact_width),c,layout.duel?"Phase-aware attention over nearby neutral contacts.":"Shared row encoder summed across nearby neutral contacts.");
            if(layout.duel)vector("input","timing","Weapon timing",channels(offset+3*contact_width,timing_features),c,"Wind-up and recovery, followed by pairs of own and enemy guard break, recoil and disable times.");
            if(layout.perception)vector("input","perception","Perception context",channels(layout.perception_column(),layout.perception_columns()),c,"Circular headings, search controls, sweep age, occupancy and mount state. The first five complex channels are target yaw, look yaw, near arc, far arc and search direction; later channels are rectangular measurement pairs.",c==2?5:0);
            vector("input","encoded","Dense output",l.encoded,c,layout.duel?"Magnitude-bounded complex representation feeding all three LSTM blocks.":"Learned representation with negative components clipped to zero. Feeds all three LSTM blocks.");
            const unsigned width=l.encoded.size()/c;const std::array sizes{width,width/2,width/2};unsigned first=0;
            for(unsigned i=0;i<3;++i) {
                const auto group="lstm-"+std::to_string(i);const auto add=[&](std::string key,std::string name,const auto &data,std::string help,bool polar=false){vector(group,group+"-"+key,name,std::span(data).subspan(first*c,sizes[i]*c),c,std::move(help),polar && c==2?sizes[i]:0);};
                add("previous-hidden","Previous hidden state",l.previous_hidden,"The block's previous output, supplied as recurrent input.");add("previous-cell","Previous cell state",l.previous_cell,"Memory carried in from the previous decision.");
                add("input","Input gate",l.input_gate,"Controls the new candidate write. Complex magnitude scales the write and phase rotates it; a real model uses a scalar gate.",true);
                add("forget","Forget gate",l.forget_gate,"Controls carried memory. Complex magnitude below one decays the previous state while phase rotates it; a real model uses a scalar retention gate.",true);
                add("candidate","Candidate",l.candidate,"Proposed new information to store.");add("output","Output gate",l.output_gate,"Controls exposed hidden state. Complex magnitude scales it and phase rotates it; a real model uses a scalar output gate.",true);
                add("cell","New cell state",l.cell,"The memory carried into the next decision.");add("hidden","New hidden state",l.hidden,"Feeds the decision dense layer and the next decision.");first+=sizes[i];
            }
            if(c==2)vector("decision","residual","Parallel decision branch",l.residual,c,"Combines the current encoder output with the new LSTM state.");vector("decision","decision","Dense output",l.decision,c,"Learned representation feeding the combat, target and sensing scores.");
        }
    }
    void vector(std::string group,std::string key,std::string label,std::span<const float> data,unsigned components,std::string help,unsigned polar=0) {
        vectors.emplace(key,VectorSource{data,components,polar,help});descriptors.push_back({{"group",group},{"id",key},{"label",label},{"count",data.size()/components},{"help",help}});
    }
    const std::vector<unsigned> &typed_indices(const Json &query) {
        if(learner && learner->field_policy())throw std::runtime_error("Field uses compact measurements");
        const auto search=query.value("search",std::string{});if(search.size()>255)throw std::runtime_error("Typed input search is too long");
        auto [it,fresh]=typed_visible.try_emplace(search);if(fresh){ImGuiTextFilter filter(search.c_str());const auto &schema=typed_feature_schema();for(unsigned i=0;i<schema.size();++i)if(filter.PassFilter(schema[i].name.c_str()))it->second.push_back(i);}return it->second;
    }
    Json rows(const Json &query);
    Json observed(float inset);
};

Json scalar_rows(const Observation &input,const NetworkLayout &layout,unsigned first,unsigned end){Rows result;
            for (unsigned i = first; i < end; ++i) {
                const char *name = scalar_labels[i];
                float real = input[i];
                std::optional<float> imaginary;
                auto form = bot_ui::Form::Rectangular;
                std::string explanation(scalar_help(i));
                if (i == AimYawError) {
                    name = "Reserved look-yaw scalar";
                    real = 0;
                    explanation = "This former wrapped-angle encoder column is fixed to zero. The held-look heading is supplied by the dedicated look-yaw phase input.";
                }
                if (layout.full_complex) {
                    if (i == TargetBearingCos) { name = "Enemy bearing phase"; imaginary = input[TargetBearingSin]; form = bot_ui::Form::Polar; }
                    if (i == TargetVelocityForward) { name = "Enemy forward + i right velocity"; imaginary = input[TargetVelocityRight]; }
                    if (i == SenseReplySlot) { name = "Reply slot + i group"; imaginary = input[SenseReplyGroup]; }
                    if (layout.duel) {
                        if (i == 6) { name = "Forward + i right velocity"; imaginary = input[5]; }
                        if (i == AimForward) { name = "Aim hit forward + i right"; imaginary = input[AimRight]; }
                        if (i == ProjectileForward) { name = "Projectile forward + i right"; imaginary = input[ProjectileRight]; }
                        if (i == ObjectiveForward) { name = "Objective forward + i right"; imaginary = input[ObjectiveRight]; }
                        if (i == ChannelForward) { name = "Channeler forward + i right"; imaginary = input[ChannelRight]; }
                        if (i == DestinationForward) { name = "Destination forward + i right"; imaginary = input[DestinationRight]; }
                    }
                    if (imaginary)
                        explanation += " One complete complex encoder channel; real and imaginary components are shown together. Separate scalar copies elsewhere are also inputs to the existing model.";
                }
                result.value(name, real, explanation, imaginary, form);
            }
return result.data;}
Json perception_rows(const DecisionTrace &trace){Rows result;
    constexpr std::array labels{"Target yaw cosine", "Target yaw sine", "Look yaw cosine", "Look yaw sine",
        "Near arc real", "Near arc imaginary", "Far arc real", "Far arc imaginary", "Direction real", "Direction imaginary",
        "Lower height control", "Upper height control", "Sweep age", "Sweep due", "Allied slot occupancy", "Hostile slot occupancy",
        "Neutral slot occupancy", "Allies found", "Hostiles found", "Neutrals found", "Allies admitted", "Hostiles admitted",
        "Neutrals admitted", "Allies deferred", "Hostiles deferred", "Neutrals deferred", "Mounted", "Mounting",
        "Mount cast time left", "Mount available", "Water real", "Water imaginary",
        "Friendly actors in search", "Visible enemies in search", "Visible neutrals in search"};
    static_assert(labels.size() == ObservationFeatures - TerrainFeatures);
    constexpr std::array pair_labels{"Near arc", "Far arc", "Search direction", "Lower + i upper height",
        "Sweep age + i due", "Friendly + i enemy occupancy", "Neutral occupancy + i friendlies found",
        "Enemies + i neutrals found", "Friendly + i enemy admissions", "Neutral admissions + i friendly capacity",
        "Enemy + i neutral capacity", "Mounted + i mounting", "Mount cast time + i availability"};
    constexpr std::array meanings{
        "Inner search boundary. Magnitude times 500 m gives ground radius; phase gives half-width 180° minus absolute phase. Zero phase means a full circle. A zero radius starts at the scanner. Reversing near/far radii requests farthest-first admission.",
        "Outer search boundary. Magnitude times 500 m gives ground radius, capped at 500 m. Phase gives half-width 180° minus absolute phase. The separate search direction orients the footprint. Native geometry may constrain the executed shape.",
        "Unit complex bearing relative to the scanner's body: 0° forward, positive toward its right. Magnitude is ignored when decoded. A near-zero value preserves the previous valid direction.",
        "One rectangular input with independent lower (real) and upper (imaginary) normal-height bounds. Multiply each by 60 m relative to the scanner's feet. Reversed controls favor higher candidates.",
        "Real: elapsed ticks since the executed sweep divided by 30 plus elapsed ticks. Imaginary: 1 when a new perception decision is due. This is an input pair, not a direction.",
        "Real: occupied friendly-admission slots / 10. Imaginary: occupied enemy-admission slots / 10. Occupancy counts retained identities, including last-seen or known-dead records until release.",
        "Real: occupied neutral-admission slots / 5. Imaginary: newly found friendly actors / 10 in this sweep. These are separate measurements packed into one complex channel.",
        "Real: newly found enemies / 10. Imaginary: newly found neutrals / 5 in this sweep. These admission counters are capacity-limited; the three area counts below are independent of slot capacity.",
        "Real: friendly admissions / 10. Imaginary: enemy admissions / 10 since this sweep began. An admission fills an empty retained slot.",
        "Real: neutral admissions / 5. Imaginary: 1 when the friendly group has no free retained slot. A capacity flag does not reveal unseen actors.",
        "Real: enemy-group capacity flag. Imaginary: neutral-group capacity flag. One means that group has no free retained slots; zero means admission capacity remains.",
        "Real: 1 while riding. Imaginary: 1 during a native mount cast. These independent state flags share one complex input.",
        "Real: remaining mount-cast seconds / 3. Imaginary: 1 when native support, combat, indoor and mode rules permit beginning a mount cast after stopping."};
    static_assert(pair_labels.size() * 2 == search_context_features && meanings.size() == pair_labels.size());
    constexpr const char *heading_help = "Unit complex heading. Real is cosine and imaginary is sine of the angle. Shows magnitude and phase in degrees; this representation remains in use after Fourier aim removal. A zero vector means no heading was supplied.";
    constexpr const char *water_help = "One polar water/breath input. Magnitude 0.5 = dry, 1 = wet/surface, 1.5 = mouth submerged. Angle 0° = empty breath and 90° = full breath. Tiny real values near 90° are floating-point cosine roundoff.";
    const auto &input = trace.input.observation;
    const bool complex = trace.layers.components == 2;
        if (complex) {
            result.value("Target yaw phase", input[TargetYawCos], heading_help, input[TargetYawSin], bot_ui::Form::Polar);
            result.value("Look yaw phase", input[LookYawCos], heading_help, input[LookYawSin], bot_ui::Form::Polar);
            for (unsigned pair = 0; pair < pair_labels.size(); ++pair) {
                const unsigned first = SearchNearReal + 2 * pair;
                result.value(pair_labels[pair], input[first], meanings[pair], input[first + 1],
                              pair < 3 ? bot_ui::Form::Polar : bot_ui::Form::Rectangular);
            }
            result.value("Water and breath", input[OwnWaterReal], water_help, input[OwnWaterImaginary], bot_ui::Form::Polar);
        } else {
            for (unsigned i = 0; i < SearchFriendlyCount - TerrainFeatures; ++i) {
                const char *meaning = i < 4 ? heading_help : i < OwnWaterReal - TerrainFeatures ? meanings[(i - 4) / 2] : water_help;
                result.value(labels[i], input[TerrainFeatures + i], meaning);
            }
        }
        constexpr std::array count_help{
            "Friendly actors inside the last executed native search footprint, before retained-slot limits. Line of sight is not required for friendlies. The scanner itself is excluded.",
            "Enemies confirmed in line of sight inside the executed footprint, before the ten enemy-slot cap. Hidden or unconfirmed actors do not count. Counts can be a lower bound while budgeted sight refreshes are pending.",
            "Neutral actors confirmed in line of sight inside the executed footprint, before the five neutral-slot cap. Last-seen memory alone never increases this live count. Unknown sight is excluded."};
        for (unsigned group = 0; group < search_count_features; ++group) {
            const auto raw = input[SearchFriendlyCount + group];
            const auto explanation = std::string(count_help[group]) + " Scalar model value is actor count / 384; current count: " +
                                     std::to_string(static_cast<unsigned>(std::lround(raw * search_count_scale))) + ".";
            result.value(labels[SearchFriendlyCount - TerrainFeatures + group], raw, explanation);
        }
return result.data;}
Json ground_rows(const Observation &input,const NetworkLayout &layout,unsigned index){Rows result;const auto *row=input.data()+ground_effect_offset(index);
    constexpr const char *labels[]{"ID bits 0-15", "ID bits 16-31", "ID bits 32-47", "ID bits 48-63", "Effect type",
        "Placement faction", "Faction relation", "Right offset", "Vertical offset", "Forward offset",
        "Arming time left", "Lifetime left", "Trigger radius", "Effect radius", "Damage"};
    constexpr const char *tooltips[]{"Low 16 bits of the permuted instance ID divided by 65536.",
        "Second 16-bit piece of the permuted instance ID divided by 65536.",
        "Third 16-bit piece of the permuted instance ID divided by 65536.",
        "High 16 bits of the permuted instance ID divided by 65536.", "Effect type ID divided by 32.",
        "(Faction index + 1) / 16. Zero means unowned.", "The placement faction's relation to this bot. -1 hostile, 0 neutral, +1 allied.",
        "Signed right offset in the bot's frame, divided by 16 metres.", "Signed height offset, divided by 16 metres.",
        "Signed forward offset in the bot's frame, divided by 16 metres.",
        "Time until the effect arms, divided by 0.7 seconds. Zero means ready.",
        "Seconds left divided by 75. -1 means the effect persists until used or removed.",
        "Distance for activating the effect, divided by 8 metres.", "Area radius divided by 8 metres.",
        "Log-scaled base damage before armor and falloff. Runes only harm hostile actors."};
    static_assert(std::size(labels) == GroundEffectFeatures && std::size(tooltips) == GroundEffectFeatures);
                for (unsigned field = 0; field < GroundEffectFeatures; ++field)
                    result.value(layout.duel && field == GroundForward ? "Forward + i right offset" : labels[field],
                              row[field], tooltips[field], layout.duel && field == GroundForward ?
                              std::optional{row[GroundRight]} : std::nullopt);
return result.data;}
Json effect_rows(const Observation &input,unsigned offset,unsigned index){Rows result;const auto *row=input.data()+offset+index*EffectFeatures;
    constexpr const char *names[]{"ID low", "ID high", "Time left", "Stacks", "Data 0", "Data 1"};
    constexpr const char *meaning[]{"Low 16 bits of the permuted effect ID.", "High 16 bits of the permuted effect ID.",
        "Log-scaled time remaining. -1 means indefinite.", "Log-scaled stack count. Zero means this entry is empty.",
        "First payload value. For Ward, Aegis, and healing absorption, this is the remaining amount.",
        "Second payload value supplied by the effect."};
for(unsigned f=0;f<EffectFeatures;++f)result.value(names[f],row[f],meaning[f]);return result.data;}
Json contact_rows(const DecisionTrace &trace,const std::array<const char *,classes> &class_names,unsigned index){Rows result;const auto *row=trace.input.observation.data()+contact_offset(index);
                for (unsigned f = 0; f < contact_features; ++f) {
                    const auto *label = f >= FirstClass && f < UnknownClass && class_names[f - FirstClass] ?
                        class_names[f - FirstClass] : contact_labels[f];
                    const bool complex = trace.layers.components == 2;
                    const bool paired = complex && (f == Forward || f == VelocityForward || f == Facing);
                    const unsigned imaginary = f == Forward ? Right : f == VelocityForward ? VelocityRight : FacingSide;
                    result.value(paired ? f == Forward ? "Forward + i right offset" : f == VelocityForward ?
                              "Forward + i right velocity" : "Facing phase" : label,
                              row[f], contact_help(f), paired ? std::optional{row[imaginary]} : std::nullopt,
                              paired && f == Facing ? bot_ui::Form::Polar : bot_ui::Form::Rectangular);
                }
return result.data;}
Json autonomous_self_rows(const AutonomousTrace &trace,bool field){Rows result;
        constexpr std::array names{"Health","Maximum health","Resource","Maximum resource","Stamina","Maximum stamina","Yaw","Pitch",
            "Velocity forward","Velocity right","Velocity up","Grounded","Platform forward","Platform right","Platform up","Platform present",
            "Base walk speed / 8","Forward speed delta / 8","Side speed / 8","Look limit rad/s","Jump capacity","Sprint capacity","Swim capacity","Fly capacity",
            "Mounted","Mount casting","Mount time","Mount available","Water depth","Breath","Vehicle","Seat",
            "Windup","Recovery","Draw","Guard","Disabled","Recoil","Last look yaw","Last look pitch","Last move forward","Last move right",
            "Measured yaw","Measured pitch","Measured forward","Measured right","Measured up","Command accepted","Last weapon","Last triggers",
            "Class","Faction","Life seed real","Life seed imaginary"};
for(unsigned i=0;i<autonomous_self_values;++i){const auto label=i<names.size()?std::string(names[i]):"Self channel "+std::to_string(i);result.value(label,trace.observation.self[i],field?"Saved source channel. The Field modules read a subset of these measurements.":trace.output.typed_clocked?"Physical source reading. The Typed inputs tab shows its actual semantic encoding; phase-bearing values are not componentwise compressed.":"Raw measured input saved with this policy decision. The learned encoder applies 0.5 asinh independently to each scalar.");}return result.data;}

Json Inspection::rows(const Json &query) {
    const auto kind=query.at("kind").get<std::string>();Rows out;
    if(kind=="live-contacts") {
        const auto now=world.stats().ticks;const auto age=[&](auto tick){return (now-std::min(now,tick))*limits::step;};
        for(unsigned i=0;i<observed_contact_count;++i) {
            const auto *c=i<actor.combat_contacts.size()?&actor.combat_contacts[i]:nullptr;if((!c || !c->ref) && !state.show_empty_slots)continue;
            const int relation=c && c->ref?world.relation(actor.faction,c->faction):i<contacts_per_side?1:i<contact_count?-1:0;
            const auto *physical=c && c->ref?world.inspect(world.resolve(c->ref)):nullptr;
            const bool seen=c && c->ref && !c->confirmed_dead && actor.combat_search.observation_tick && c->last_seen==actor.combat_search.observation_tick;
            out.data.push_back({{"slot",bot_ui::slot(i)},{"description",bot_ui::contact(i,relation)},{"actor",c && c->ref?format_ref_id(c->ref)+(actor.target.ref==c->ref?" *":""):"Empty"},
                {"observation",!c || !c->ref?std::string{}:(c->confirmed_dead?std::string("Known dead"):text(seen?"Seen %.2fs ago":"Stale %.2fs",age(c->last_seen)))+(physical?"":"\nRemoved")},
                {"physical",physical!=nullptr},{"relation",relation},{"help",!c || !c->ref?"No retained actor. The model's contact record is padded with zeros and cannot be targeted or released.":text("Last seen %.2fs ago. Last successful sample %.2fs ago. %s",age(c->last_seen),age(c->sampled),physical?"Physical actor exists; the ring follows its actual feet.":"Physical actor removed; its last observed marker remains.")}});
        }return out.data;
    }
    if(!trace)return out.data;
    const auto &t=*trace;
    if(kind=="vector") {
        const auto found=vectors.find(query.at("id").get<std::string>());if(found==vectors.end())throw std::runtime_error("Saved vector is unavailable");const auto &v=found->second;
        for(unsigned i=0;i<v.values.size()/v.components;++i)out.value("Channel "+std::to_string(i),v.values[i*v.components],v.help,v.components==2?std::optional{v.values[i*2+1]}:std::nullopt,i<v.polar?bot_ui::Form::Polar:bot_ui::Form::Rectangular);return out.data;
    }
    if(t.autonomous) {
        const auto &a=*t.autonomous;const auto &action=a.action;
        const bool compact=learner && learner->field_policy();
        if(kind=="auto-controls") {
            if(compact) {
                out.value("Look latent",a.output.heads[0].real(),"Yaw and pitch before the physical look limit.",a.output.heads[0].imag());
                out.value("Movement latent",a.output.heads[1].real(),"Forward and right before squashing to the unit disc.",a.output.heads[1].imag());
                return out.data;
            }
            out.value("Look latent",a.output.heads[0].real(),"Learned Gaussian mean before the physical look limit and smooth squashing.",a.output.heads[0].imag());
            out.value("Movement latent",a.output.heads[1].real(),"Learned forward and right Gaussian means before smooth squashing to the unit disc.",a.output.heads[1].imag());
            out.value("Value",a.output.heads.back().real(),"Learned expected discounted combat and objective return.");
            if(a.teacher_executed)out.value("Teacher control",1,"The teacher issued this action. The network prediction is shown for comparison.");
            else out.value("Behavior log probability",a.behavior.log_probability,"Log density of the sampled controls and selected available heads, retained with replay.");
        }
        else if(kind=="auto-self")return autonomous_self_rows(a,compact);
        else if(kind=="auto-weapons")for(unsigned i=0;i<autonomous_weapons;++i)out.score(i,intent_names[i],a.output.heads[2+i].real(),a.observation.weapon_mask&(1U<<i),action.weapon==i,"Learned categorical weapon choice. Its native action must still pass the current body's availability checks.");
        else if(kind=="auto-requests") {
            constexpr std::array names{"Jump","Sprint","Guard","Use","Release","Mount","Primary","Secondary","Quick","Right bumper","Left bumper","Both bumpers","Dismount","Follow route","Heal","Ward","Rune","Sneak","Vanish","Bombard","Thrust"};const auto mask=typed_request_mask(a.observation);
            for(unsigned i=0;i<typed_requests;++i)out.score(i,names[i],a.output.request_logits[i],mask&(1U<<i),action.semantic_requests&(1U<<i),"Real request logit. Learn samples sigmoid(logit); Frozen requests it when logit is positive. Native aliases merge before admission.");
        } else if(kind=="auto-buttons") {
            constexpr std::array names{"Jump","Sprint","Guard","Use","Release","Mount","Primary","Secondary","Quick","Right bumper","Left bumper","Both bumpers","Dismount","Follow route"};
            for(unsigned i=0;i<autonomous_triggers;++i)out.score(i,names[i],std::norm(a.output.heads[2+autonomous_weapons+i]),a.observation.trigger_mask&(1U<<i),action.triggers&(1U<<i),"Magnitude squared above 4 requests this button in Frozen mode. Learn samples with probability sigmoid(1.5 times (magnitude squared - 4)). Use and other interactive edges are validated by the body controller.");
        } else if(kind=="auto-objects") {
            for(unsigned i=0;i<=autonomous_objects;++i) {
                const bool none=i==autonomous_none;if(!none && a.observation.objects[i][AutoPresent]<=0)continue;
                const auto *row=none?nullptr:a.observation.objects[i].data();out.data.push_back({{"label",none?"None":std::to_string(i)+" "+format_ref_id(a.ids[i])},
                    {"position",none?"":text("%.1f / %.1f / %.1f",row[AutoForward],row[AutoRight],row[AutoUp])},{"focus",a.output.focus_logits[i]},{"goal",a.output.goal_logits[i]},
                    {"focus_eligible",none || row[AutoFocusEligible]>0},{"goal_eligible",none || row[AutoGoalEligible]>0},{"chosen",std::string(action.focus_index==i?"Focus":"")+(action.goal_index==i?"\nGoal":"")}});
            }
        } else throw std::runtime_error("Saved autonomous table is unavailable");return out.data;
    }
    const auto &input=t.input.observation;const auto &layout=network_layout(combat_model(learner->weight_set()).size);
    if((kind=="actor-inputs" || kind=="water-census") && !layers_available)return out.data;
    if(kind=="scalars") {const auto first=query.at("first").get<unsigned>(),end=query.at("end").get<unsigned>();if(first>end || end>RuneHoldRemaining)throw std::runtime_error("Scalar range is outside bounds");return scalar_rows(input,layout,first,end);}
    if(kind=="perception")return perception_rows(t);
    if(kind=="contact") {const auto index=query.at("index").get<unsigned>();if(index>=observed_contact_count)throw std::runtime_error("Contact is unavailable");return contact_rows(t,class_names,index);}
    if(kind=="ground") {const auto index=query.at("index").get<unsigned>();if(index>=observed_ground_effects)throw std::runtime_error("Ground effect is unavailable");return ground_rows(input,layout,index);}
    if(kind=="effects") {const auto group=query.at("group").get<unsigned>(),index=query.at("index").get<unsigned>();constexpr std::array offsets{PositiveEffects,NegativeEffects,SensePositiveEffects,SenseNegativeEffects};if(group>=offsets.size() || index>=observed_effects_per_side)throw std::runtime_error("Effect is unavailable");return effect_rows(input,offsets[group],index);}
    if(kind=="terrain")for(unsigned first=MapX;first<TerrainFeatures;first+=layout.components()) {
        const auto [name,meaning]=bot_ui::terrain_info(first);const bool paired=layout.components()==2 && first+1<TerrainFeatures;const auto second=bot_ui::terrain_info(paired?first+1:TerrainFeatures);
        out.value(paired?name+" + i "+second.first:name,input[first],paired?"Real: "+meaning+" Imaginary: "+second.second:meaning,layout.components()==2?std::optional{paired?input[first+1]:0.f}:std::nullopt);
    } else if(kind=="alignment") {out.value(layout.full_complex?"Target yaw phase (engagement)":"Reserved target-yaw scalar",layout.full_complex?input[TargetYawCos]:0.f,"This encoder column receives the unit target-yaw phase in Full Complex. Real-valued models fix the legacy scalar column to zero and use the dedicated circular observations.",layout.full_complex?std::optional{input[TargetYawSin]}:std::nullopt,bot_ui::Form::Polar);out.value("Target pitch error",input[TargetPitchError],"Native pitch error toward the current target divided by pi. Positive looks up. This bounded pitch error is a scalar, not a circular yaw phase.");}
    else if(kind=="rune")out.value("Rune hold time left",input[RuneHoldRemaining],"Seconds available to aim and release, divided by 3. Zero means the bot isn't holding a rune.");
    else if(kind=="actor-inputs") {
        const std::span dense(t.layers.dense_input);const auto c=t.layers.components;out.value("Life seed",input[LifeSeed],"Sampled from the match seed and spawn identity. Each component is in [-1, 1).",c==2?std::optional{input[LifeSeedImaginary]}:std::nullopt);out.value("Combat duration",input[OwnCombat],combat_duration_help);
        if(layout.complex_aim){const auto word=2*layout.complex_aim_column();if(layout.perception){out.value("Yaw error phase",dense[word],"Unit complex native yaw error. Shows magnitude and phase in degrees; positive turns right.",dense[word+1],bot_ui::Form::Polar);out.value("Pitch error + i motion",dense[word+2],"Real: native pitch error / pi. Imaginary: predicted pitch change over 100 ms / pi. These bounded scalars are not a pitch phase.",dense[word+3]);out.value("Predicted yaw motion phase",dense[word+4],"Unit complex predicted yaw change over the next 100 ms. Shows magnitude and phase in degrees.",dense[word+5],bot_ui::Form::Polar);}else {out.value("Yaw + i pitch error",dense[word],"Native angular error divided by pi.",dense[word+1]);out.value("Yaw + i pitch motion",dense[word+2],"Change over the next decision at observed velocities, in units of a coarse aim step.",dense[word+3]);}}
    } else if(kind=="water-census") {
        const auto c=t.layers.components;const auto &dense=t.layers.dense_input;const auto water=c*layout.water_column();out.value(c==2?"Water and breath":"Water real",dense[water],"Water magnitude: 0.5 dry, 1 wet, 1.5 mouth submerged. Phase: 0° empty breath, 90° full breath.",c==2?std::optional{dense[water+1]}:std::nullopt,bot_ui::Form::Polar);if(c==1)out.value("Water imaginary",dense[water+1],"Imaginary component of the water/breath polar observation, supplied as its own scalar in a real-valued model.");constexpr std::array names{"Friendly actors in search","Visible enemies in search","Visible neutrals in search"};for(unsigned i=0;i<search_count_features;++i)out.value(names[i],dense[c*(layout.count_column()+i)],"Independent scalar encoder channel: confirmed actors inside the executed footprint / 384, before retained-slot limits. Full Complex supplies zero imaginary component.");
    } else if(kind=="complex-aim" && t.complex_aim) {
        constexpr std::array names{"Coarse sensitivity","Fine sensitivity","Positive direction","Negative direction","Yaw hold phase","Pitch hold error"};for(unsigned i=0;i<ComplexAimHeads;++i)out.value(names[i],t.complex_aim->heads[i].real(),i==AimLock?"Yaw hold-error phase in degrees. Native decoding discards magnitude; a near-zero value falls back to the observed yaw error.":i==PitchLock?"Real is pitch hold error in units of one fine turn (0.018 radians). The native pitch decoder uses the real component; this is not an angular phase.":"GPU output. Real controls yaw and imaginary controls pitch. Sensitivities spend the native turn budget; direction heads are opposing axis proposals.",t.complex_aim->heads[i].imag(),i==AimLock?bot_ui::Form::Polar:bot_ui::Form::Rectangular);
    } else if(kind=="actions") {
        for(unsigned i=0;i<actions;++i){const auto action=action_intent(*profile,i);if(learner->independent_aim() && is_aim_intent(action))continue;const unsigned intent=static_cast<unsigned>(action);const bool assigned=i<profile_action_count(*profile) || i==mount_action || i>=first_ability_action;out.score(i,assigned?intent_names[intent]:"Unused",t.output.scores[i],t.mask&(1U<<i),t.action==i,assigned?action_help[intent]:"This class has no intent assigned to this output.");}
    } else if(kind=="aim") {
        out.score(0,"Hold aim",t.output.scores[hold_aim],t.aim_mask!=0,t.aim_mask && t.aim==hold_aim,"Keep the current requested heading and pitch.");for(unsigned i=0;i<profile_action_count(*profile);++i){const auto action=profile->intents[i];if(is_aim_intent(action)){const auto score=aim_score(action),slot=score-hold_aim;out.score(slot,intent_names[static_cast<unsigned>(action)],t.output.scores[score],t.aim_mask&(1U<<slot),t.aim==score,action_help[static_cast<unsigned>(action)]);}}
    } else if(kind=="sense") {
        std::vector<unsigned> order{0};for(unsigned slot=0;slot<observed_contact_count;++slot){order.push_back(slot<contact_count?slot+1:first_neutral_request+slot-contact_count);order.push_back(slot<contact_count?1+contact_count+slot:first_neutral_cover_request+slot-contact_count);}for(unsigned i=first_terrain_request;i<(t.terrain_sensing?sense_actions:first_terrain_request);++i)order.push_back(i);
        for(const auto i:order) {
            if(sense_terrain(i)){out.score(i,std::string(terrain_request_names[terrain_kind_index(sense_terrain_kind(i))])+"  "+terrain_target_names[sense_terrain_target(i)],t.output.sense_scores[i],t.sense<sense_actions && available_sense(input,i),t.sense==i,"Query native geometry at this point.");continue;}
            const auto contact=i?sense_contact(i):0;const auto *row=input.data()+contact_offset(contact);const int relation=t.contacts[contact]?int(row[Relation]):contact<contacts_per_side?1:contact<contact_count?-1:0;const auto label=i?text("%s S%02u — %s",sense_cover(i)?"Cover":"Effects",contact+1,bot_ui::contact(contact,relation).c_str()):"Skip request";
            out.score(i,label,t.output.sense_scores[i],t.sense<sense_actions && available_sense(input,i) && (!i || t.contacts[contact]),t.sense==i,i==0?"Make no inspection request on this decision.":sense_cover(i)?"Probe walkability and cover from this hostile.":"Request this contact's buffs and debuffs.");
        }
    } else if(kind=="focus") {
        for(unsigned i=0;i<=observed_contact_count;++i){const auto slot=i?i-1:0,option=i?bot_ui::focus_option(slot):0;const auto ref=i?t.contacts[slot]:t.current_target;const auto *row=input.data()+contact_offset(slot);const int relation=i && ref?int(row[Relation]):slot<contacts_per_side?1:slot<contact_count?-1:0;const bool allowed=t.input.focus_mask&(1U<<option);const auto help=!i?"Keep the current target for the next decision. The current action uses the saved target.":!ref?"Empty slot: zero-padded model observation; no actor to select.":ref==t.current_target?"This is already the current target; use Keep current target.":!row[Visible]?"Last-seen memory is retained, but switching requires current visibility.":relation!=-1?"Only eligible hostiles can be selected as an attack target.":"A visible hostile; native combat eligibility and the saved availability mask govern selection.";
            out.data.push_back({{"slot",i?bot_ui::slot(slot):"Current"},{"description",i?bot_ui::contact(slot,relation):"Keep current target"},{"actor",ref?format_ref_id(ref):"Empty"},{"score",t.output.focus_scores[option]},{"state",t.focus==option?2:!ref?3:allowed?1:0},{"help",help}});}
    } else if(kind=="search" && t.perception) {
        constexpr std::array names{"Near arc","Far arc","Direction","Height bounds"};for(unsigned i=0;i<4;++i)out.data.push_back({{"label",names[i]},{"real",t.output.search[i*2]},{"imaginary",t.output.search[i*2+1]},{"requested",t.perception->search[i*2]},{"requested_imaginary",t.perception->search[i*2+1]},{"polar",i<3},
            {"help",i<2?"Magnitude encodes radius / 500 m; phase encodes half-width 180° minus absolute phase. These are the model's arc controls, not the area's center bearing.":i==2?"Unit phase points the scan relative to the body. Positive degrees turn right; decoding ignores magnitude.":"Real is the lower-height control and imaginary is the upper-height control, each in units of 60 m."}});
    } else if(kind=="retention" && t.perception) {
        for(unsigned i=0;i<observed_contact_count;++i){const auto ref=t.perception->contacts[i];const int relation=ref && t.contacts[i]==ref?int(input[contact_offset(i)+Relation]):i<contacts_per_side?1:i<contact_count?-1:0;out.data.push_back({{"slot",bot_ui::slot(i)},{"description",bot_ui::contact(i,relation)},{"actor",ref?format_ref_id(ref):"Empty"},{"score",t.output.retention[i]},{"state",!ref?3:t.perception->release_mask&(1U<<i)?4:5},{"help","Stable retained slot. Keep preserves the last-seen record; Release frees this exact saved actor ID for a later admission. Empty slots have no actor to release."}});}
    } else throw std::runtime_error("Saved decision table is unavailable");return out.data;
}

Json Inspection::observed(float inset) {
    const auto age=[&](auto tick){return (world.stats().ticks-std::min(world.stats().ticks,tick))*limits::step;};
    Json view={{"capabilities",Json::array({"combat.debug","combat.empty"})},{"name",world.chat_speaker(actor)},{"identity",format_ref_id(actor.handle.ref)},
        {"right_inset",inset},{"drawing",state.drawing},{"show_empty",state.show_empty_slots},{"profile",profile!=nullptr},{"trace",trace!=nullptr},
        {"vectors",descriptors},{"autonomous",nullptr},{"classic",nullptr},{"debug",nullptr}};
    if(state.drawing) {
        const auto &s=actor.combat_search;Json search=nullptr,route=nullptr,effects=nullptr;
        if(s.geometry) {const auto &v=s.geometry->volume;search={{"serial",s.scan_serial},{"age",age(s.sweep_tick)},{"min_radius",v.min_radius},{"max_radius",v.max_radius},{"farthest",v.farthest_first},{"highest",v.highest_first},
            {"near_width",v.near_half_width*360/std::numbers::pi},{"far_width",v.far_half_width*360/std::numbers::pi},{"min_height",v.min_height},{"max_height",v.max_height},{"bearing",std::arg(v.direction)*180/std::numbers::pi},
            {"moved",world.terrain().space().dist(s.geometry->origin,actor.position)},{"found",s.found},{"admitted",s.admitted},{"deferred",s.deferred},{"area_count",s.area_count}};}
        if(actor.combat_terrain && actor.combat_terrain->request.kind==SenseKind::Route) {
            const auto &r=*actor.combat_terrain;Json samples=Json::array();for(unsigned i=0;i<path_samples;++i)if(r.path[i])samples.push_back({{"index",i+1},{"endpoint",r.length<(2U<<i)},{"distance",std::min(r.length,double(2U<<i))}});
            route={{"status",static_cast<unsigned>(r.status)},{"stale",r.request.geometry_revision!=world.geometry_revision()},{"age",age(r.tick)},{"length",r.length},{"travel",r.travel_time},
                {"vertices",r.route.size()},{"drawing_points",state.requests.route.points.size()},{"complete",state.requests.route.complete},{"samples",std::move(samples)}};
        }
        if(actor.combat_effects_inspection) {const auto &e=*actor.combat_effects_inspection;effects={{"target",format_ref_id(e.target)},{"age",age(e.tick)},{"available",e.available}};}
        unsigned occupied=0;for(const auto &c:actor.combat_contacts)occupied+=c.ref!=0;
        view["debug"]={{"search",std::move(search)},{"route",std::move(route)},{"effects",std::move(effects)},{"pending",s.pending && (s.geometry || s.decision_tick || trace)},
            {"observation_age",s.observation_tick?Json(age(s.observation_tick)):Json()},{"focus",actor.target?format_ref_id(actor.target.ref):"none"},
            {"outside",actor.target && std::ranges::none_of(actor.combat_contacts,[&](const auto &c){return c.ref==actor.target.ref;})},{"occupied",occupied},{"slots",observed_contact_count},
            {"snapshot",trace?Json{{"tick",trace->tick},{"age",age(trace->tick)},{"focus",trace->current_target?format_ref_id(trace->current_target):"none"},{"different",trace->current_target!=actor.target.ref}}:Json()}};
    }
    if(!trace)return view;const auto &t=*trace;
    if(t.autonomous) {
        const auto &a=*t.autonomous;const auto &s=a.observation.self;
        const bool compact=learner && learner->field_policy();
        const auto phases=compact?a.output.memory.size()-2:4*typed_state_cells;
        Json clocks=Json::array();if(a.output.typed_clocked)for(unsigned stage=1;stage<3;++stage)clocks.push_back({{"stage",stage+1},{"period",a.output.clock_periods[stage-1]},{"openness",a.output.clock_openness[stage-1]},{"phase",a.output.memory[phases+stage-1]}});
        view["autonomous"]={{"tick",t.tick},{"typed",a.output.typed_clocked},{"look",{a.action.look.real(),a.action.look.imag()}},{"move",{a.action.move.real(),a.action.move.imag()}},
            {"focus",format_ref_id(a.action.focus_id)},{"goal",format_ref_id(a.action.goal_id)},{"goal_changed",a.action.goal_changed},{"use",format_ref_id(a.action.use_id)},
            {"forward_capacity",8*(s[AutoBaseWalkSpeed]+s[AutoEffectiveForwardSpeed])},{"side_capacity",8*s[AutoEffectiveSideSpeed]},{"velocity",{s[AutoVelocityForward],s[AutoVelocityRight],s[AutoVelocityUp]}},
            {"clocks",std::move(clocks)},{"typed_columns",typed_input_columns}};
        if(compact) {
            const auto &choice=t.field_decision;
            view["autonomous"]["field"]={
                {"plan",field::plans.at(choice.plan)},{"skill",field::skills.at(choice.skill)},
                {"scan",static_cast<unsigned>(choice.sweep)},{"query",static_cast<unsigned>(t.request.kind)},
                {"target",t.request.target?format_ref_id(t.request.target):""},
                {"radius",s[field::Radius]},{"confirmed",s[field::Confirmed]},{"admitted",s[field::Admitted]},
                {"previous",s[field::PreviousProbe]},{"slot",s[field::ReplySlot]},{"status",s[field::ReplyStatus]},
                {"cover",{s[field::CoverLeft],s[field::CoverHere],s[field::CoverRight]}},
                {"positive",s[field::Positive]},{"negative",s[field::Negative]},
                {"terrain",s[field::TerrainKind]},{"reply",s[field::TerrainStatus]},{"length",s[field::RouteLength]},
                {"evidence",s[field::HasEvidence]>0},{"age",s[field::EvidenceAge]}};
        }
        return view;
    }
    const auto &input=t.input.observation;Json contacts=Json::array(),ground=Json::array(),effects=Json::array();
    for(unsigned i=0;i<observed_contact_count;++i) {
        const auto *row=input.data()+contact_offset(i);const char *role="Contact";for(unsigned m=0;m<classes;++m)if(row[FirstClass+m]>0 && class_names[m])role=class_names[m];
        const int relation=t.contacts[i]?int(row[Relation]):i<contacts_per_side?1:i<contact_count?-1:0;
        contacts.push_back({{"index",i},{"slot",bot_ui::slot(i)},{"description",bot_ui::contact(i,relation)},{"present",row[Present]>0},{"role",role},{"identity",format_ref_id(t.contacts[i])},
            {"mounted",row[ContactMounted]!=0},{"mounting",row[ContactMountCasting]!=0},{"visible",row[Visible]!=0}});
    }
    for(unsigned i=0;i<observed_ground_effects;++i) {
        const auto *row=input.data()+ground_effect_offset(i);if(!row[GroundType])break;const auto id=ground_effect_id(std::span<const float,4>{row,4});const int faction=int(row[GroundFaction]*16)-1;
        ground.push_back({{"index",i},{"id",std::to_string(id)},{"name",ground_effect_name(static_cast<GroundEffectType>(row[GroundType]*32.f))},{"faction",world.valid_faction(faction)?world.catalog().factions[faction].name:"Unowned"}});
    }
    constexpr std::array offsets{PositiveEffects,NegativeEffects,SensePositiveEffects,SenseNegativeEffects};
    for(unsigned g=0;g<offsets.size();++g) {Json group=Json::array();for(unsigned i=0;i<observed_effects_per_side;++i){const auto *row=input.data()+offsets[g]+i*EffectFeatures;if(row[EffectStacks]<=0)continue;const auto id=(unsigned(row[EffectIdLow]*65536.f)|(unsigned(row[EffectIdHigh]*65536.f)<<16))*0x0e8b2f51U;group.push_back({{"index",i},{"id",id},{"name",effect_name(id)}});}effects.push_back(std::move(group));}
    Json target_mount=nullptr;for(unsigned i=0;i<observed_contact_count;++i)if(t.current_target && t.contacts[i]==t.current_target){const auto *r=input.data()+contact_offset(i);target_mount={{"mounted",r[ContactMounted]!=0},{"mounting",r[ContactMountCasting]!=0},{"visible",r[Visible]!=0}};break;}
    Json aim=nullptr;if(t.complex_aim)aim={{"choice",t.aim==hold_aim?0:t.aim<hold_aim+5?1:2},{"yaw",t.complex_aim->turn_rate.real()*180/std::numbers::pi},{"pitch",t.complex_aim->turn_rate.imag()*180/std::numbers::pi}};
    view["classic"]={{"tick",t.tick},{"age",age(t.tick)},{"gpu",t.gpu},{"action",intent_names[static_cast<unsigned>(action_intent(*profile,t.action))]},
        {"mounted",input[OwnMounted]!=0},{"mounting",input[OwnMountCasting]!=0},{"mount_remaining",input[OwnMountRemaining]*3},{"target_mount",std::move(target_mount)},
        {"request",{{"kind",static_cast<unsigned>(t.request.kind)},{"terrain",terrain_sense(t.request.kind)},{"target",t.request.target?format_ref_id(t.request.target):std::string{}},
            {"label",terrain_sense(t.request.kind)?std::string(terrain_request_names[terrain_kind_index(t.request.kind)])+"  "+terrain_target_names[static_cast<unsigned>(t.request.slot)]:std::string{}},{"available",t.sense<sense_actions}}},
        {"complex_aim",std::move(aim)},{"independent_aim",learner->independent_aim()},{"perception",t.perception.has_value()},{"terrain_sensing",t.terrain_sensing},{"neutrals",learner->observes_neutrals()},
        {"current_target",t.current_target?format_ref_id(t.current_target):std::string{}},{"next_target",t.next_target?format_ref_id(t.next_target):std::string{}},
        {"target_yaw",std::hypot(input[TargetYawCos],input[TargetYawSin])>1e-6?std::atan2(input[TargetYawSin],input[TargetYawCos])*180/std::numbers::pi:input[TargetYawError]*180.},
        {"target_pitch",input[TargetPitchError]*180},{"focus_available",t.input.focus_mask!=0},{"contacts",std::move(contacts)},{"ground",std::move(ground)},{"effects",std::move(effects)},
        {"ranges",Json::array({{0,26},{26,Health},{Health,ProjectileThreat},{ProjectileThreat,ObjectiveRight},{ObjectiveRight,CoverHere},{CoverHere,OwnFaction},{OwnFaction,RuneHoldRemaining}})},
        {"components",t.layers.components},{"layers_available",layers_available},{"lstm_width",t.layers.components?t.layers.encoded.size()/t.layers.components:0}};return view;
}
} // namespace

void draw_content_combat_inspector(CombatInspectorState &state,const World &world,const Actor &actor,const combat_ai::Profile *profile,
    const combat_ai::DecisionTrace *trace,const combat_ai::Learner *learner,AppRuntime &runtime,float inset) {
    Inspection data(world,actor,profile,trace,learner,state);
    interface_ui::ImmediateServices services;
    const auto load=[&](const Json &query)->const Json & {const auto key=query.dump();auto found=data.cache.find(key);if(found==data.cache.end())found=data.cache.emplace(key,data.rows(query)).first;return found->second;};
    services.tables["decision"]={
        [&](const Json &query)->std::size_t {
            if(query.value("kind",std::string{})=="typed") {
                if(!trace || !trace->autonomous || !trace->autonomous->output.typed_clocked)throw std::runtime_error("Typed input is unavailable");return data.typed_indices(query).size();
            }return load(query).size();
        },
        [&](std::size_t first,std::size_t count,const Json &query) {
            Json rows=Json::array();if(count>128)throw std::runtime_error("Table range exceeds its budget");
            if(query.value("kind",std::string{})=="typed") {
                const auto &indices=data.typed_indices(query);if(first>indices.size() || count>indices.size()-first)throw std::runtime_error("Typed range is unavailable");
                if(!data.packet){data.packet=std::make_unique<combat_ai::TypedPacket>();combat_ai::encode_typed_observation(trace->autonomous->observation,*data.packet);}
                constexpr std::array kinds{"Scalar","Boolean","Angle","Vector","Pool","Timer","Category","Identity","Terrain","Padding"};const auto &schema=combat_ai::typed_feature_schema();
                for(std::size_t i=first;i<first+count;++i){const auto index=indices[i];const auto &f=schema[index];const auto z=(*data.packet)[index];rows.push_back({{"label",f.name},{"type",kinds[static_cast<unsigned>(f.kind)]},{"real",z.real()},{"imaginary",z.imag()},{"magnitude",std::abs(z)},{"phase",f.real || std::abs(z)==0?Json():Json(typed_feature_phase(f.kind,z))}});}
            } else {const auto &all=load(query);if(first>all.size() || count>all.size()-first)throw std::runtime_error("Table range is unavailable");for(std::size_t i=first;i<first+count;++i)rows.push_back(all[i]);}return rows;
        }};
    runtime.content_ui().widgets("combat-inspector","combat-inspector",[&]{if(state.drawing)update_combat_request_debug(state.requests,world,actor);return data.observed(inset);},[&](const Json &request) {
        const auto type=request.at("type").get<std::string>();if(type=="combat.debug")state.drawing=request.at("enabled").get<bool>();else if(type=="combat.empty")state.show_empty_slots=request.at("enabled").get<bool>();else throw std::runtime_error("Inspector control is unavailable");data.cache.clear();return Json{{"accepted",true}};
    },services);
}
} // namespace curved
