local M = {}
function M.look(ctx, target)
    local me = ctx.self
    local origin = geometry.offset(me.position, 0, 1.2, 0)
    local at = geometry.offset(target.position, 0, target.sneaking and 0.85 or 1.1, 0)
    if me.attack.mode == "projectile" and me.weapon.projectile_speed > 0 then
        -- Intercept policy lives here too. Native math supplies metric points,
        -- not a selected target, prediction horizon or firing recommendation.
        local flight = target.distance / me.weapon.projectile_speed
        local velocity = target.velocity
        local delta = geometry.delta(me.position, target.position)
        at = geometry.offset(me.position, delta[1] + velocity[1] * flight,
            delta[2] + 1.1 + velocity[2] * flight, delta[3] + velocity[3] * flight)
        if me.weapon.style == "bow" then
            at = geometry.offset(at, 0, 0.5 * me.weapon.gravity * flight * flight, 0)
        end
    end
    local d = geometry.delta(origin, at)
    return {yaw = math.atan(d[1], d[3]), pitch = math.atan(d[2], math.sqrt(d[1] * d[1] + d[3] * d[3]))}
end
function M.requests(ctx, target, command)
    local me = ctx.self
    if not target then return end
    command.focus, command.look = target.ref, M.look(ctx, target)
    local useful = target.relation == -1 or
        (me.attack.mode == "heal" and target.health < target.max_health)
    if useful and target.distance <= me.attack.range and target.distance >= me.attack.minimum_range then
        command.primary = me.cooldown <= 0.04 and not me.disabled
        if me.weapon.phase == "idle" and me.weapon.style == "focus" and target.distance <= me.attack.range * 0.63 then
            command.release = true -- A same-frame press/release is an ordinary quick tap.
        end
        if me.weapon.phase == "draw" or me.weapon.phase == "load" or me.weapon.phase == "charge" then
            command.release = me.weapon.elapsed >= math.max(me.weapon.minimum_charge, me.weapon.draw_seconds - 0.035)
        end
    end
    if me.capabilities.shield then
        command.guard = target.relation == -1 and target.distance < 4 and target.weapon.phase == "blade"
        if me.capabilities.aegis and target.relation == -1 and target.distance < (ctx.parameters.cover_range or 18) then
            command.guard = true
        end
        for _, projectile in ipairs(ctx.projectiles) do
            if projectile.hostile then
                local now = geometry.distance(me.position, projectile.position)
                local before = geometry.distance(me.position, projectile.previous)
                local delta = geometry.delta(me.position, projectile.position)
                local forward = math.sin(me.yaw) * delta[1] + math.cos(me.yaw) * delta[3]
                if now < 10 and now < before and forward > now * 0.5 then command.guard = true end
            end
        end
        if command.guard then command.primary = false end
    end
end
function M.secondary(ctx, target, patient, command, memory)
    local me, p = ctx.self, ctx.parameters
    if me.secondary_cooldown > 0 or me.disabled then return end
    if command.guard then return end
    if me.capabilities.sneak then
        return -- Concealment, openers and intentional reveals belong to the stealth policy.
    elseif me.capabilities.judgment and target and target.relation == -1 and target.distance <= p.secondary_range and target.distance > me.attack.range then
        command.secondary, command.secondary_target = true, target.ref
    elseif me.capabilities.rune and target and target.relation == -1 and target.distance < 14 and
        #me.fields == 0 and me.mana >= 24 and ctx.tick - (memory.field_attempt or -100) > 45 then
        local origin = geometry.offset(me.position, 0, 1.4, 0)
        local site = geometry.step(target.position, me.position, math.min(4.5, target.distance * 0.65))
        site = geometry.support(site, me.position, 0.1) or site
        local delta = geometry.delta(origin, site)
        command.look = {yaw = math.atan(delta[1], delta[3]),
            pitch = math.atan(delta[2], math.sqrt(delta[1] * delta[1] + delta[3] * delta[3]))}
        command.secondary, command.secondary_target, command.primary = true, nil, false
        memory.field_attempt = ctx.tick
    elseif me.capabilities.heal and me.mana > 10 and ctx.tick - (memory.ward_attempt or -100) >= 8 then
        local recipient = patient and patient.ward_health <= 0 and patient.distance < 8 and patient or nil
        if not recipient then
            -- Visible windups are enough to protect an uninjured ally. The
            -- script chooses the recipient; native code checks cast admission.
            for i, ally in ipairs(ctx.contacts) do
                if i > 32 then break end
                if ally.relation == 1 and not ally.mechanical and ally.distance < 8 and ally.ward_health <= 0 then
                    for j, foe in ipairs(ctx.contacts) do
                        if j > 32 then break end
                        if foe.relation == -1 and foe.weapon.phase ~= "idle" and foe.weapon.phase ~= "recover" and
                            geometry.distance(ally.position, foe.position) <= foe.attack.range + 1 then recipient = ally; break end
                    end
                end
                if recipient then break end
            end
        end
        if recipient then
            command.secondary, command.secondary_target, command.primary = true, recipient.ref, false
            command.look = M.look(ctx, recipient)
            memory.ward_attempt = ctx.tick
        end
    end
end
return M
