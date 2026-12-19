-- Native cart motion, ownership, arrival and replacement are already settled.
-- Stage both teams' awards together so coincident target arrivals remain a draw.
return function(event, state)
    if event.kind ~= "score" then return end
    local cap = state.parameters.cap
    local a = math.min(cap, state.scores[0] + state.observed.award_0)
    local b = math.min(cap, state.scores[1] + state.observed.award_1)
    native.score(0, state.observed.award_0)
    native.score(1, state.observed.award_1)
    if a >= cap or b >= cap then
        native.finish(a == b and -1 or (a > b and 0 or 1), "ore")
    end
end
