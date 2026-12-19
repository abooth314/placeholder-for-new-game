-- An independently structured policy: no targeting, fighting, healing,
-- formation, objective selection or combat-policy module dependencies.
return function(ctx, memory)
    local p = ctx.parameters
    local phase = (memory.phase or 0) + 2 * math.pi / p.period_ticks
    local goal = geometry.offset(ctx.home, math.cos(phase) * p.radius, 0, math.sin(phase) * p.radius)
    local d = geometry.delta(ctx.self.position, goal)
    return {
        command = {movement = "route", destination = goal,
            look = {yaw = math.atan(d[1], d[3]), pitch = 0}},
        memory = {phase = phase, deliveries = (memory.deliveries or 0) + 1},
        next_ticks = 3,
        reason = "Following the courier circuit"
    }
end
