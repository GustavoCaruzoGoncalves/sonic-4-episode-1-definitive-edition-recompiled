-- An example. Change it or delete it: a mod with only files needs no script.
-- Step by step: https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/main/docs/MAKE_A_MOD.md
-- What there is to use: https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/blob/main/docs/MOD_SDK.md

-- Sonic was just put in an act.
game.on("player", function(player)
    player.rings = math.max(player.rings, mod.options.rings)
    print("act " .. game.act .. ", rings " .. player.rings)
end)

-- Sixty times per second while he is in it, before the game moves him.
game.on("player_step", function(player)
    if mod.options.cheer and game.steps % 100 == 0 and player.on_ground then
        game.sound("Ring1")
    end
end)
