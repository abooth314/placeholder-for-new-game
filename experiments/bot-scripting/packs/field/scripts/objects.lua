local M = {}
function M.choose(ctx, memory)
    local me, best, score = ctx.self, nil, -10000
    for _, object in ipairs(ctx.objects) do
        local useful = not object.state_known or object.available
        if useful then
            local d = geometry.distance(me.position, object.position)
            local utility = -d * 0.25
            if object.kind == "flag" then utility = utility + (object.owner ~= me.faction and 25 or object.dropped and 30 or 0)
            elseif object.kind == "site" then utility = utility + (object.owner ~= me.faction and 15 or 4)
            elseif object.kind == "pickup" and me.health < me.max_health * 0.8 then utility = utility + 20
            elseif object.kind == "supply" and me.mana < me.max_mana * 0.4 then utility = utility + 18
            elseif object.kind == "gate" and object.owner ~= me.faction and not object.breached then utility = utility + 10
            elseif object.kind == "commander" and object.owner ~= me.faction then utility = utility + 12
            elseif object.kind == "vehicle" and not object.occupied then utility = utility + 6
            else useful = false end
            if object.id == memory.object then utility = utility + 3 end
            if useful and utility > score then best, score = object, utility end
        end
    end
    if not best then return nil end
    memory.object = best.id
    local distance = geometry.distance(me.position, best.position)
    if best.state_known and best.interactable and distance <= best.use_radius then
        return {movement = "stop", use = best.id}, "Using observed " .. best.kind
    end
    return {movement = "route", destination = best.approach or best.position}, "Approaching observed " .. best.kind
end
return M
