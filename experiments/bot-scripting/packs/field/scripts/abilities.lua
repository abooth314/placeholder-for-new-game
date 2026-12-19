local M = {}
function M.choose(ctx, target, patient, retreat)
    local me, best, score = ctx.self, nil, 0
    for _, ability in ipairs(me.abilities) do
        if ability.available and ability.cooldown <= 0 and ability.resource >= ability.cost and me.weapon.phase == "idle" then
            local candidate, recipient = 0, target
            local rule = ability.bot_rule
            if rule == "support" and patient and patient.distance <= ability.range then candidate, recipient = 6, patient
            elseif rule == "windup" and target and target.relation == -1 and target.weapon.phase == "blade" and target.distance <= ability.range then candidate = 8
            elseif rule == "retreat" and retreat then candidate, recipient = 7, nil
            elseif rule == "conceal" and not target and not me.sneaking then candidate, recipient = 2, nil
            elseif rule == "stamina" and me.stamina < me.max_stamina * 0.5 then candidate, recipient = 5, nil
            elseif rule == "area" and target and target.relation == -1 and target.distance <= ability.radius then candidate = 4
            elseif (rule == "ranged" or rule == "close" or rule == "wounded") and target and target.relation == -1 and target.distance <= ability.range then candidate = 3
            elseif rule == "rune" and target and target.relation == -1 then
                for _, field in ipairs(me.fields) do
                    if field.armed and geometry.distance(me.position, field.position) <= ability.range and
                        geometry.distance(target.position, field.position) <= 4 then candidate = 2 end
                end
            end
            if ability.target_relation == 0 then recipient = nil
            elseif ability.target_relation == 1 then
                recipient = patient
                if not recipient and ability.self_allowed and me.health < me.max_health * 0.8 then recipient = me end
                if not recipient then candidate = 0 end
            elseif not recipient or recipient.relation ~= -1 then candidate = 0 end
            if candidate > score then
                score, best = candidate, {slot = ability.slot, target = recipient and recipient.ref or nil}
            end
        end
    end
    return best
end
return M
