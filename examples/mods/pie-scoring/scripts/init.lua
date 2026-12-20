-- Pie Fight uses the Over the Edge awards (BuzzQWMods 8-Player Rounds 0.16).
local piePoints = {
    [2] = {1000, 0},
    [3] = {1000, 500, 0},
    [4] = {1000, 500, 250, 0},
    [5] = {1000, 750, 500, 250, 0},
    [6] = {1000, 800, 600, 400, 200, 0},
    [7] = {1000, 830, 660, 490, 330, 160, 0},
    [8] = {1000, 840, 720, 580, 440, 300, 160, 0},
}
BuzzPie = {}
function BuzzPie.points(context)
    local row = piePoints[context.players]
    if row then return row[context.place] end
end
return function(context)
    return BuzzPie.points(context)
end
