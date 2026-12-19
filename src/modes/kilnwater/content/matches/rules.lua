-- Native attribution and participation membership precede this score policy.
return function(event, state)
    if event.kind == "kill" then
        native.score(event.team, event.amount)
    elseif event.kind == "result" then
        if event.key == "clock" then
            local a, b = state.scores[0], state.scores[1]
            native.finish(a == b and -1 or (a > b and 0 or 1), "clock")
        elseif event.team >= 0 and state.scores[event.team] >= state.parameters.target then
            native.finish(event.team, "cap")
        end
    end
end
