-- Transform only the Pie Fight award, never the running game total.
Buzz.hook.modifyReturn('BuzzPie.points', function(ctx)
    local points = ctx.results[1]
    if type(points) ~= 'number' then return end
    local player = ctx.args[1].contestant
    Buzz.log('player/'..player..'/award/'..points..'/'..(2*points))
    return {points * 2}
end)
