local combat = require("core:bot-tactical")
local roads = require("coppermere:roads")
local stealth = require("core:bot-stealth")
local navigation = require("core:bot-navigation")
local openings = {
    {1,1,1, 2,2,2,2,2, 5,5,5,5, 4,4,4},
    {3,3,3, 2,2,2,2,2, 4,4,4,4, 5,5,5},
}
local function reply(command, memory, reason, ticks)
    return {command = command, memory = memory, reason = reason, next_ticks = ticks}
end
local function heading(a, b)
    local ray = geometry.delta(a, b)
    return math.atan(ray[1], ray[3])
end

local function walk(ctx, memory, goal, reason, road_leg)
    local me = ctx.self
    local yaw = heading(me.position, goal)
    -- A knockback can leave the pilot perched at a lip with a valid floor
    -- ahead but no continuous walking step. Measure the body independently
    -- of route changes before spending a jump on this exceptional case.
    if road_leg and geometry.distance(me.position, goal) > 3 then
        if not memory.footing or ctx.tick - memory.footing_tick > 12 or
            geometry.distance(me.position, memory.footing) > 1.5 then
            memory.footing, memory.still_since = me.position, ctx.tick
        elseif ctx.tick >= memory.still_since + 90 and me.capabilities.jump then
            local landing = geometry.support(geometry.step(me.position, goal, 3), me.position, me.radius)
            if landing then
                memory.still_since, memory.footing_tick, memory.route_goal = ctx.tick, ctx.tick, nil
                return reply({movement = "local", destination = landing, jump = true,
                              look = {yaw = yaw, pitch = 0}}, memory, "Jumping clear of blocked footing", 6)
            end
        end
        memory.footing_tick = ctx.tick
    else
        memory.footing = nil
    end
    -- A detour can initially take the body *away* from its road landmark.
    -- Keep the native search and its waypoints alive across these decisions.
    if memory.route_goal then
        if geometry.distance(goal, memory.route_goal) < 1 and ctx.tick < memory.route_until and not me.route_failed then
            return reply({movement = "route", destination = memory.route_goal}, memory, "Routing around obstruction", 6)
        end
        if road_leg and geometry.distance(goal, memory.route_goal) < 1 then
            memory.blocked_vertex = memory.vertex
        end
        memory.route_goal, memory.route_until, memory.stalls = nil, nil, 0
    end
    -- Check actual progress. After a stalled second try a supported side
    -- step, alternating sides if a wall or a queue occupies the first one.
    if ctx.tick >= (memory.progress_tick or 0) then
        local remaining = geometry.distance(me.position, goal)
        if memory.last_goal and geometry.distance(memory.last_goal, goal) < 1 and
            remaining > 1.6 and remaining > memory.last_remaining - .6 then
            memory.stalls = (memory.stalls or 0) + 1
            memory.side = -(memory.side or (me.serial % 2 == 0 and 1 or -1))
            memory.detour_until = ctx.tick + 12
            if road_leg and memory.stalls == 2 and me.capabilities.jump and not me.airborne then
                local landing = geometry.support(geometry.step(me.position, goal, math.min(4.5, remaining)), me.position, me.radius)
                if landing then
                    memory.detour_until, memory.progress_tick = ctx.tick, ctx.tick + 30
                    return reply({movement = "local", destination = landing, jump = true,
                                  look = {yaw = yaw, pitch = 0}}, memory, "Jumping clear of blocked footing", 6)
                end
            end
            if memory.stalls == 3 then
                memory.route_goal, memory.route_until = goal, ctx.tick + 450
                return reply({movement = "route", destination = goal}, memory, "Routing around obstruction", 6)
            end
        else
            memory.stalls = 0
        end
        memory.progress_tick, memory.last_goal, memory.last_remaining = ctx.tick + 30, goal, remaining
    end
    if ctx.tick < (memory.detour_until or 0) then
        local aside = geometry.offset(me.position, 2.8 * memory.side, 0, memory.stalls > 1 and -2 or .6, yaw)
        if geometry.support(aside, me.position, me.radius) then
            goal, reason = aside, "Clearing a blocked approach"
        end
    end
    -- A road landmark can be behind a tree, below a deck, or on a different
    -- terrace. Resolve the next few metres from the feet on this storey.
    local distance = geometry.distance(me.position, goal)
    local lead = math.min(distance, 4.5)
    local point = distance > lead and geometry.step(me.position, goal, lead) or goal
    local floor = geometry.support(point, me.position, me.radius)
    if not floor then
        local side = memory.side or (me.serial % 2 == 0 and 1 or -1)
        for _, turn in ipairs({.55, -.55, 1.1, -1.1}) do
            point = geometry.offset(me.position, 0, 0, lead, yaw + turn * side)
            floor = geometry.support(point, me.position, me.radius)
            if floor then break end
        end
    end
    if not floor then return reply({}, memory, "Checking blocked footing", 4) end
    return reply({movement = "local", destination = floor,
                  look = {yaw = yaw, pitch = 0}}, memory, reason, 6)
