local M = {}
local function distance(a, b) return geometry.distance(a, b) end
function M.choose(ctx, memory, target, strength, threat)
    local me, p = ctx.self, ctx.parameters
    local fraction = me.health / math.max(1, me.max_health)
    threat = threat or (target and target.relation == -1 and target or nil)
    if not threat then
        local selected = nil
        for _, evidence in ipairs(ctx.evidence or {}) do
            if evidence.state == "suspicious" and evidence.expires_at > ctx.seconds and
                (not selected or evidence.stimulated_at > selected.stimulated_at) then selected = evidence end
        end
        if selected and (me.role ~= "npc" or not memory.anchor or distance(memory.anchor, selected.position) < (p.guard_leash or 14)) then
            local d = distance(me.position, selected.position)
            return selected.position, d > 1 and (d > 8 and "route" or "local") or "stop", "Investigating evidence", false
        end
    end
    if me.role == "npc" and memory.anchor and
        (not target or distance(memory.anchor, target.position) > (p.guard_leash or 14)) then
        if distance(me.position, memory.anchor) > 1 then return memory.anchor, "route", "Returning to post", false end
        return nil, "stop", "Watching post", false
    end
    if fraction < p.retreat_health or (target and target.relation == -1 and strength < p.retreat_strength_ratio) then
        memory.retreat = true
    elseif fraction >= p.resume_health and strength >= 1 then memory.retreat = false end
    if memory.retreat and target and target.relation == -1 then
        -- The script chooses the escape direction and travel distance. The
        -- native geometry operation only evaluates a requested physical step.
        return geometry.step(me.position, target.position, -7), "local", "Retreating", true
    end
    if me.attack.mode == "heal" and threat and threat.distance < me.attack.range * (p.healer_distance_fraction or 0.76) then
        return geometry.step(me.position, threat.position, -4), "local", "Keeping behind front line", false
    end
    if target and target.relation == -1 and (me.attack.mode == "projectile" or me.attack.mode == "melee") and me.capabilities.move then
        local ray = geometry.delta(me.position, target.position)
        local length = math.sqrt(ray[1] * ray[1] + ray[3] * ray[3])
        if length > 0.1 then
            for _, ally in ipairs(ctx.contacts) do
                if ally.relation == 1 then
                    local p = geometry.delta(me.position, ally.position)
                    local along = (p[1] * ray[1] + p[3] * ray[3]) / length
                    local cross = math.abs(p[1] * ray[3] - p[3] * ray[1]) / length
                    if along > me.radius and along < length and cross < ally.radius + 0.45 then
                        local side = (me.serial or me.ref) % 2 == 0 and 1 or -1
                        return geometry.offset(me.position, side * 2.4, 0, 0, math.atan(ray[1], ray[3])),
                            "local", "Clearing firing lane", false
                    end
                end
            end
        end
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
            value = value + (((me.serial or me.ref) + #objective.id * 7) % 11)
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
    if (ctx.match and ctx.match.present) or (#ctx.objectives == 0 and #ctx.objects == 0) then
        local nearest, distance_to_start = nil, math.huge
        for _, site in ipairs(ctx.deployments or {}) do
            local d = distance(me.position, site.position)
            if site.active and site.relation == -1 and d < distance_to_start then nearest, distance_to_start = site, d end
        end
        -- Some deployments mark a camp under a roof or ramp. An opposing
        -- stand gives a supported entrance to the actual scoring area, even
        -- while both flags are away and neither carrier can be seen.
        if nearest and ctx.match and ctx.match.present then
            for _, marker in ipairs(ctx.objects) do
                if marker.kind == "stand" and marker.state_known and marker.owner == nearest.faction and marker.approach then
                    if distance(me.position, marker.approach) < 2 then return nil, "stop", "Watching scoring lane", false end
                    return marker.approach, "route", "Seeking opposing stand", false
                end
            end
        end
        if nearest and distance_to_start > 2 then return nearest.position, "route", "Seeking opposing deployment", false end
    end
    local leader = nil
    for _, ally in ipairs(ctx.contacts) do
        if ally.relation == 1 and ally.squad == me.squad and ally.ref < me.ref and
            (not leader or ally.ref < leader.ref) then leader = ally end
    end
    if leader and leader.distance > 3 then
        return geometry.offset(leader.position, ((me.serial or me.ref) % 3 - 1) * 1.6, 0, -2.2, leader.yaw),
            "route", "Following formation", false
    end
    local segment = math.floor(ctx.tick / 240) + (me.serial or me.ref) % 7
    local angle = segment * 2.399963229728653
    local goal = geometry.offset(ctx.home, math.cos(angle) * p.patrol_radius, 0,
        math.sin(angle) * p.patrol_radius)
    return goal, "route", "Patrolling", false
end
return M
