-- Site legality, officer death, tower removal and wards remain native.
return function(event, state)
    if event.kind == "penalty" and state.observed["unlimited_" .. event.team] ~= 1 then
        native.penalty(event.team, event.amount)
    elseif event.kind == "income" and state.observed["unlimited_" .. event.team] ~= 1 then
        native.score(event.team, event.amount)
    elseif event.kind == "result" then
        local a, b = state.observed.general_alive_0, state.observed.general_alive_1
        if a == 0 or b == 0 then
            native.finish(a == b and -1 or (a == 1 and 0 or 1), "general")
        else
            local zero_a = state.observed.unlimited_0 ~= 1 and state.scores[0] == 0
            local zero_b = state.observed.unlimited_1 ~= 1 and state.scores[1] == 0
            if zero_a or zero_b then
                native.finish(zero_a == zero_b and -1 or (zero_a and 1 or 0), "reinforcements")
            end
        end
    end
end
