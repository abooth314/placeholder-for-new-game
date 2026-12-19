local M = {}
function M.choose(ctx, memory)
    local me, best, score = ctx.self, nil, -10000
    if ctx.mode.essential_duty then return nil end
    for _, report in ipairs(ctx.reports) do
        local role = report.role
        local fit = role == "any" or
            (role == "healer" and me.capabilities.heal) or
            (role == "rogue" and me.capabilities.sneak) or
            (role == "archer" and me.weapon.style == "bow") or
            (role == "tank" and me.capabilities.shield) or
            (role == "siege" and me.capabilities.siege) or
            (role == "caster" and me.weapon.style == "focus") or
            (role == "soldier" and me.capabilities.melee)
        if fit and report.expires > ctx.tick and report.kind ~= "clear" and report.kind ~= "retract" then
            local distance = geometry.distance(me.position, report.position)
            local value = 15 - distance * 0.3 - (ctx.tick - report.tick) * 0.02
            if report.human then value = value + 4 end
            if report.id == memory.report and report.revision == memory.report_revision then value = value + 3 end
            if value > score then best, score = report, value end
        end
    end
    if not best or score < 0 then memory.report = nil; return nil end
    memory.report, memory.report_revision = best.id, best.revision
    return {movement = "route", destination = best.position}, "Responding to " .. best.kind
end
return M
