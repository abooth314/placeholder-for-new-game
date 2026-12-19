local tactical = require("core:bot-tactical")

-- Keep the ordinary, replaceable tactics; quiet activity can wait between
-- observations. Continuous movement is held by the native policy runtime.
return function(ctx, memory)
    local result = tactical(ctx, memory)
    local me, command = ctx.self, result.command or {}
    if not ctx.match or not ctx.match.active or me.disabled then return result end
    local urgent = me.in_combat or me.mount_casting or ctx.match.carrying or command.jump or command.use or
        command.primary or command.release or command.secondary or command.guard or
        command.mount or command.dismount or command.abilities ~= nil or command.focus ~= nil
    if not urgent then
        for _, contact in ipairs(ctx.contacts or {}) do
            if contact.relation == -1 then urgent = true; break end
        end
    end
    if not urgent then
        for _, object in ipairs(ctx.objects or {}) do
            if object.occupied and object.parent == tostring(me.ref) then urgent = true; break end
        end
    end
    if not urgent and result.next_ticks == 1 then
        result.next_ticks = ctx.parameters.travel_decision_ticks or 4
    end
    return result
end
