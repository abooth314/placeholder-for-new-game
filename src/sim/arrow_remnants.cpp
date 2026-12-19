#include "sim/world.hpp"

namespace curved {
namespace {
ProjectileRemnant::Attachment make_attachment(const h3::Space &h, Handle owner, ArrowPart part,
                                               const PartPose &pose, h3::Vec tip, h3::Vec direction) {
    return {owner, part, pose.local(h, tip), pose.local(h, h.exp(tip, direction * -.35))};
}

std::optional<PartPose> live_part_pose(const h3::Space &h, const Catalog &catalog, const Actor &actor,
                                      ArrowPart part, double time) {
    const auto &unit = catalog.units.at(actor.base);
    const auto &attack = catalog.attacks.at(unit.attack);
    const auto mesh = actor_mesh_pose(h, actor, weapon_style(unit, attack), actor.position, actor.yaw, actor.walk, 0, time);
    return actor_part_pose(h, actor, unit, attack, mesh, part, 0);
}
RagdollBone corpse_bone(ArrowPart part, LocalPoint tip) {
    using B = RagdollBone;
    switch (part) {
    case ArrowPart::LegOne: return ragdoll_mesh_bone(1, tip[1]);
    case ArrowPart::LegTwo: return ragdoll_mesh_bone(2, tip[1]);
    case ArrowPart::RightArm: return tip[2] < .5 ? B::RightUpperArm : B::RightForearm;
    case ArrowPart::LeftArm: return tip[2] < .5 ? B::LeftUpperArm : B::LeftForearm;
    default: return ragdoll_mesh_bone(0, tip[1]);
    }
}
} // namespace

ProjectilePose attached_arrow_pose(const h3::Space &h, const ProjectileRemnant::Attachment &attachment,
                                    const PartPose &part) {
    const auto tip = part.point(h, attachment.tip), tail = part.point(h, attachment.tail);
    return {tip, h.unit(h.log(tip, tail) * -1)};
}

std::optional<ProjectileRemnant::Attachment> World::arrow_attachment(const FlightContact &contact,
                                                                    h3::Vec direction) const {
    const auto &h = terrain_.space();
    if (const auto *object = static_object(contact.body))
        return make_attachment(h, object->handle, ArrowPart::Structure,
                               {object->position, object_frame(*object, h), object->scale}, contact.position, direction);
    if (const auto *actor = inspect(contact.body)) {
        if (catalog_.units.at(actor->base).animal)
            return {};
        auto part = contact.part;
        auto pose = live_part_pose(h, catalog_, *actor, part, time());
        if (!pose) {
            part = ArrowPart::Body;
            pose = live_part_pose(h, catalog_, *actor, part, time());
        }
        return make_attachment(h, actor->handle, part, *pose, contact.position, direction);
    }
    return {};
}

void World::retain_projectile(const Projectile &p, h3::Vec direction, const FlightContact *contact) {
    if (fast_forward_)
        return;
    if (remnants_.size() >= limits::projectiles)
        remnants_.erase(remnants_.begin());
    ProjectileRemnant remnant{p.position, direction, p.siege, 0, p.magical ? .65 : p.siege ? 2.8 : 9.,
                              p.visual, p.magical, {}, {}, p.position, p.radius};
    if (p.arrow()) {
        if (!contact)
            remnant.fall_speed = 0;
        else {
            remnant.attachment = arrow_attachment(*contact, direction);
            if (const auto *actor = inspect(contact->body); actor && catalog_.units.at(actor->base).animal)
                remnant.fall_speed = 0;
        }
    }
    remnants_.push_back(std::move(remnant));
}

void World::attach_arrows_to_corpse(const Actor &actor, const Corpse &corpse) {
    const auto &h = terrain_.space();
    const bool articulated = corpse.ragdoll && !catalog_.units.at(actor.base).pose_art.empty();
    for (auto &remnant : remnants_) {
        if (!remnant.attachment || remnant.attachment->owner != actor.handle)
            continue;
        const auto part = live_part_pose(h, catalog_, actor, remnant.attachment->part, time());
        const auto last = part ? attached_arrow_pose(h, *remnant.attachment, *part)
                               : ProjectilePose{remnant.position, remnant.direction};
        remnant.position = remnant.previous = last.position;
        remnant.direction = last.direction;
        if (corpse.ragdoll && remnant.attachment->part == ArrowPart::Shield) {
            remnant.attachment.reset();
            remnant.fall_speed = 0;
            continue;
        }
        const auto bone = corpse_bone(remnant.attachment->part, remnant.attachment->tip);
        const auto living = ProjectileRemnant::Attachment::Anchor{
            remnant.attachment->part, remnant.attachment->tip, remnant.attachment->tail};
        remnant.attachment = make_attachment(h, actor.handle, ArrowPart::Corpse, corpse_part_pose(h, corpse, bone),
                                            last.position, last.direction);
        remnant.attachment->corpse_bone = bone;
        if (articulated)
            remnant.attachment->living_anchor = living;
    }
}

void World::step_remnants() {
    const auto &h = terrain_.space();
    for (auto &remnant : remnants_) {
        remnant.age += limits::step;
        remnant.previous = remnant.position;
        if (remnant.attachment) {
            const auto &attachment = *remnant.attachment;
            std::optional<PartPose> part;
            if (attachment.part == ArrowPart::Structure) {
                if (const auto *object = static_object(attachment.owner); object && object->enabled)
                    part = PartPose{object->position, object_frame(*object, h), object->scale};
            } else if (attachment.part == ArrowPart::Corpse) {
                const auto corpse = std::find_if(corpses_.begin(), corpses_.end(), [&](const auto &item) {
                    return item.ref == attachment.owner.ref;
                });
                if (corpse != corpses_.end())
                    part = corpse_part_pose(h, *corpse, attachment.corpse_bone);
            } else if (const auto *actor = inspect(attachment.owner))
                part = live_part_pose(h, catalog_, *actor, attachment.part, time());
            if (part) {
                const auto pose = attached_arrow_pose(h, attachment, *part);
                remnant.position = pose.position;
                remnant.direction = pose.direction;
                continue;
            }
            remnant.attachment.reset();
            remnant.fall_speed = 0;
        }
        if (!remnant.fall_speed)
            continue;
        constexpr double gravity = 9.81;
        const double speed = std::min(28., *remnant.fall_speed + gravity * limits::step);
        const auto direction = h.up(remnant.position) * -1;
        const auto motion = direction * ((speed + *remnant.fall_speed) * .5 * limits::step);
        const auto destination = h.exp(remnant.position, motion);
        Projectile spent{};
        spent.launch = remnant.position;
        spent.trajectory = Trajectory::Geodesic;
        spent.faction = -1;
        spent.radius = remnant.radius;
        const auto contact = sweep_projectile(spent, motion, remnant.position, destination, 0, 1, false);
        remnant.position = contact ? contact->position : destination;
        remnant.direction = h.up(remnant.position) * -1;
        if (contact) {
            remnant.fall_speed.reset();
            remnant.attachment = arrow_attachment(*contact, remnant.direction);
        } else
            remnant.fall_speed = speed;
    }
    std::erase_if(remnants_, [](const auto &remnant) { return remnant.age >= remnant.life; });
}

} // namespace curved
