local targets = require("core:bot-targets")
local movement = require("core:bot-movement")
local combat = require("core:bot-combat")
local abilities = require("core:bot-abilities")
local objects = require("core:bot-objects")
local reports = require("core:bot-reports")
local navigation = require("core:bot-navigation")
local stealth = require("core:bot-stealth")
return function(ctx, memory)
    local me, p = ctx.self, ctx.parameters
    memory.anchor = memory.anchor or me.position
    if me.disabled then return {command = {}, memory = memory, next_ticks = 1, reason = "Disabled"} end
    if ctx.match and ctx.match.present and not ctx.match.active then
        return {command = {}, memory = memory, next_ticks = 1, reason = "Waiting for match"}
    end
    for _, object in ipairs(ctx.objects) do
        if object.occupied and object.parent == tostring(me.ref) then
            return {command = {}, memory = memory, next_ticks = 1, reason = "Channeling observed object"}
        end
    end
    local request, request_reason, objective
    if me.role ~= "npc" then
        request, request_reason = reports.choose(ctx, memory)
        if ctx.match and ctx.match.carrying then request = nil end
        if request then
            objective = request.destination and {kind = "order", position = request.destination, owner = me.faction} or nil
        else request, request_reason, objective = objects.choose(ctx, memory) end
    end
    local target, patient, strength, threat = targets.choose(ctx, memory, objective)
    if ctx.combat_enabled == false then target, patient = nil, nil end
    local goal, mode, reason, sprint, quiet = movement.choose(ctx, memory, target, strength, threat)
    local command = {movement = mode, destination = goal, sprint = sprint}
    local investigating = reason == "Investigating evidence" and goal and geometry.distance(me.position, goal) < 10 and
        not ctx.match.carrying and (not objective or (objective.kind ~= "carrier" and objective.kind ~= "flag" and objective.kind ~= "order"))
    local holding_duty = objective and objective.owner == me.faction and target and target.relation == -1 and
        not memory.retreat and target.distance > me.attack.range and
        geometry.distance(target.position, objective.position) > math.max(12, (objective.use_radius or 3) + 10)
    if request and not investigating and (not target or holding_duty or (ctx.match and ctx.match.carrying) or
        (request.use and (not threat or threat.distance > 5))) then
        command, reason = request, request_reason; goal = command.destination
    end
    local concealed, conceal_reason, attack_allowed = stealth.plan(ctx, memory, target, objective)
    if concealed then command, reason, goal, quiet = concealed, conceal_reason, concealed.destination, not attack_allowed end
    if command.destination then
        local desired = command.destination
        local floor = geometry.support(desired, desired, me.radius) or geometry.support(desired, me.position, me.radius)
        if not floor then
            -- Lua chooses each alternative point. The native query evaluates
            -- only that requested point's support and static clearance.
            for ring = 1, 2 do
                for probe = 1, 6 do
                    local angle = (probe + (me.serial or 0) % 6) * math.pi / 3
                    local candidate = geometry.offset(desired, ring * math.cos(angle), 0, ring * math.sin(angle))
                    floor = geometry.support(candidate, candidate, me.radius) or geometry.support(candidate, me.position, me.radius)
                    if floor then break end
                end
                if floor then break end
            end
        end
        command.destination, goal = floor, floor
        if not floor then command.movement, reason = "stop", "No supported destination" end
    end
    if goal then
        local delta = geometry.delta(me.position, goal)
        if delta[1] * delta[1] + delta[3] * delta[3] > 0.01 then
            command.look = {yaw = math.atan(delta[1], delta[3]), pitch = 0}
        end
    end
    if quiet then
        navigation.apply(ctx, memory, command, objective)
        return {command = command, memory = memory, next_ticks = 1, reason = reason}
    end
    combat.requests(ctx, target, command)
    combat.secondary(ctx, target, patient, command, memory)
    local ability = not command.secondary and not command.guard and abilities.choose(ctx, target, patient, memory.retreat, memory) or nil
    if ability then command.abilities = {ability}; command.primary = false end
    if goal and not target and not me.sneaking and not command.secondary and not command.abilities and not (ctx.match and ctx.match.carrying) and not me.in_combat and not me.indoors and me.mount_available and me.health > me.max_health * p.mount_health and
        geometry.distance(me.position, goal) > p.mount_distance then
        if not me.mounted then
            command.movement, command.destination = "stop", nil
            command.mount = not me.mount_casting
            reason = me.mount_casting and "Casting mount" or "Mounting"
        end
    elseif me.mounted and (target or command.use or command.movement == "stop" or (ctx.match and ctx.match.carrying) or
        (goal and geometry.distance(me.position, goal) < (p.dismount_distance or 14))) then command.dismount = true end
    if me.mount_casting then command.movement, command.destination = "stop", nil end
    navigation.apply(ctx, memory, command, objective)
    memory.decisions = (memory.decisions or 0) + 1
    return {command = command, memory = memory, next_ticks = 1, reason = reason}
end