end

local function assembly(ctx, memory, gate)
    local me = ctx.self
    if gate.breached and memory.departed then return nil end
    local yaw = heading(gate.position, gate.approach)
    local offset = geometry.delta(gate.position, me.position)
    local forward = offset[1] * math.sin(yaw) + offset[3] * math.cos(yaw)
    if gate.breached and forward > 17 then
        memory.departed = true
        return nil
    end
    if not memory.lane then
        local lateral = offset[1] * math.cos(yaw) - offset[3] * math.sin(yaw)
        if gate.breached and math.abs(lateral) > 10 then
            local muster = me.faction == 0 and geometry.terrain_at(306.03, 196.10)
                                            or geometry.terrain_at(-316.81, -196.52)
            return walk(ctx, memory, muster, "Returning from camp graveyard", false)
        end
        memory.lane = math.max(-4.4, math.min(4.4, lateral))
        memory.row = math.max(0, math.min(2, math.floor((-forward - 18) / 2.8 + .5)))
        if not gate.breached then
            local column = math.max(0, math.min(4, math.floor(lateral / 2.16 + 2.5)))
            memory.slot = memory.row * 5 + column + 1
        end
    end
    local depth = gate.breached and 21 or -2.3 - memory.row * 2.2
    local goal = geometry.offset(gate.position, memory.lane, 0, depth, yaw)
    goal = geometry.support(goal, me.position, me.radius) or goal
    if not gate.breached and geometry.distance(me.position, goal) < .48 then
        return reply({look = {yaw = yaw, pitch = 0}}, memory, "Mustered at the gate", 5)
    end
    return walk(ctx, memory, goal, gate.breached and "Leaving camp" or "Mustering", false)
end

local function assignment(ctx, memory, sites)
    local me = ctx.self
    local slot = memory.slot or me.serial % 15 + 1
    local opening = openings[me.faction + 1][slot]
    local post = sites[opening]
    local sentinel = slot == 1 or slot == 2 or slot == 4 or slot == 9 or slot == 13
    -- Keep sentinels at their posts. Other squads can answer explicit
    -- friendly warnings within reinforcement distance and rotate after a cap.
    if not sentinel then
        local best, priority = nil, -math.huge
        for _, site in ipairs(sites) do
            local warned = site.seconds > 0 or (site.owner == me.faction and site.contested and site.interactable)
            for _, report in ipairs(ctx.reports) do
                if report.expires > ctx.tick and (report.kind == "incoming" or report.kind == "threat") and
                    geometry.distance(report.position, site.position) < 8 then warned = true; break end
            end
            if warned and (site.owner == me.faction or site.contested) then
                local d = geometry.distance(me.position, site.position)
                if d < 150 and -d > priority then best, priority = site, -d end
            end
        end
        if best then return best, true end
    end
    if sentinel or post.owner ~= me.faction or post.contested then return post end
    local best, cost = post, math.huge
    for _, site in ipairs(sites) do
        if site.interactable then
            local d = geometry.distance(me.position, site.position)
            if memory.travel_site == site.variant then d = d - 22 end
            if d < cost then best, cost = site, d end
        end
    end
    return best
