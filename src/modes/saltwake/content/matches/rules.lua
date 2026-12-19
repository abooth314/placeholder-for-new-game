-- Native keep access and commander/death/gate observations govern admission.
return function(event, state)
    if event.kind == "penalty" then
        native.penalty(event.team, event.amount)
    elseif event.kind == "income" then
        native.score(event.team, event.amount)
    elseif event.kind == "result" then
        local a, b = state.observed.commander_dead_0, state.observed.commander_dead_1
        if a == 1 or b == 1 then
            native.finish(a == b and -1 or (a == 1 and 1 or 0), "commander")
        elseif state.scores[0] == 0 or state.scores[1] == 0 then
            local x, y = state.scores[0], state.scores[1]
            native.finish(x == y and -1 or (x == 0 and 1 or 0), "reinforcements")
        end
    end
end
