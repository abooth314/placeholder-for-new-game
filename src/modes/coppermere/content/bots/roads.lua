-- Coppermere's public road junctions and bridge mouths, in the surveyed
-- east/north chart. Each edge is travelled by ordinary supported movement.
local M = {}
local nodes, edges, next_hop = {}, {}, {}
local function node(east, north)
    nodes[#nodes + 1] = {east, north}
    edges[#nodes] = {}
    return #nodes
end
local function road(...)
    local previous
    for _, value in ipairs({...}) do
        local id = type(value) == "number" and value or node(value[1], value[2])
        if previous then
            edges[id][#edges[id] + 1] = previous
            edges[previous][#edges[previous] + 1] = id
        end
        previous = id
    end
end
local stable, forge, farm = node(-183.5,127.7), node(-41.1,-20), node(120,-157)
local mill, mine = node(-136,-116), node(139,118)
local west, east = node(-224,175), node(226,-172)
local turnout, fork, south = node(-207,128), node(-117,158), node(13,-128)
local farm_turn, mine_turn = node(109,-171), node(128,114)
local stable_turn, forge_turn, mill_turn = node(-158,170), node(-15,27), node(-167,-101)
road({-254,184}, west, {-205,174}, {-182,174}, stable_turn, fork)
road({271,-187}, {249,-182}, east, {190,-179}, {161,-179}, farm_turn)
road(west, {-216,156}, turnout, {-196,128}, stable)
road(farm_turn, {114,-159}, farm)
road(fork, {-90,153}, {-60,149}, {-28,146}, {.46,131.88}, {.85,85.72}, {-7,47},
    forge_turn, {-26,13}, {-35,-2}, forge)
road(farm_turn, {78,-163}, {49,-151}, {27,-138}, south, {11.51,-125.31},
    {1.74,-80.87}, {-7,-50}, {-21,-39}, {-31,-26}, forge)
road(turnout, {-205,118}, {-202.10,107.48}, {-197.21,77.62}, {-194,61}, {-185,41},
    {-174,27}, {-167,3}, {-177,-11}, {-189,-19}, {-194,-32}, {-193,-47},
    {-185,-65}, {-176,-82}, mill_turn, {-152,-116}, mill)
road(south, {5,-145}, {-1,-160}, {-10,-173}, {-23,-181}, {-44,-179},
    {-72,-176}, {-96,-169}, {-113,-157}, {-125,-138}, {-127,-122}, mill)
road(fork, {-72,178}, {-45,184}, {-16,185}, {13,181}, {42,172}, {69,160},
    {93,145}, {111,128}, mine_turn, mine)
road(east, {228,-153}, {220,-135}, {209,-119}, {201.44,-104.75}, {191.36,-74.26},
    {176,-37}, {160,2}, {155,48}, {152,73}, {142,96}, mine_turn)
-- Reinforcement waves start at graveyards, on separate benches above the
-- Mine and Mill. Rejoin the graded path before selecting an outgoing road.
road({-156,158}, stable_turn)
road({35,15}, {21,13}, {8,4}, {-3,16}, forge_turn)
road({196,-125}, {185,-134}, {166,-145}, {141,-152}, farm)
road({-205,-167}, {-192,-154}, {-182,-139}, {-176,-120}, mill_turn)
road({201,154}, {199,146}, {188,136}, {178,123}, {167,115}, {152,116}, mine)

local function position(i)
    local n = nodes[i]
    if not n.position then n.position = geometry.terrain_at(-n[1], n[2]) end
    return n.position
end

-- Cache a shortest-path tree per destination in the pilot's immutable-map VM.
-- Only the next road vertex and the objective identity need committed memory.
local function directions(destination)
    if next_hop[destination] then return next_hop[destination] end
    local queue, costs, hops = {destination}, {[destination] = 0}, {}
    local front = 1
    while front <= #queue do
        local i = queue[front]
        front = front + 1
        for _, j in ipairs(edges[i]) do
            local distance = costs[i] + geometry.distance(position(i), position(j))
            if not costs[j] or distance < costs[j] then
                costs[j], hops[j] = distance, i
                queue[#queue + 1] = j
            end
        end
    end
    next_hop[destination] = hops
    return hops
end

function M.toward(me, memory, site)
    local destination = site.variant
    local hops = directions(destination)
    if memory.travel_site ~= destination or not memory.vertex or
        geometry.distance(me.position, position(memory.vertex)) > 85 then
        local nearest, best = nil, math.huge
        for i = 1, #nodes do
            local d = geometry.distance(me.position, position(i))
            if d < best then nearest, best = i, d end
        end
        memory.travel_site, memory.vertex = destination, nearest
    end
    local i = memory.vertex
    -- If the exact vertex could not be approached even through native
    -- search, try the following road point from the current physical pose.
    if i == destination and memory.blocked_vertex == i then
        -- A fighter can end up on the back of a flag's retaining slope.
        -- Rejoin the nearest approach two landmarks out before trying that
        -- flag again. The final vertex has no onward hop of its own.
        local best, approach = math.huge, i
        for _, adjacent in ipairs(edges[i]) do
            for _, candidate in ipairs(edges[adjacent]) do
                if hops[candidate] == adjacent then
                    local d = geometry.distance(me.position, position(candidate))
                    if d < best then best, approach = d, candidate end
                end
            end
        end
        i, memory.vertex = approach, approach
    elseif hops[i] and (memory.blocked_vertex == i or geometry.distance(me.position, position(i)) < 3.8) then
        i = hops[i]
        memory.vertex = i
    end
    memory.blocked_vertex = nil
    return i == destination and site.position or position(i)
end
return M
