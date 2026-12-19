local M = {}

function M.apply(ctx, memory, command, objective)
    local me, goal = ctx.self, command.destination
    if not goal or command.use or command.jump or command.mount or me.airborne or me.swimming then return end
    if command.movement ~= "route" then return end
    local nav = memory.navigation
    if not nav or geometry.distance(nav.goal, goal) > 2 then
        nav = {goal = goal, footprint = me.position, since = ctx.tick, retry = 0}
        memory.navigation = nav
    end
    if geometry.distance(me.position, nav.footprint) > 1.4 then
        nav.footprint, nav.since = me.position, ctx.tick
    end
    if nav.waypoint then
        if geometry.distance(me.position, nav.waypoint) < 1.8 or ctx.tick >= nav.until_tick or me.route_failed then
            nav.waypoint, nav.retry, nav.since = nil, ctx.tick + 90, ctx.tick
        else
            command.destination = nav.waypoint
            command.movement = nav.local_step and "local" or "route"
            return
        end
    end
    local remaining = geometry.distance(me.position, goal)
    local stalled = remaining > 3 and ctx.tick - nav.since >= 90
    if ctx.tick < nav.retry then return end
    local danger = false
    if me.sneaking and remaining > 18 and not me.indoors then
        local ray = geometry.delta(me.position, goal)
        local length = math.sqrt(ray[1] * ray[1] + ray[3] * ray[3])
        for _, other in ipairs(ctx.contacts) do
            if other.relation == -1 and other.distance < 26 then
                local p = geometry.delta(me.position, other.position)
                local along = (p[1] * ray[1] + p[3] * ray[3]) / math.max(.1, length)
                local cross = math.abs(p[1] * ray[3] - p[3] * ray[1]) / math.max(.1, length)
                if along > 0 and along < math.min(24, length) and cross < 8 then danger = true end
            end
        end
    end
    if not stalled and not me.route_failed and not danger then return end
    -- Choose supported terrain beside the approach, including off-road ground.
    -- Native routes and swept movement still decide whether it can be traversed.
    local ray = geometry.delta(me.position, goal)
    local yaw = math.atan(ray[1], ray[3])
    nav.side = -(nav.side or ((me.serial or me.ref) % 2 == 0 and 1 or -1))
    local reach, width = stalled and 1 or math.min(14, remaining * .4), stalled and 3 or 10
    local selected, best = nil, -math.huge
    for _, side in ipairs({nav.side, -nav.side}) do
        local point = geometry.offset(me.position, width * side, 0, reach, yaw)
        local floor = geometry.support(point, me.position, me.radius)
        if floor then
            local safety = -geometry.distance(floor, goal) * .05
            for _, other in ipairs(ctx.contacts) do
                if other.relation == -1 then safety = safety + math.min(12, geometry.distance(floor, other.position)) end
            end
            if safety > best then selected, best = floor, safety end
        end
    end
    nav.retry, nav.since = ctx.tick + 90, ctx.tick
    if selected then
        nav.waypoint, nav.until_tick, nav.local_step = selected, ctx.tick + (stalled and 30 or 180), stalled
        command.destination, command.movement = selected, stalled and "local" or "route"
    end
end

return M
