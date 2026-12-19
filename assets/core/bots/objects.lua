local strategy = require("core:bot-strategy")
local M = {}

-- At the pickup a close escort can physically pin its own carrier. Use
-- only the observed friendly carrier and the public stands. Leave the
-- centre clear, then let the ordinary plans resume after the handoff.
local function clear_lane(ctx)
    local me, carrier, home, away = ctx.self
    for _, o in ipairs(ctx.objects) do
        if o.state_known then
            if o.kind == "carrier" and o.owner == me.faction and o.carried then carrier = o
            elseif o.kind == "stand" then
                if o.owner == me.faction then home = o.approach or o.position
                else away = o.approach or o.position end
            end
        end
    end
    if not carrier or not home or not away or geometry.distance(carrier.position, away) > 7
        or geometry.distance(me.position, carrier.position) > 6 then return end
    local ray = geometry.delta(carrier.position, home)
    local length = math.sqrt(ray[1]^2 + ray[3]^2)
    if length < 1 then return end
    local delta = geometry.delta(carrier.position, me.position)
    local lateral = (delta[1]*ray[3] - delta[3]*ray[1])/length
    local along = (delta[1]*ray[1] + delta[3]*ray[3])/length
    if along < -1.4 or math.abs(lateral) > 2.8 then
        return {movement = "stop"}, "Screening friendly carrier", carrier
    end
    local side = lateral < 0 and -1 or 1
    if math.abs(lateral) < .1 then side = (me.serial or me.ref) % 2 == 0 and 1 or -1 end
    local point = geometry.offset(carrier.position, side * 4.1, 0, along, math.atan(ray[1], ray[3]))
    return {movement = "local", destination = point}, "Clearing carrier lane", carrier
end

function M.choose(ctx, memory)
    local me = ctx.self
    if me.route_failed and ctx.tick >= (memory.portal_cooldown or 0) then
        memory.transit_until = ctx.tick + 180
    end
    if ctx.match and ctx.match.carrying then
        for _, object in ipairs(ctx.objects) do
            if object.kind == "stand" and object.owner == me.faction then
                local d = geometry.distance(me.position, object.position)
                if d <= math.max(0.5, object.use_radius * 0.5) then
                    return {movement = "stop"}, "Waiting at home stand", object
                end
                return {movement = "route", destination = object.approach or object.position}, "Returning carried flag", object
            end
        end
    end
    if ctx.match and ctx.match.present and not ctx.match.carrying then
        local move, reason, escort = clear_lane(ctx)
        if move then return move, reason, escort end
    end
    local best = strategy.choose(ctx, memory)
    if not best then return nil end
    memory.object = best.id
    local reach = best.use_radius or 3
    local distance = geometry.distance(me.position, best.position)
    if best.kind == "exit" and best.variant == 3 and not best.interactable then
        if not me.airborne and distance < best.use_radius and me.current_speed < 0.5 then
            memory.exit_stalled = (memory.exit_stalled or 0) + 1
        else memory.exit_stalled = 0 end
        if memory.exit_stalled > 20 and best.approach then memory.exit_backing = true end
        if memory.exit_backing and best.approach and not me.airborne then
            if geometry.distance(me.position, best.approach) > 0.7 then
                return {movement = "route", destination = best.approach}, "Repositioning for ledge"
            end
            memory.exit_backing, memory.exit_stalled = nil, 0
        end
        return {movement = "route", destination = best.position,
                jump = not me.airborne and me.current_speed > 0.5 and distance < best.use_radius},
               "Leaving observed ledge"
    end
    if best.kind == "carrier" then
        if best.owner == me.faction and distance < 5 then return {movement = "stop"}, "Screening friendly carrier", best end
        return {movement = "route", destination = best.position}, best.owner == me.faction and "Escorting flag carrier" or "Intercepting flag carrier", best
    end
    if best.kind == "cart" and distance <= math.max(1, reach * 0.5) then
        return {movement = "stop"}, "Escorting cart", best
    end
    if (best.kind == "site" and best.state_known and not best.interactable or best.kind == "stand" or best.kind == "objective") and
        distance <= math.max(1, reach * 0.5) then
        return {movement = "stop"}, "Holding observed " .. best.kind, best
    end
    if best.state_known and best.interactable and best.kind ~= "cart" and distance <= reach then
        if me.sneaking and (best.kind == "site" or best.kind == "flag") then
            memory.objective_reveal_until = ctx.tick + 90
            return {secondary = true}, "Revealing for objective interaction", best
        end
        if best.kind == "portal" then
            memory.transit_until, memory.portal_cooldown = 0, ctx.tick + 240
        end
        return {movement = "stop", use = best.id}, "Using observed " .. best.kind, best
    end
    return {movement = "route", destination = best.approach or best.position}, "Approaching observed " .. best.kind, best
end
return M
