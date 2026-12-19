local M = {}
local function distance(a, b) return geometry.distance(a, b) end
function M.choose(ctx, memory, target, strength)
    local me, p = ctx.self, ctx.parameters
    local fraction = me.health / math.max(1, me.max_health)
    if fraction < p.retreat_health or (target and target.relation == -1 and strength < p.retreat_strength_ratio) then
        memory.retreat = true
    elseif fraction >= p.resume_health and strength >= 1 then memory.retreat = false end
    if memory.retreat and target and target.relation == -1 then
        -- The script chooses the escape direction and travel distance. The
        -- native geometry operation only evaluates a requested physical step.
        return geometry.step(me.position, target.position, -7), "local", "Retreating", true
    end
    if target then
        local desired = math.max(me.attack.minimum_range + 1, me.attack.range * p.preferred_range_fraction)
        if me.attack.mode == "melee" then desired = me.attack.range * 0.82 end
        if target.distance > desired + 0.2 then
            return geometry.step(me.position, target.position, math.max(0, target.distance - desired)),
                target.distance > 10 and "route" or "local", "Approaching", false
        elseif target.distance < me.attack.minimum_range + 1 or
            (me.attack.mode ~= "melee" and target.relation == -1 and target.distance < desired * 0.6) then
            return geometry.step(me.position, target.position, -3), "local", "Keeping distance", false
        end
        return nil, "stop", target.relation == 1 and "Supporting" or "Fighting", false
    end
    local objectives = ctx.mode.objectives or ctx.objectives
    local chosen, score = nil, -100000
    for _, objective in ipairs(objectives) do
        if objective.active then
            local d = distance(me.position, objective.position)
            local value = (objective.owner ~= me.faction and 30 or 8) - d * 0.4
            if objective.contested then value = value + 12 end
            if objective.id == memory.objective then value = value + 4 end
            -- Different actors distribute themselves without native assignment.
            value = value + ((me.ref + #objective.id * 7) % 11)
            if value > score then chosen, score = objective, value end
        end
    end
    if chosen then
        memory.objective = chosen.id
        local d = distance(me.position, chosen.position)
        if d > math.max(1, (chosen.radius or 3) * 0.4) then
            return chosen.position, "route", "Following objective", false
        end
        return nil, "stop", "Holding objective", false
    end
    local leader = nil
    for _, ally in ipairs(ctx.contacts) do
        if ally.relation == 1 and ally.squad == me.squad and ally.ref < me.ref and
            (not leader or ally.ref < leader.ref) then leader = ally end
    end
    if leader and leader.distance > 3 then
        return geometry.offset(leader.position, (me.ref % 3 - 1) * 1.6, 0, -2.2, leader.yaw),
            "route", "Following formation", false
    end
    local segment = math.floor(ctx.tick / 240) + me.ref % 7
    local angle = segment * 2.399963229728653
    local goal = geometry.offset(ctx.home, math.cos(angle) * p.patrol_radius, 0,
        math.sin(angle) * p.patrol_radius)
    return goal, "route", "Patrolling", false
end
return M
