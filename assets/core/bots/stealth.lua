local M = {}
local function wrap(angle) return (angle + math.pi) % (2 * math.pi) - math.pi end
local function opener(ctx, memory, target)
    memory.opening_target, memory.opening_until = target.ref, ctx.tick + math.ceil(.55 / ctx.step_seconds)
    return {movement = "stop"}, "Committing concealed opener", true
end

function M.plan(ctx, memory, target, objective)
    local me = ctx.self
    if not me.capabilities.sneak or ctx.combat_enabled == false then return nil end
    if ctx.match.carrying then
        if me.sneaking then return {secondary = true}, "Revealing to carry flag" end
        return nil
    end
    if me.mounted or me.mount_casting then return nil end
    if target and memory.opening_target == target.ref and ctx.tick < (memory.opening_until or 0) and
        me.weapon.phase ~= "recover" and target.distance <= me.attack.range then
        return {movement = "stop"}, "Committing concealed opener", true
    end
    if memory.control_guard then
        local controlled = false
        for _, other in ipairs(ctx.contacts) do
            if other.ref == memory.control_guard and other.damage_breaks_control then controlled = true; break end
        end
        if controlled and ctx.tick < memory.control_until and memory.control_bypass and
            geometry.distance(me.position, memory.control_bypass) > .7 then
            return {movement = "local", destination = memory.control_bypass}, "Bypassing sapped guard"
        end
        memory.control_guard, memory.control_bypass = nil, nil
    end
    local near_objective = objective and geometry.distance(me.position, objective.position) < 32
    local threatened = false
    for _, other in ipairs(ctx.contacts) do
        if other.relation == -1 and other.distance < 26 then threatened = true; break end
    end
    if not me.sneaking then
        if ctx.tick >= (memory.objective_reveal_until or 0) and (target or threatened or near_objective or me.vanish_ready) and
            (not me.in_combat or me.vanish_ready) and (me.vanish_ready or (me.sneak_ready_in or 0) <= 0) and
            (me.weapon.phase == "idle" or me.weapon.phase == "recover") then
            memory.flank_target, memory.flank_since = nil, nil
            return {secondary = true}, me.vanish_ready and "Vanishing to reposition" or "Concealing approach"
        end
        return nil
    end
    if (me.stealth_cover or 0) > 0 and target then
        local away = geometry.step(me.position, target.position, -4)
        return {movement = "local", destination = away}, "Repositioning under vanish cover"
    end
    local close_opening = target and target.relation == -1 and target.distance <= me.attack.range * .9 and
        not target.in_combat and target.weapon.phase == "idle" and me.health > me.max_health * .5
    if memory.retreat and target and target.relation == -1 and not close_opening then
        return {movement = "local", destination = geometry.step(me.position, target.position, -6)}, "Withdrawing under concealment"
    end
    if not target or target.relation ~= -1 then return nil end
    if memory.flank_target ~= target.ref then
        memory.flank_target, memory.flank_since = target.ref, ctx.tick
    end
    -- Sap's authored control is short. Use it to bypass an unengaged guard or
    -- cover an objective interaction; do not immediately break it with a blade.
    if objective and target.distance < 2.3 and not target.in_combat and not target.disabled and
        geometry.distance(target.position, objective.position) < 14 and
        ctx.tick >= (memory.sap_retry or 0) then
        for _, ability in ipairs(me.abilities) do
            if ability.requires_sneak and ability.unaware_target and ability.available and
                ability.cooldown <= 0 and ability.resource >= ability.cost and target.distance <= ability.range and
                me.weapon.phase == "idle" then
                memory.sap_retry = ctx.tick + 12
                local side = (me.serial or me.ref) % 2 == 0 and 1 or -1
                local point = geometry.offset(target.position, side * (me.radius + target.radius + .9), 0, 0, target.yaw)
                memory.control_bypass = geometry.support(point, me.position, me.radius)
                memory.control_guard, memory.control_until = target.ref, ctx.tick + math.floor(ability.duration / ctx.step_seconds)
                return {abilities = {{slot = ability.slot, target = target.ref}}}, "Sapping objective guard"
            end
        end
    end
    if close_opening then return opener(ctx, memory, target) end
    local delta = geometry.delta(target.position, me.position)
    local angle = math.atan(delta[1], delta[3])
    local rear = target.yaw + math.pi
    local turn = wrap(rear - angle)
    local behind = math.cos(angle - target.yaw) < -.15
    if behind and target.distance <= me.attack.range * .9 then return opener(ctx, memory, target) end
    -- Once committed nearby, do not orbit a turning opponent indefinitely.
    if ctx.tick - memory.flank_since > 120 and target.distance <= me.attack.range then return nil end
    if target.distance > 26 then return nil end
    local orbit = math.max(3.2, math.min(8, target.distance))
    if not behind then orbit = math.max(7.5, orbit) end
    local next_angle = angle + math.max(-.75, math.min(.75, turn))
    local point = behind and geometry.offset(target.position, 0, 0, -me.attack.range * .72, target.yaw) or
        geometry.offset(target.position, math.sin(next_angle) * orbit, 0, math.cos(next_angle) * orbit)
    local floor = geometry.support(point, me.position, me.radius)
    if floor then
        return {movement = geometry.distance(me.position, floor) > 10 and "route" or "local", destination = floor,
                look = {yaw = math.atan(-delta[1], -delta[3]), pitch = 0}}, "Flanking from concealment"
    end
    -- A wall can rule out the rear. Let normal supported combat handle it.
    return nil
end

return M