end

return function(ctx, memory)
    local me, sites, gate = ctx.self, {}
    if me.disabled then return reply({}, memory, "Disabled", 2) end
    for _, object in ipairs(ctx.objects) do
        if object.kind == "gate" and object.owner == me.faction then gate = object
        elseif object.kind == "site" and object.variant then sites[object.variant] = object end
    end
    if not gate or #sites ~= 5 then return combat(ctx, memory) end
    local muster = assembly(ctx, memory, gate)
    if muster then return muster end
    local site, relief = assignment(ctx, memory, sites)
    ctx.mode.assignment = site
    local distance = geometry.distance(me.position, site.position)
    if me.mount_casting then return reply({}, memory, "Mounting for road travel", 4) end
    local contacts, engaged = {}, false
    for _, other in ipairs(ctx.contacts) do
        if other.relation ~= -1 or other.distance <= math.max(19, me.attack.range + 4) then
            contacts[#contacts + 1] = other
            if other.relation == -1 or (me.capabilities.heal and other.relation == 1 and
                other.health < other.max_health * .92 and other.distance < me.attack.range) then engaged = true end
        end
    end
    if engaged and ctx.combat_enabled then
        ctx.contacts = contacts
        memory.progress_tick, memory.last_goal = nil, nil
        local result = combat(ctx, memory)
        result.next_ticks = 2
        return result
    end
    if site.occupied and site.parent == tostring(me.ref) then return reply({}, memory, "Channeling assigned site", 3) end
    if site.interactable and not site.occupied and distance < site.use_radius - .25 and me.sneaking then
        memory.objective_reveal_until = ctx.tick + 90
        return reply({secondary = true}, memory, "Revealing to claim site", 2)
    end
    local concealed, conceal_reason = stealth.plan(ctx, memory, nil, site)
    if concealed then return reply(concealed, memory, conceal_reason, 2) end
    if site.interactable and not site.occupied and distance < site.use_radius - .25 then
        return reply({use = site.id, dismount = me.mounted}, memory, "Claiming site " .. site.variant, 3)
    end
    if distance < 14 and (not site.interactable or site.occupied) then
        local angle = me.serial * 2.399963
        local post = geometry.offset(site.position, 6 * math.cos(angle), 0, 6 * math.sin(angle))
        post = geometry.support(post, site.position, me.radius)
        if post and geometry.distance(me.position, post) > 1.5 then
            return walk(ctx, memory, post, "Taking guard post", false)
        end
        return reply({dismount = me.mounted, look = {yaw = angle + .7 * math.sin(ctx.seconds * .45), pitch = 0}},
                     memory, "Guarding site " .. site.variant, 8)
    end
    if distance > 55 and me.mount_available and not me.mounted and not me.sneaking and not me.indoors and
       not me.in_combat and ctx.tick >= (memory.mount_retry or 0) then
        memory.mount_retry = ctx.tick + 120
        return reply({mount = true}, memory, "Mounting for road travel", 4)
    end
    -- Concealed raiders can leave the road and use the ordinary surface graph
    -- for the last approach. A failed or stalled attempt returns to the surveyed
    -- roads; it never assumes that a supported endpoint proves a clear path.
    if me.capabilities.sneak and me.sneaking and distance > 16 and distance < 65 and not me.indoors then
        if memory.terrain_site ~= site.variant then
            memory.terrain_site, memory.terrain_until = site.variant, ctx.tick + 360
        end
        if not me.route_failed and ctx.tick < memory.terrain_until then
            local command = {movement = "route", destination = site.position}
            navigation.apply(ctx, memory, command, site)
            return reply(command, memory, "Taking terrain approach to site " .. site.variant, 4)
        end
        memory.terrain_until = 0
    end
    local goal = distance < 15 and site.position or roads.toward(me, memory, site)
    return walk(ctx, memory, goal, (relief and "Reinforcing site " or "Marching to site ") .. site.variant, distance >= 15)
end
