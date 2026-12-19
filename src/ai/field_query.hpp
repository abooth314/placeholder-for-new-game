#pragma once
#include "ai/autonomous_policy.hpp"
#include "ai/combat_perception.hpp"
#include "ai/combat_observation.hpp"
#include <algorithm>

namespace curved::combat_ai::field {
// An external Field bank reads a versioned extension in the unused self tail.
// No v1 packet, replay step, weight layout or GPU buffer stride changes.
enum Feedback : unsigned {
    SearchReady = AutoContextBegin + 7, Radius, Admitted, Confirmed, SweepCost,
    Sneaking, WardActive, ChargeReady, SearchAgeSeconds, GoalReady,
    GateSlot, GateOpen, GateDepth, GateLateral, GateForward, GateRight, CanConsult, FeedbackEnd
};
static_assert(FeedbackEnd <= autonomous_self_values);
// Spare ability values in the external Field packet only. This is the
// actor's own cast mode and clock, never a prediction of an impact.
inline constexpr unsigned quick_cast=AutoAbilityBegin+39,quick_remaining=AutoAbilityBegin+40;
static_assert(quick_remaining<AutoOutcomeBegin);
// The first 24 terrain pairs carry native support samples. Only the Field
// adapter writes the following reserved space, using existing query replies.
enum Information : unsigned {
    ProbeReady=AutoTerrainBegin+48, PreviousProbe, CanFloor, CanRoute, CanView,
    ReplySlot, ReplyStatus, Positive, Negative, CoverHere, CoverLeft, CoverRight,
    TerrainKind, TerrainStatus, RouteLength, Detour, NoRoute, NoFloor, Exposed,
    HasEvidence, EvidenceForward, EvidenceRight, EvidenceAge, Suspicion,
    HasRune, RuneForward, RuneRight, RuneUp, RuneArmed, CamouflageRemaining,
    EvidenceHeight, InformationEnd
};
// Prior *executed* geometry and ordinary visual reports. There are no
// identities, distances or directions of unadmitted actors in this tail.
enum AttentionFeedback : unsigned {
    LastInner=InformationEnd, LastArc, LastForward, LastRight, ScanSin, ScanCos,
    FriendsInView, FoesInView, NeutralsInView, AttentionEnd
};
static_assert(unsigned(AttentionEnd)<=unsigned(AutoAbilityBegin));
// A requested floor measurement can also sample local body-sized
// clearances in the skipped Field terrain pairs. Other policies retain
// the original dense sampling. The first forward pair stays unchanged.
inline constexpr unsigned footing_near=AutoTerrainBegin+2,footing_far=footing_near+8;
inline constexpr unsigned footing_sample=footing_far+8;
static_assert(footing_sample<ProbeReady);
// Actor rows only. The scene tail is a separate contract.
enum Motion : unsigned {
    MeanForward=AutoStateBegin+13,MeanRight,MeanUp,MeanSpeed,Variability,SinceTurn,Tracked,
    InspectedEffects,InspectedCover,ContactHeight,AcquiredSeconds,MotionEnd
};
static_assert(MotionEnd<=autonomous_object_values);
// Public sites and flag stands use otherwise actor-only columns for
// teammate replies. Only sites have bearings in the gate's outward frame.
enum Post : unsigned {
    MappedPost=AutoHealthCapacity, PostForward=AutoFacingYaw, PostRight=AutoFacingPitch,
    CanChannel=AutoGuardRaised, TeamReply=AutoDrawing, Claimed=AutoWindupLeft,
    Ahead=AutoRecoveryLeft, Arrived=AutoAirborne, Peers=AutoMountedContact,
    Earlier=AutoClassId, SameRole=AutoWeaponKind, ReplyAge=AutoReach
};
enum class Sweep : unsigned { Close, Forward, Regional, Wide, None };
inline constexpr std::array skills{"Right bumper","Left bumper","Both bumpers","Place rune",
    "Release rune","Sneak","Vanish","Hold aim","Secondary","Reposition","Primary","Normal controls"};
inline constexpr unsigned ordinary=skills.size()-1;
struct Attention {
    // Relative to the original four learned sweeps. All zeros preserve
    // their exact geometry. The mask indexes typed rows, never memory slots.
    std::array<float,10> adjustment{};
    unsigned release_rows=0;
};
struct Requests {
    Sweep sweep=Sweep::None;
    SenseKind probe=SenseKind::None;
    unsigned actor=autonomous_none;
    unsigned plan=0,skill=ordinary;
    bool consult_team=false;
    Attention attention{};
};
inline constexpr std::array plans{"Search","Engage","Travel"};
constexpr unsigned sweep_count = static_cast<unsigned>(Sweep::None);
inline constexpr float passive_radius = 6;
inline constexpr std::array<float, sweep_count> radii{18, 48, 94, 160};
inline SearchVolume volume(Sweep sweep,const Attention &attention={}) {
    SearchVolume v;
    v.max_radius = sweep == Sweep::None ? passive_radius : radii.at(static_cast<unsigned>(sweep));
    v.min_height = -std::min(60., v.max_radius);
    v.max_height = -v.min_height;
    if (sweep == Sweep::Forward)
        v.far_half_width = 1.65;
    if(sweep==Sweep::None)return v;
    const auto &a=attention.adjustment;
    constexpr double pi=std::numbers::pi;
    // Regress a unit direction in the local horizontal frame. A residual
    // of (-1,0) has no preferred orientation and falls back to straight ahead.
    const std::complex<double> heading{1.+a[0],a[1]};
    if(const auto length=std::abs(heading);length>1.e-6)v.direction=heading/length;
    v.max_radius=std::clamp(v.max_radius+80.*a[3],double(passive_radius),max_search_radius);
    v.min_radius=std::clamp(40.*a[2],0.,v.max_radius-3.);
    v.near_half_width=std::clamp(v.near_half_width+pi*a[4],.12,pi);
    v.far_half_width=std::clamp(v.far_half_width+pi*a[5],.12,pi);
    v.min_height=std::clamp(v.min_height+60.*a[6],-max_search_height,max_search_height-2.);
    v.max_height=std::clamp(v.max_height+60.*a[7],v.min_height+2.,max_search_height);
    v.farthest_first=a[8]>0;
    v.highest_first=a[9]>0;
    return v;
}
} // namespace curved::combat_ai::field
