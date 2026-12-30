Buzz.include("scripts/intro/bumper.lua")
-- section builtinPrelude

function BuzzStartRound(mode,titleKey,solutions,themes,movie,withMedia,locale)
  Buzz.include("scripts/intro/setup.lua")
  Buzz.include("scripts/intro/quiz_tv.lua")
  Buzz.include("scripts/shared/panels.lua")
  Buzz.include("scripts/rounds/quiz.lua")
  Buzz.include("scripts/rounds/point_stealer.lua")
  Buzz.include("scripts/rounds/picture_answers.lua")
  Buzz.include("scripts/rounds/judgement.lua")
  Buzz.include("scripts/shared/players.lua")
  Buzz.include("scripts/globetrotter/world.lua")
  Buzz.include("scripts/shared/cards.lua")
  Buzz.include("scripts/rounds/travel_and_rollover.lua")
  Buzz.include("scripts/rounds/music.lua")
  Buzz.include("scripts/rounds/virus.lua")
  Buzz.include("scripts/rounds/picture_perfect.lua")
  Buzz.include("scripts/lifecycle.lua")
-- section finish
end
