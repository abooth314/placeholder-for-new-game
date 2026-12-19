-- Operations are staged. This callable cannot mutate simulation state.
return function(context, actions)
    actions.action(1)
end
