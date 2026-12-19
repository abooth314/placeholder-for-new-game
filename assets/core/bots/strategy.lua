local M = {}
local function distance(a, b) return geometry.distance(a, b) end
local function affinity(serial, id)
    -- Include the identity's bytes: equally long object tokens are distinct duties.
    local hash = serial * 37
    for i = 1, #id do hash = (hash * 33 + string.byte(id, i)) % 65521 end
    return hash % 17
end
local function coverage(ctx, position, radius)
    local allies, foes = 0, 0
    for i, other in ipairs(ctx.contacts) do
        if i > 16 then break end
        if distance(other.position, position) < radius then
            if other.relation == 1 then allies = allies + 1
            elseif other.relation == -1 and not other.disabled then foes = foes + 1 end
        end
    end
    return allies, foes
end

function M.choose(ctx, memory)
    local me, best, score = ctx.self, nil, -math.huge
    if ctx.mode.assignment then return ctx.mode.assignment end
    local serial = me.serial or me.ref
    local defender = serial % 5 == 0
    local escort = serial % 3 == 0 or me.capabilities.heal
    for _, object in ipairs(ctx.objects) do
        local known = object.state_known
        local useful = not known or object.available
        local value, radius = nil, object.use_radius or 3
        if useful then
            if object.kind == "flag" and not object.carried and
                (not known or object.owner ~= me.faction or object.dropped) then
                value = object.dropped and object.owner == me.faction and 125 or 62
            elseif object.kind == "carrier" and known and object.carried then
                value = object.owner ~= me.faction and 135 or escort and 90 or nil
            elseif object.kind == "stand" and known and object.owner == me.faction and defender then
                value = 66
            elseif object.kind == "site" then
                local allies, foes = coverage(ctx, object.position, math.max(16, radius + 8))
                value = not known and 42 or object.owner ~= me.faction and 52 or defender and 43 or 12
                if object.contested then
                    value = value + (object.owner == me.faction and 38 or 18)
                    if object.owner ~= me.faction and allies >= 2 and foes > 0 then value = value - math.min(4, allies) * 12 end
                end
                -- Reinforce a pressured post, leave a useful watch, and release surplus guards.
                if known and object.owner == me.faction then
                    value = value + math.min(3, foes) * 10 - math.max(0, allies - 1) * 13
                else
                    value = value - math.max(0, allies - 2) * 9
                    if me.capabilities.sneak then value = value + 12 - foes * 6 end
                end
                if object.occupied then value = value - 8 end
            elseif object.kind == "cart" then
                local allies, foes = coverage(ctx, object.position, math.max(12, radius))
                value = 72 + math.min(3, foes) * 7 - math.max(0, allies - 2) * 14
            elseif object.kind == "pickup" and me.health < me.max_health * .65 then value = 75
            elseif object.kind == "supply" and me.max_mana > 0 and me.mana < me.max_mana * .35 then value = 64
            elseif object.kind == "gate" and known and object.owner ~= me.faction and not object.breached then value = 38
            elseif object.kind == "commander" and (not known or object.owner ~= me.faction) then value = 48
            elseif object.kind == "exit" and known and object.variant == 3 and not object.interactable and object.owner == me.faction then value = 250
            elseif object.kind == "portal" and ctx.tick < (memory.transit_until or 0) then value = 180 end
        end
        if value then
            local d = distance(me.position, object.position)
            value = value - math.min(35, d * .13) + affinity(serial, object.variation_id or object.id)
            if object.id == memory.object then value = value + 9 end
            if value > score then best, score = object, value end
        end
    end
    for _, post in ipairs(ctx.mode.objectives or ctx.objectives) do
        if post.active then
            local allies, foes = coverage(ctx, post.position, (post.radius or 3) + 8)
            local value = (post.owner ~= me.faction and 48 or defender and 44 or 14) +
                (post.contested and 35 or 0) + math.min(3, foes) * 6 - math.max(0, allies - 2) * 10 -
                math.min(35, distance(me.position, post.position) * .13) + affinity(serial, post.id)
            if post.id == memory.object then value = value + 9 end
            if value > score then
                best, score = {id = post.id, kind = "objective", position = post.position,
                    owner = post.owner, use_radius = post.radius or 3, contested = post.contested}, value
            end
        end
    end
    return best
end

function M.engage(ctx, other, objective)
    if other.relation ~= -1 then return true end
    -- A disabled, damage-breakable guard is an opportunity to move past it.
    if other.damage_breaks_control then return false end
    if other.carrying then return true end
    if not objective or ctx.self.role == "npc" then return true end
    local me = ctx.self
    if ctx.match.carrying then return other.distance < math.max(7, me.attack.range) end
    if not me.sneaking and other.distance <= other.attack.range + 1 then return true end
    local perimeter = math.max(12, (objective.use_radius or objective.radius or 3) + 10)
    local at_goal = distance(other.position, objective.position)
    if objective.kind == "carrier" then return at_goal < 12 or other.distance < 5 end
    if objective.owner == me.faction then return at_goal < perimeter or other.distance < 5 end
    if me.capabilities.sneak and me.sneaking and not me.in_combat then
        return at_goal < perimeter or other.distance < 2.5
    end
    -- Do not cross the map after a passer-by. Nearby fights and the objective's
    -- defenders remain legitimate targets, including a ranged firing position.
    return other.distance < math.max(7, me.attack.range) or at_goal < perimeter
end

return M
