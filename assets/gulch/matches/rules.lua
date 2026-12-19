-- Physical carry, own-flag-home and delivery contact are admitted by Match.
return function(event, state)
    if event.kind == "capture" then
        native.score(event.team, event.amount)
    elseif event.kind == "result" then
        local target = state.parameters.captures_to_win
        if target > 0 then
            local leader = state.scores[1] > state.scores[0] and 1 or 0
            if state.scores[leader] >= target and state.scores[leader] > state.scores[1 - leader] then
                native.finish(leader, "captures")
            end
        end
    end
end
