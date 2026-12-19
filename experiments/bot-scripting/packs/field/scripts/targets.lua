local M = {}
function M.choose(ctx, memory)
    local me, p = ctx.self, ctx.parameters
    local target, best, patient, urgency = nil, -1000, nil, 0
    local friendly, hostile = math.sqrt(me.health), 0
    for _, contact in ipairs(ctx.contacts) do
        local fraction = contact.health / math.max(1, contact.max_health)
        if contact.relation == 1 then
            friendly = friendly + math.sqrt(contact.health)
            local need = (1 - fraction) / (1 + contact.distance / 20)
            if fraction < p.patient_threshold and need > urgency then
                patient, urgency = contact, need
            end
        elseif contact.relation == -1 then
            hostile = hostile + math.sqrt(contact.health)
            local score = 3 / (1 + contact.distance / 12) + (1 - fraction) * p.finish_bonus
            if contact.ref == memory.target then score = score + p.target_memory_bonus end
            if contact.capabilities.heal then score = score + 0.25 end
            if score > best then target, best = contact, score end
        end
    end
    if me.attack.mode == "heal" and patient then target = patient end
    memory.target = target and target.ref or 0
    return target, patient, friendly / math.max(1, hostile)
end
return M
