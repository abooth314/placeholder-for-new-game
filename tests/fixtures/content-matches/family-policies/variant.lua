-- A second policy for every physical family: the native clock admits a timer,
-- then the selected pack changes one counter and chooses the scored result.
return function(event, state)
    if event.kind == "start" then
        native.timer("policy_result", 2)
    elseif event.kind == "timer" and event.key == "policy_result" then
        if state.scores[0] > 0 then native.penalty(0, 1) end
        native.score(1, 1)
        native.finish(1, "variant_timer")
    end
end
