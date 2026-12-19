return function()
    native.combat_policy("core:swordsman", {
        "route", "primary", "guard", "thrust", "close", "left", "right", "backstep", "jump", "sprint", "wait", "rotate",
        "aim_left", "aim_right", "aim_up", "aim_down", "fine_left", "fine_right", "fine_up", "fine_down"
    })
    native.combat_policy("core:archer", {
        "route", "primary", "release", "close", "left", "right", "backstep", "jump", "sprint", "wait", "rotate",
        "aim_left", "aim_right", "aim_up", "aim_down", "fine_left", "fine_right", "fine_up", "fine_down"
    })
    native.combat_policy("core:cleric", {
        "route", "primary", "ward", "close", "left", "right", "backstep", "jump", "sprint", "wait", "rotate",
        "aim_left", "aim_right", "aim_up", "aim_down", "fine_left", "fine_right", "fine_up", "fine_down"
    })
    native.combat_policy("core:arcanist", {
        "route", "primary", "quick", "release", "rune", "close", "left", "right", "backstep", "jump", "sprint", "wait",
        "rotate", "aim_left", "aim_right", "aim_up", "aim_down", "fine_left", "fine_right", "fine_up", "fine_down"
    })
    native.combat_policy("core:catapult", {
        "route", "primary", "release", "close", "left", "right", "backstep", "wait", "rotate",
        "aim_left", "aim_right", "aim_up", "aim_down", "fine_left", "fine_right", "fine_up", "fine_down"
    })
    native.combat_policy("core:oathkeeper", {
        "route", "primary", "secondary", "close", "left", "right", "backstep", "jump", "sprint", "wait", "rotate",
        "aim_left", "aim_right", "aim_up", "aim_down", "fine_left", "fine_right", "fine_up", "fine_down"
    })
    native.combat_policy("core:infiltrator", {
        "route", "primary", "sneak", "vanish", "close", "left", "right", "backstep", "jump", "sprint", "wait", "rotate",
        "aim_left", "aim_right", "aim_up", "aim_down", "fine_left", "fine_right", "fine_up", "fine_down"
    })
end
