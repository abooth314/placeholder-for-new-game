local M = {}

local function held(site, me)
    return site.owner == me.faction and not site.contested
end

function M.assign(ctx, memory, sites)
    local me = ctx.self
    local slot = ctx.mode.roster_slot - 1
    local home = me.faction == 0 and 1 or 3
    local away = 4 - home
    -- Two home riders, four at the central crossing, two on the wide attack.
    -- One home rider stays on defense. The second joins the field after a claim.
    local opening = (slot == 0 or slot == 1) and home or
                    (slot == 5 or slot == 6) and away or 2
    local post = sites[opening]
    if slot == 0 then return post, "Home watch" end

    local urgent, lowest = nil, math.huge
    for _, site in ipairs(sites) do
        local defend = site.owner == me.faction and site.contested and site.challenger ~= me.faction
        for _, report in ipairs(ctx.reports) do
            if (site.owner == me.faction or site.challenger == me.faction) and report.expires > ctx.tick and
                (report.kind == "incoming" or report.kind == "threat") and
                geometry.distance(site.position, report.position) < 12 then defend = true; break end
        end
        if defend then
            local distance = geometry.distance(me.position, site.position)
            if distance < 100 and distance < lowest then urgent, lowest = site, distance end
        end
    end
    if urgent then return urgent, "Relieving" end

    -- Keep a covering pair at Waterworks through contention and afterward.
    local screen = opening == 2 and (slot == 2 or slot == 3)
    -- The first channel only starts thirty seconds of contention. Keep
    -- its escorts within reach through the exposed first half of the claim
    -- before rotating. Otherwise a fast rider can leave even before the
    -- rest of the opening group has made contact with the flag.
    local cover_claim = post.challenger == me.faction and (post.seconds > 15 or slot == 5)
    if cover_claim then return post, "Screening claim at" end

    -- Two scoring posts beat one in Blitz. If that income will win the
    -- race, exchange a home escort and a field rider between the two flags
    -- and keep reserves on both approaches. Keep one raider pressuring the
    -- third flag. The other riders can still contest it when their opening
    -- assignment is secured. A crew too far behind on two needs that flag.
    local controlled = {}
    for _, site in ipairs(sites) do
        if held(site, me) or site.challenger == me.faction then
            controlled[#controlled + 1] = site
        end
    end
    local one_rate, two_rate = ctx.mode.one_post_rate, ctx.mode.two_post_rate
    if #controlled == 2 and (slot == 1 or slot == 4) and two_rate and two_rate > 0
        and (ctx.match.score_limit - ctx.match.team_score) * one_rate <=
            (ctx.match.score_limit - ctx.match.opposing_score) * two_rate then
        local anchor, field = controlled[1], controlled[2]
        if field.variant == home then anchor, field = field, anchor end
        if slot == 4 then return anchor, "Reinforcing" end
        return field, "Reinforcing"
    end
    if screen or post.interactable then
        return post, "Advancing to"
    end
    local best, cost = nil, math.huge
    for _, site in ipairs(sites) do
        if site.interactable then
            local value = geometry.distance(me.position, site.position)
            if site.occupied then value = value + 20 end
            if site.variant == memory.goal_site then value = value - 16 end
            if value < cost then best, cost = site, value end
        end
    end
    return best or post, best and "Rotating to" or "Covering"
end

local function supported(goal, radius, me)
    local floor = geometry.support(goal, goal, radius)
    if floor then return floor end
    for i = 1, 6 do
        local angle = (i + me.serial) * math.pi / 3
        local alternative = geometry.offset(goal, 2.5 * math.sin(angle), 0, 2.5 * math.cos(angle))
        floor = geometry.support(alternative, goal, radius)
        if floor then return floor end
    end
end

function M.travel(ctx, memory, site, duty)
    local me = ctx.self
    local distance = geometry.distance(me.position, site.position)
    local reason = duty .. " post " .. site.variant
    if memory.goal_site ~= site.variant then
        memory.goal_site, memory.footprint, memory.bypass = site.variant, nil, nil
    end
    if me.mount_casting then return {}, "Casting mount", 4 end
    if me.mounted and distance < 17 then return {dismount = true}, "Dismounting at post", 3 end
    if distance > 36 and me.mount_available and not me.mounted and not me.sneaking and not me.in_combat and not me.indoors
        and ctx.tick >= (memory.mount_retry or 0) then
        memory.mount_retry = ctx.tick + 150
        return {mount = true}, "Mounting for " .. reason, 4
    end
    local goal = site.position
    if not site.interactable or site.occupied then
        local angle = 2.399963 * me.serial
        goal = geometry.offset(goal, 6.5 * math.sin(angle), 0, 6.5 * math.cos(angle))
        local guard = supported(goal, me.radius, me)
        if guard and geometry.distance(me.position, guard) < 2 then
            memory.footprint, memory.bypass = nil, nil
            return {look = {yaw = angle + math.sin(ctx.seconds * .27), pitch = 0}},
                   "Guarding post " .. site.variant, 6
        end
        goal = guard or site.position
    end
    local floor = supported(goal, me.radius, me)
    if not floor then return {}, "Checking footing at " .. reason, 8 end

    -- A swimmer or a body resting on a prop can be off the walking graph.
    -- Choose a nearby supported landing column. The normal movement owners
    -- interpret the jump as swimming ascent or a physical jump from contact.
    if memory.escape_floor and ctx.tick < memory.escape_until then
        return {movement = "local", destination = memory.escape_floor}, "Returning to walkable ground", 3
    end
    if me.route_failed and not me.airborne then
        local footing = geometry.support(me.position, me.position, me.radius)
        if not footing or geometry.distance(me.position, footing) > .1 then
            local delta = geometry.delta(me.position, floor)
            local yaw = math.atan(delta[1], delta[3]) + (memory.escape_turn or 0)
            for _, reach in ipairs({4.5, 7, 10}) do
                for _, turn in ipairs({0, .8, -.8, 1.6, -1.6, 3.14}) do
                    local column = geometry.offset(me.position, 0, 0, reach, yaw + turn)
                    local landing = geometry.support(column, me.position, me.radius)
                    if landing then
                        memory.escape_turn = (memory.escape_turn or 0) + 1.57
                        memory.escape_floor, memory.escape_until = landing, ctx.tick + 45
                        return {movement = "local", destination = landing, dismount = me.mounted,
                                jump = me.capabilities.jump, look = {yaw = yaw + turn, pitch = 0}},
                               "Leaving unsupported footing", 3
                    end
                end
            end
        end
    end

    -- Native routes can initially travel away from the flag. Sample actual
    -- displacement rather than declining flag distance before bypassing a jam.
    if not memory.footprint or geometry.distance(me.position, memory.footprint) > 1.25 then
        memory.footprint, memory.still_since = me.position, ctx.tick
    elseif ctx.tick - memory.still_since > 84 then
        memory.still_since = ctx.tick
        local delta = geometry.delta(me.position, floor)
        local yaw = math.atan(delta[1], delta[3])
        memory.side = -(memory.side or (me.serial % 2 == 0 and 1 or -1))
        for _, turn in ipairs({1, -1}) do
            local step = geometry.offset(me.position, 2.7 * turn * memory.side, 0, .5, yaw)
            local clear = geometry.support(step, me.position, me.radius)
            if clear then
                memory.bypass, memory.bypass_until = clear, ctx.tick + 24
                break
            end
        end
    end
    if memory.bypass and ctx.tick < memory.bypass_until and geometry.distance(me.position, memory.bypass) > .65 then
        return {movement = "local", destination = memory.bypass}, "Clearing blocked approach to post " .. site.variant, 3
    end
    memory.bypass = nil
    return {movement = "route", destination = floor}, reason, 6
end

return M
