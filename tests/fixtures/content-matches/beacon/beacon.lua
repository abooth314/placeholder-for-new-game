return function(event, state)
    if event.kind == "start" then
        native.timer("signal_end", 240)
    elseif event.kind == "captured" then
        native.set("captures", (state.values.captures or 0) + 1)
        native.score(event.team, 2)
    elseif event.kind == "timer" and event.key == "signal_end" then
        local winner = -1
        if state.scores[0] > state.scores[1] then winner = 0 end
        if state.scores[1] > state.scores[0] then winner = 1 end
        native.finish(winner, "signal_complete")
    end
end
