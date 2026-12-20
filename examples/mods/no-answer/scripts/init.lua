-- Adapted from eftsev's No Answer = Wrong Answer.
return function(context)
    Buzz.log('timeout/lives/'..context.lives)
    return context.lives > 1
end
