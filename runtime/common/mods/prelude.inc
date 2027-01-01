R"LUA(
-- prelude.inc -- what a script of a mod sees. docs/MOD_SDK.md is the reference.
local native, run = ...
local setmetatable, pcall, type, tostring, ipairs, pairs, next = setmetatable, pcall, type, tostring, ipairs, pairs, next
local insert, remove, floor, format = table.insert, table.remove, math.floor, string.format
local MOST_ERRORS = 5

local current                       -- the mod whose code is running
local function owner() return current or { id = "*" } end
local function fail(mod, what, err)
    mod.errors = (mod.errors or 0) + 1
    native.log(mod.id, format("error in %s: %s", what, tostring(err)))
end
-- Runs code of a mod. False when it failed.
local function guarded(mod, what, fn, ...)
    local before = current
    current = mod
    local ok, a, b = pcall(fn, ...)
    current = before
    if not ok then fail(mod, what, a) end
    return ok, a, b
end

-- memory --------------------------------------------------------------------
local mem = {}
local function view(get, set) return setmetatable({}, { __index = function(_, a) return get(a) end, __newindex = function(_, a, v) set(a, v) end }) end
mem.u8, mem.s8 = view(native.r8, native.w8), view(native.s8, native.w8)
mem.u16, mem.s16 = view(native.r16, native.w16), view(native.s16, native.w16)
mem.u32, mem.s32 = view(native.r32, native.w32), view(native.s32, native.w32)
mem.u64, mem.f32 = view(native.r64, native.w64), view(native.rf, native.wf)
mem.bytes, mem.write = native.bytes, native.write
function mem.string(a)
    local t = {}
    for i = 0, 1023 do
        local c = native.r8(a + i)
        if c == 0 then break end
        t[#t + 1] = string.char(c)
    end
    return table.concat(t)
end
-- Room in the game's memory, for a size or for the bytes of a text.
function mem.alloc(what)
    if type(what) == "string" then
        local a = native.alloc(#what + 1)
        native.write(a, what .. "\0")
        return a
    end
    return native.alloc(what)
end
local function unhex(s) return (s:gsub("%s", ""):gsub("%x%x", function(h) return string.char(tonumber(h, 16)) end)) end
-- patch(address, new) or patch(address, old, new), in hexadecimal. With `old`, only where it is found.
function mem.patch(a, old, new)
    if new == nil then old, new = nil, old end
    new = unhex(new)
    if old then
        old = unhex(old)
        if native.bytes(a, #old) ~= old then
            if native.bytes(a, #new) == new then return true end
            error(format("0x%X does not hold what the patch expects", a), 2)
        end
    end
    if a >= 0x10000 and a < 0x24B0D8 then error(format("0x%X is code: it was translated, so changing it does nothing. Hook the function instead", a), 2) end
    native.write(a, new)
    return true
end
-- An object with named fields: struct(address, { name = {offset, "u32"} or {offset, "fixed"} ... })
local kinds = {
    u8 = { native.r8, native.w8 }, s8 = { native.s8, native.w8 }, u16 = { native.r16, native.w16 }, s16 = { native.s16, native.w16 },
    u32 = { native.r32, native.w32 }, s32 = { native.s32, native.w32 }, f32 = { native.rf, native.wf },
    -- The game counts in 1/4096: pixels, pixels per step, steps.
    fixed = { function(a) return native.s32(a) / 4096 end, function(a, v) native.w32(a, floor(v * 4096 + 0.5)) end },
    angle = { function(a) return native.s16(a) * 360 / 65536 end, function(a, v) native.w16(a, floor(v * 65536 / 360 + 0.5)) end },
}
local function structure(fields, methods)
    for name, f in pairs(fields) do
        if not kinds[f[2]] then error("no kind " .. tostring(f[2]) .. " (" .. name .. ")", 3) end
    end
    local meta = {
        __index = function(o, k)
            local f = fields[k]
            if f then return kinds[f[2]][1](rawget(o, "address") + f[1]) end
            return methods and methods[k]
        end,
        __newindex = function(o, k, v)
            local f = fields[k]
            if not f then error("no field " .. tostring(k), 2) end
            kinds[f[2]][2](rawget(o, "address") + f[1], v)
        end,
        __eq = function(a, b) return a.address == b.address end,
    }
    return function(a) return setmetatable({ address = a }, meta) end
end
function mem.struct(fields, methods) return structure(fields, methods) end

-- hooks -----------------------------------------------------------------------
local hooks = {}                    -- by address: { {mod, fn}, ... }, the last one runs first
local call_meta = {
    __index = function(c, k)
        if rawget(c, "over") then error("this call has ended", 2) end
        if type(k) == "number" then return native.reg(k + 2) end
        if k == "result" then return native.reg(3) end
    end,
    __newindex = function(c, k, v)
        if rawget(c, "over") then error("this call has ended", 2) end
        if type(k) == "number" then native.reg(k + 2, v) elseif k == "result" then native.reg(3, v)
        else rawset(c, k, v) end
    end,
}
local float_meta = { __index = function(_, i) return native.freg(i) end, __newindex = function(_, i, v) native.freg(i, v) end }
local floats = setmetatable({}, float_meta)

local function dispatch(address, has_original)
    local list = hooks[address]
    local n = list and #list or 0
    local function level(i)
        local h = list and list[i]
        if not h then
            if has_original then return native.original() end
            return 0
        end
        if (h.mod.errors or 0) >= MOST_ERRORS then return level(i - 1) end
        local passed = false
        local c = setmetatable({ f = floats }, call_meta)
        rawset(c, "original", function() passed = true return level(i - 1) end)
        local ok = guarded(h.mod, h.what, h.fn, c)
        rawset(c, "over", true)
        if not ok then
            if h.mod.errors >= MOST_ERRORS then native.log(h.mod.id, "too many errors: its hooks are off") end
            if not passed then level(i - 1) end
        end
        return native.reg(3)
    end
    level(n)
end
local function hook(where, fn, what)
    if type(fn) ~= "function" then error("a function is needed", 3) end
    local address, direct = native.hook(where)
    hooks[address] = hooks[address] or {}
    insert(hooks[address], { mod = owner(), fn = fn, what = what or format("the hook of %s", type(where) == "number" and format("0x%X", where) or where) })
    return address
end

-- the game ---------------------------------------------------------------------
local game = { version = 1 }
game.call = native.call
game.seconds = native.seconds
function game.hook(where, fn) return hook(where, fn) end
function game.before(where, fn) return hook(where, function(c) if fn(c) ~= false then c.original() end end) end
function game.after(where, fn) return hook(where, function(c) c.original() fn(c) end) end
-- A function of the script that the game can call: goes where a pointer to a function goes.
function game.callback(fn)
    local descriptor, code = native.callback()
    hooks[code] = { { mod = owner(), fn = function(c) local r = fn(c) if r ~= nil then c.result = r end end, what = "a callback" } }
    return descriptor
end

local STATE, PLAYER_SIZE = 0x003C5684, 0x18B4
local FLAG_SUPER, FLAG_DEAD = 0x4000, 0x400
local player_methods = {}
function player_methods:set_sequence(n) native.call(0x0009ADDC, self.address, n) end
function player_methods:set_action(n) native.call(0x0008C704, self.address, n) end
local make_player = structure({
    x = { 0x68, "fixed" }, y = { 0x6C, "fixed" }, angle = { 0x58, "angle" },
    speed_x = { 0xB0, "fixed" }, speed_y = { 0xB4, "fixed" }, ground_speed = { 0xE0, "fixed" },
    move_flags = { 0x38, "u32" }, display_flags = { 0x3C, "u32" }, hit_flags = { 0x15F8, "u32" },
    character = { 0x1660, "u8" }, number = { 0x1661, "u8" }, action = { 0x1664, "u32" }, sequence = { 0x166C, "u32" },
    flags = { 0x1678, "u32" }, rings = { 0x176A, "s16" }, blink = { 0x1774, "fixed" }, invincible = { 0x1778, "fixed" },
    input_lock = { 0x1788, "fixed" }, target = { 0x17C0, "u32" }, held = { 0x18AE, "u16" }, pushed = { 0x18B0, "u16" },
    jump_height_cap = { 0xF0, "fixed" },
}, setmetatable(player_methods, { __index = function(_, k) return nil end }))
local player_meta = getmetatable(make_player(0))
local plain_index = player_meta.__index
player_meta.__index = function(o, k)
    if k == "on_ground" then return plain_index(o, "move_flags") & 1 ~= 0 end
    if k == "facing_left" then return plain_index(o, "display_flags") & 1 ~= 0 end
    if k == "super" then return plain_index(o, "flags") & FLAG_SUPER ~= 0 end
    if k == "dead" then return plain_index(o, "flags") & FLAG_DEAD ~= 0 end
    return plain_index(o, k)
end
local player_at
setmetatable(game, {
    __index = function(_, k)
        if k == "act" then return native.r16(STATE + 0x18) end
        if k == "player" then return player_at and make_player(player_at) end
        if k == "steps" then return game.count end
    end,
    __newindex = function(t, k, v)
        if k == "act" then native.w16(STATE + 0x18, v) else rawset(t, k, v) end
    end,
})
game.count = 0

local make_object = structure({
    next = { 0x4, "u32" }, kind = { 0x18, "u16" }, status = { 0x34, "u32" }, move_flags = { 0x38, "u32" }, display_flags = { 0x3C, "u32" },
    x = { 0x68, "fixed" }, y = { 0x6C, "fixed" }, speed_x = { 0xB0, "fixed" }, speed_y = { 0xB4, "fixed" },
    main = { 0x11C, "u32" }, step = { 0x120, "u32" }, draw = { 0x124, "u32" }, parent = { 0x154, "u32" }, placed = { 0x2BC, "u32" },
}, setmetatable({}, { __index = function() end }))
-- for object in game.objects(kind) do: 1 player, 2 enemy, 3 gimmick...; without kind, all.
function game.objects(kind)
    local at = 0
    return function()
        at = native.call(0x000DAC2C, at, 0xFFFF)
        while at ~= 0 and kind and native.r16(at + 0x18) ~= kind do at = native.call(0x000DAC2C, at, 0xFFFF) end
        if at ~= 0 then return make_object(at) end
    end
end
function game.object(a) return make_object(a) end

local names = {}
function game.sound(name)
    names[name] = names[name] or mem.alloc(name)
    native.call(0x000CBB98, names[name], 0)
end

-- events ------------------------------------------------------------------------
local events = { start = {}, step = {}, act = {}, player = {}, player_step = {}, player_after = {}, hit = {} }
local function fire(name, ...)
    local result
    for _, h in ipairs(events[name]) do
        if (h.mod.errors or 0) < MOST_ERRORS then
            local ok, r = guarded(h.mod, "the event " .. name, h.fn, ...)
            if ok and r == false then result = false end
            if not ok and h.mod.errors >= MOST_ERRORS then native.log(h.mod.id, "too many errors: its events are off") end
        end
    end
    return result
end
local installed = {}
local core = { id = "sdk" }
local function install(name, where, fn)
    if installed[name] then return end
    installed[name] = true
    local before = current
    current = core
    -- Under the hooks of mods: those can still replace the function.
    local address = native.hook(where)
    hooks[address] = hooks[address] or {}
    insert(hooks[address], 1, { mod = core, fn = fn, what = "the event " .. name })
    current = before
end
local timers = {}
local pad = { held = 0, pushed = 0 }
local press, block, press_for = 0, 0, {}
local function every_step(c)
    game.count = game.count + 1
    local seen = native.pad()
    pad.pushed = seen & ~pad.held
    pad.held = seen
    press, block = 0, 0
    for i = #press_for, 1, -1 do
        local p = press_for[i]
        press = press | p[1]
        p[2] = p[2] - 1
        if p[2] <= 0 then remove(press_for, i) end
    end
    fire("step")
    for i = #timers, 1, -1 do
        local t = timers[i]
        if game.count >= t.at then
            local ok, r = guarded(t.mod, "a timer", t.fn)
            if t.every and ok and r ~= false then t.at = game.count + t.every else remove(timers, i) end
        end
    end
    native.pad(press, block)
    c.original()
end
local function first_player(c) return native.r8(c[1] + 0x1661) == 0 end
local needs = {
    act = function() end,
    player = function() end,
    player_step = function()
        install("player_step", "player_step", function(c)
            local first, p = first_player(c), c[1]
            if first then player_at = p end
            if not first or fire("player_step", make_player(p)) ~= false then c.original() end
            if first then fire("player_after", make_player(p)) end
        end)
    end,
    hit = function()
        install("hit", "player_hit", function(c)
            local p, o = native.r32(c[1] + 0x1C), native.r32(c[2] + 0x1C)
            if fire("hit", make_player(p), o ~= 0 and make_object(o) or nil) ~= false then c.original() end
        end)
    end,
}
needs.player_after = needs.player_step
function game.on(name, fn)
    if not events[name] then error("no event " .. tostring(name), 2) end
    if type(fn) ~= "function" then error("a function is needed", 2) end
    if needs[name] then needs[name]() end
    insert(events[name], { mod = owner(), fn = fn })
end
function game.wait(steps, fn) insert(timers, { mod = owner(), at = game.count + steps, fn = fn }) end
function game.every(steps, fn) insert(timers, { mod = owner(), at = game.count + steps, every = steps, fn = fn }) end

-- the pad --------------------------------------------------------------------------
for name, bit in pairs { select = 0x1, l3 = 0x2, r3 = 0x4, start = 0x8, up = 0x10, right = 0x20, down = 0x40, left = 0x80, l2 = 0x100,
    r2 = 0x200, l1 = 0x400, r1 = 0x800, triangle = 0x1000, circle = 0x2000, cross = 0x4000, square = 0x8000 } do pad[name] = bit end
function pad.is_held(b) return pad.held & b ~= 0 end
function pad.is_pushed(b) return pad.pushed & b ~= 0 end
function pad.press(b, steps)
    press = press | b
    if steps and steps > 1 then insert(press_for, { b, steps - 1 }) end
    native.pad(press, block)
end
function pad.block(b) block = block | b native.pad(press, block) end

-- saving --------------------------------------------------------------------------------
local function literal(v, depth)
    local t = type(v)
    if t == "number" or t == "boolean" then return t == "number" and format("%q", v) or tostring(v) end
    if t == "string" then return format("%q", v) end
    if t ~= "table" or depth > 20 then error("only tables, numbers, texts and booleans can be saved", 0) end
    local out = {}
    for k, x in pairs(v) do out[#out + 1] = "[" .. literal(k, depth + 1) .. "]=" .. literal(x, depth + 1) end
    return "{" .. table.concat(out, ",") .. "}"
end

-- the mods ------------------------------------------------------------------------------------
local shared = {}                   -- what mods give each other: mods[id]
local public = { mem = mem, game = game, pad = pad, mods = shared }
for _, n in ipairs { "assert", "error", "getmetatable", "ipairs", "next", "pairs", "pcall", "rawequal", "rawget", "rawlen", "rawset", "select",
    "setmetatable", "tonumber", "tostring", "type", "xpcall", "coroutine", "math", "string", "table", "utf8", "_VERSION" } do public[n] = _G[n] end
getmetatable("").__metatable = false

local function inside(name)
    if type(name) ~= "string" or name:find("..", 1, true) or name:find("[:\\]") or name:sub(1, 1) == "/" then error("a path inside the mod is needed", 3) end
    return name
end
local function begin(m)
    local mod = { id = m.id, name = m.name, version = m.version, options = m.options or {}, errors = 0 }
    local env
    function mod.read(name) return native.file_load(m.dir .. "/" .. inside(name)) end
    function mod.save(t) return native.file_save(m.data, "return " .. literal(t, 0)) end
    function mod.load()
        local text = native.file_load(m.data)
        local f = text and load(text, "=saved", "t", {})
        local ok, t = pcall(f or error)
        return ok and t or nil
    end
    local function say(...)
        local t = table.pack(...)
        for i = 1, t.n do t[i] = tostring(t[i]) end
        native.log(m.id, table.concat(t, " ", 1, t.n))
    end
    mod.log = say
    -- Mods name the addresses of the European program. Another edition has nearly all of the same
    -- at other places, so the addresses in the text change before it runs; numbers read from the
    -- game's memory are already right.
    local function place(a)
        if not native.place or a < 0x10200 or a >= 0x467000 then return a end
        return native.place(a) or error(format("0x%X of the European edition is not in this one", a), 0)
    end
    local function moved(text, name)
        if not native.place then return text end
        local function one(before, digits, after, sure)
            local a = tonumber(digits, 16)
            if a < 0x10200 or a >= 0x467000 then return end
            -- 0x00100000 is a flag, not a place.
            if not sure and a & 0xFFFF == 0 then return end
            local to = native.place(a)
            if not to then say(name .. ": 0x" .. digits .. " of the European edition is not in this one") return end
            return before .. format("0x%08X", to) .. after
        end
        text = text:gsub("(%f[%w_])0[xX](00%x%x%x%x%x%x)(%f[^%w_])", function(b, d, e) return one(b, d, e) end)
        -- Shorter ones can be any number, except where only an address makes sense.
        text = text:gsub("(mem%.%l%d+%s*%[%s*)0[xX](%x%x%x%x%x%x?)(%f[^%w_])", function(b, d, e) return one(b, d, e, true) end)
        return (text:gsub("([%.:]%l+%s*%(%s*)0[xX](%x%x%x%x%x%x?)(%f[^%w_])", function(before, digits, after)
            local f = before:match("%l+")
            if f == "hook" or f == "before" or f == "after" or f == "call" or f == "patch" or f == "bytes" or f == "write" or f == "string" then
                return one(before, digits, after, true)
            end
        end))
    end
    local loaded = {}
    local function chunk(name)
        local text = mod.read(name)
        if not text then error("no file " .. name, 0) end
        local f, err = load(moved(text, name), "@" .. m.id .. "/" .. name, "t", env)
        if not f then error(err, 0) end
        return f
    end
    local own = setmetatable({}, { __index = public })     -- a mod that changes a library changes its own
    for _, n in ipairs { "coroutine", "math", "string", "table", "utf8" } do
        own[n] = {}
        for k, v in pairs(public[n]) do own[n][k] = v end
    end
    env = setmetatable({ mod = mod, print = say, require = function(name)
        local file = inside(name):gsub("%.", "/") .. ".lua"
        if loaded[file] == nil then loaded[file] = true local r = chunk(file)() if r ~= nil then loaded[file] = r end end
        return loaded[file]
    end, load = function(text, name, _, e) return load(text, name, "t", e or env) end }, { __index = own })
    env._G = env
    for _, p in ipairs(m.patches or {}) do
        guarded(mod, "a patch", function(a, old, new)
            return mem.patch(place(a), old, new)
        end, p[1], p[2], p[3])
    end
    if m.code then
        local f, err = load(moved(m.code, "sdk.ini"), "=" .. m.id, "t", env)
        if f then guarded(mod, "the script", f) else fail(mod, "the script", err) end
    end
    if m.script then
        local ok, r = guarded(mod, "the script", function() return chunk(m.script)() end)
        if ok and r ~= nil then shared[m.id] = r end
    end
    if mod.errors == 0 then native.log(m.id, "ready") end
    return mod
end

install("step", "step", every_step)
install("act", "act_load", function(c)
    player_at = nil
    fire("act", game.act)
    c.original()
end)
install("player", "player_created", function(c)
    local first, p = first_player(c), c[1]
    if first then player_at = p end
    c.original()
    if first then fire("player", make_player(p)) end
end)
for _, m in ipairs(run.mods) do begin(m) end
fire("start")
return dispatch
)LUA"
