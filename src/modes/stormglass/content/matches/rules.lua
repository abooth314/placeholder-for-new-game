-- Awards follow committed court population and supported flag delivery.
return function(event, state)
    if event.kind == "award" then
        native.score(event.team, event.amount)
    elseif event.kind == "result" then
        local a, b = state.scores[0], state.scores[1]
        if a >= state.parameters.target or b >= state.parameters.target then
            native.finish(a == b and -1 or (a > b and 0 or 1), "resources")
        end
    end
end
