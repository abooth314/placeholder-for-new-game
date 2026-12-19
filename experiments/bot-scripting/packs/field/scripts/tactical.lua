local targets = require("field:targets")
local movement = require("field:movement")
local combat = require("field:combat")
local abilities = require("field:abilities")
local objects = require("field:objects")
local reports = require("field:reports")
return function(ctx, memory)
    local me, p = ctx.self, ctx.parameters
    if me.disabled then return {command = {}, memory = memory, next_ticks = 1, reason = "Disabled"} end
    local target, patient, strength = targets.choose(ctx, memory)
    local goal, mode, reason, sprint = movement.choose(ctx, memory, target, strength)
    local command = {movement = mode, destination = goal, sprint = sprint}
    if not target then
        local request, report_reason = reports.choose(ctx, memory)
        if not request then request, report_reason = objects.choose(ctx, memory) end
        if request then command, reason = request, report_reason; goal = command.destination end
    end
    combat.requests(ctx, target, command)
    combat.secondary(ctx, target, patient, command, memory)
    local ability = abilities.choose(ctx, target, patient, memory.retreat)
    if ability then command.abilities = {ability}; command.primary = false end
    if goal and not target and not me.in_combat and not me.indoors and me.mount_available and me.health > me.max_health * p.mount_health and
        geometry.distance(me.position, goal) > p.mount_distance then
        if not me.mounted then
            command.movement, command.destination = "stop", nil
            command.mount = not me.mount_casting
            reason = me.mount_casting and "Casting mount" or "Mounting"
        end
    elseif me.mounted and target then command.dismount = true end
    if me.mount_casting then command.movement, command.destination = "stop", nil end
    memory.decisions = (memory.decisions or 0) + 1
    return {command = command, memory = memory, next_ticks = 1, reason = reason}
end
