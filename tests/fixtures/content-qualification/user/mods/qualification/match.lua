return function(event, state)
    native.set("events", (state.values.events or 0) + 1)
    if event.kind == "qualification_award" then
        native.owner(0, 0)
        native.score(0, 4)
        native.timer("qualification", 30)
    elseif event.kind == "qualification_finish" then
        native.finish(0, "crossing_complete")
    end
end
