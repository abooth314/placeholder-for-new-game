local strategy = require("core:bot-strategy")
local M = {}
function M.choose(ctx, memory, objective)
    local me, p = ctx.self, ctx.parameters
    local target, best, patient, urgency = nil, -1000, nil, 0
    local friendly, hostile = math.sqrt(me.health), 0
    for i, contact in ipairs(ctx.contacts) do
        if i > 32 then break end
        local fraction = contact.health / math.max(1, contact.max_health)
        if contact.relation == 1 then
            friendly = friendly + math.sqrt(contact.health)
            local need = (1 - fraction) / (1 + contact.distance / 20)
            if not contact.mechanical and fraction < p.patient_threshold and need > urgency then
                patient, urgency = contact, need
            end
        elseif contact.relation == -1 and strategy.engage(ctx, contact, objective) then
            local score = 3 / (1 + contact.distance / 12) + (1 - fraction) * p.finish_bonus
            if contact.ref == memory.target then score = score + p.target_memory_bonus end
            if contact.capabilities.heal then score = score + 0.25 end
            if contact.carrying then score = score + 8 end
            if objective and geometry.distance(contact.position, objective.position) < 10 then score = score + 1 end
            if me.capabilities.sneak and not me.in_combat then
                if contact.capabilities.heal or contact.attack.mode == "projectile" then score = score + 1.2 end
                -- Prefer an exposed back-line target over a crowded front.
                local guards = 0
                for j, other in ipairs(ctx.contacts) do
                    if j > 12 then break end
                    if other.ref ~= contact.ref and other.relation == -1 and not other.disabled and
                        geometry.distance(other.position, contact.position) < 8 then guards = guards + 1 end
                end
                score = score - math.min(3, guards) * .65
            end
            if score > best then target, best = contact, score end
        end
    end
    -- Hostile factions can also be fighting each other. Estimate the force
    -- behind the chosen opponent instead of treating every other team as one
    -- coordinated army; otherwise multi-team arenas endlessly retreat.
    for _, contact in ipairs(ctx.contacts) do
        if contact.relation == -1 and not contact.disabled and (not target or contact.faction == target.faction) then
            hostile = hostile + math.sqrt(contact.health)
        end
    end
    local threat = target
    if me.attack.mode == "heal" and patient then target = patient end
    memory.target = target and target.ref or 0
    return target, patient, friendly / math.max(1, hostile), threat
end
return M
