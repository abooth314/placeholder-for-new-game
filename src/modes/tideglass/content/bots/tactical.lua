local combat = require("core:bot-tactical")
local reports = require("core:bot-reports")
local objectives = require("tideglass:objectives")
local stealth = require("core:bot-stealth")
local navigation = require("core:bot-navigation")

local function reply(command, memory, reason, ticks)
    return {command = command, memory = memory, reason = reason, next_ticks = ticks}
end

return function(ctx, memory)
    local me = ctx.self
    if me.disabled then return reply({}, memory, "Disabled", 2) end
    if not ctx.match.active then return reply({}, memory, "Waiting for match", 4) end
    local route, sites = {}, {}
    for _, object in ipairs(ctx.objects) do
        if object.kind == "portal" and object.variant and object.variant >= 100 and object.variant < 112 then
            route[object.variant - 99] = object.position
        elseif object.kind == "site" and object.variant and object.variant >= 1 and object.variant <= 3
            and ctx.mode.post_challengers then
            object.challenger = ctx.mode.post_challengers[object.variant]
            sites[object.variant] = object
        end
    end
    if me.faction == 1 and not memory.landing_done then
        if not memory.landing_started then
            if route[1] and me.indoors and geometry.distance(me.position, route[1]) < 15 then
                memory.landing_started, memory.landing_stage, memory.landing_tick = true, 1, ctx.tick
                local distance = geometry.distance(me.position, route[1])
                local pair = me.serial % 2
                memory.landing_rank = (distance < 3.8 and 0 or distance < 5.1 and 2 or
                    distance < 6.7 and 4 or 6) + pair
            else memory.landing_done = true end
        end
        if memory.landing_started and not memory.landing_done then
            -- Front and central slots merge first, with another body released every two seconds.
            local rank = memory.landing_rank
            if ctx.tick < memory.landing_tick + rank * 60 then
                return {command = {}, memory = memory, next_ticks = 4, reason = "Waiting for hold stair"}
            end
            -- Finish climbing onto the top landing before turning sideways;
            -- otherwise a body can turn into the edge of the overhead deck.
            local function reached(stage)
                -- The boarding landmark sits close to the hull; start the
                -- short outward leg before asking a capsule to stand in it.
                local limit = stage == 2 and .45 or stage == 4 and .7 or stage == 5 and 2.0 or
                    stage == 6 and 1.6 or 1.1
                return route[stage] and geometry.distance(me.position, route[stage]) < limit
            end
            while reached(memory.landing_stage) do
                memory.landing_stage = memory.landing_stage + 1
            end
            local goal = route[memory.landing_stage]
            if goal then
                local remaining = geometry.distance(me.position, goal)
                for _, ally in ipairs(ctx.contacts) do
                    -- A waiting soldier around the switchback can be nearer
                    -- to our next landmark while waiting for us at theirs.
                    -- Yield only to traffic that is actually moving.
                    if ally.relation == 1 and ally.current_speed > .35 and ally.distance < 2.6 then
                        local theirs = geometry.distance(ally.position, goal)
                        if theirs + .35 < remaining or (math.abs(theirs - remaining) <= .35 and ally.ref < me.ref) then
                            return {command = {}, memory = memory, next_ticks = 3, reason = "Yielding on the Landing route"}
                        end
                    end
                end
                -- Short local requests keep the hold and the overhead deck
                -- distinct when resolving stacked floors. Collision and each
                -- actual stair step remain owned by native movement.
                local step = geometry.step(me.position, goal, math.min(1.0, remaining))
                return {command = {movement = "local", destination = step}, memory = memory,
                        next_ticks = 3, reason = "Leaving the Landing ship: " .. memory.landing_stage .. " distance " .. remaining}
            end
            memory.landing_done = true
        end
    end

    if #sites ~= 3 then return combat(ctx, memory) end
    local site, duty = objectives.assign(ctx, memory, sites)
    ctx.mode.assignment = site
    local distance = geometry.distance(me.position, site.position)
    local contacts, engaged, close_threat = {}, false, false
    for _, other in ipairs(ctx.contacts) do
        -- Fight on the approach or in range of the post. Distant enemies
        -- passing through another district do not draw a defender off station.
        if other.relation ~= -1 or other.distance <= math.max(12, me.attack.range + 2)
            or (other.distance < 26 and geometry.distance(other.position, site.position) < 15) then
            contacts[#contacts + 1] = other
            if other.relation == -1 then
                engaged = true
                if other.distance < 9 then close_threat = true end
            elseif me.capabilities.heal and other.health < other.max_health * .88 and other.distance < me.attack.range then
                engaged = true
            end
        end
    end
    if site.occupied and site.parent == tostring(me.ref) then return reply({}, memory, "Channeling assigned post", 3) end
    if site.interactable and not site.occupied and distance <= site.use_radius - .12 and me.sneaking then
        memory.objective_reveal_until = ctx.tick + 90
        return reply({secondary = true}, memory, "Revealing to claim post", 2)
    end
    if site.interactable and not site.occupied and distance <= site.use_radius - .12
        and (not close_threat or (site.owner == me.faction and site.contested and site.seconds < 8)) then
        return reply({dismount = me.mounted, use = site.id}, memory, "Channeling post " .. site.variant, 3)
    end
    if engaged and ctx.combat_enabled then
        ctx.contacts = contacts
        memory.footprint = nil
        local result = combat(ctx, memory)
        local command = result.command
        if result.reason == "Approaching" and command.destination then
            -- A supported firing position can sit on a different navgraph
            -- component across a few metres of uneven ground. After a
            -- rejected route, make one bounded approach from our own floor
            -- before attempting another path to the moving contact.
            if me.route_failed and command.movement == "route" and ctx.tick >= (memory.combat_retry or 0) then
                local ray = geometry.delta(me.position, command.destination)
                local yaw = math.atan(ray[1], ray[3])
                memory.combat_side = -(memory.combat_side or 1)
                local d = math.min(3, geometry.distance(me.position, command.destination))
                for _, turn in ipairs({.45, -.65, 0}) do
                    local next_point = geometry.offset(me.position, 0, 0, d, yaw + turn * memory.combat_side)
                    local floor = geometry.support(next_point, me.position, me.radius)
                    if floor then
                        memory.combat_step, memory.combat_retry = floor, ctx.tick + 18
                        break
                    end
                end
            end
            if memory.combat_step and ctx.tick < memory.combat_retry then
                command.movement, command.destination = "local", memory.combat_step
                result.reason = "Recovering contact approach"
            end
        end
        result.next_ticks = 2
        return result
    end
    local concealed, conceal_reason = stealth.plan(ctx, memory, nil, site)
    if concealed then return reply(concealed, memory, conceal_reason, 2) end
    -- Role-addressed movement and support calls still use the shared
    -- report interpreter. Incoming calls were matched to their posts above.
    if #ctx.reports > 0 and duty ~= "Relieving" then
        local orders = {}
        for _, report in ipairs(ctx.reports) do
            if report.kind ~= "incoming" and report.kind ~= "threat" then orders[#orders + 1] = report end
        end
        ctx.reports = orders
        local order, reason = reports.choose(ctx, memory)
        if order then
            order.destination = geometry.support(order.destination, order.destination, me.radius)
            if order.destination then return reply(order, memory, reason, 6) end
        end
    end
    local command, reason, cadence = objectives.travel(ctx, memory, site, duty)
    navigation.apply(ctx, memory, command, site)
    return reply(command, memory, reason, cadence)
end
