-- Loaded once after _G in xrGame. A project providing a dispatcher owns
-- all its event routes. Never chain another bus into an existing one.
local globals = _G
for _, key in ipairs({"RegisterScriptCallback","UnregisterScriptCallback","SendScriptCallback"}) do
    if rawget(globals,key) ~= nil then return end
end
local lists = {}
local watchSurge, surgeActive
local function register(name, target)
    local kind = type(target)
    if type(name) ~= "string" or name == "" or
       (kind ~= "function" and kind ~= "table" and kind ~= "userdata") then return false end
    local list = lists[name]
    if not list then
        list = {members = {}}
        lists[name] = list
    end
    if list.members[target] then return false end
    local entry = {target = target}
    list[#list+1] = entry
    list.members[target] = entry
    if name == "actor_on_interaction" and #list == 1 then register("actor_on_update",watchSurge) end
    return true
end
local function unregister(name, target)
    local list = lists[name]
    local entry = list and list.members[target]
    if not entry then return false end
    list.members[target] = nil
    entry.target = nil
    -- A running dispatch holds the old array. Invalidate pending entries
    -- immediately, but leave its indices stable even for nested dispatch.
    local nextList = {members = list.members}
    for i=1,#list do
        if list[i].target then nextList[#nextList+1] = list[i] end
    end
    lists[name] = #nextList>0 and nextList or nil
    if name == "actor_on_interaction" and #nextList == 0 then
        unregister("actor_on_update",watchSurge)
        surgeActive = false
    end
    return true
end
local function notify(name,...)
    local list = lists[name]
    if not list then return end
    for i=1,#list do
        local target = list[i].target
        if type(target) == "function" then
            target(...)
        elseif target then
            local method = target[name]
            if method then method(target,...) end
        end
    end
end
-- AXR's bind_stalker already drives surge_manager. Observe its public state
-- only while a project subscribes, after the binder has updated the world.
watchSurge = function()
    local manager = rawget(globals,"surge_manager")
    if not manager or not manager.is_started then return end
    local previous = surgeActive
    surgeActive = not not manager.is_started()
    if previous and not surgeActive then notify("actor_on_interaction","anomalies",nil,"emission_end") end
end
globals.RegisterScriptCallback = register
globals.UnregisterScriptCallback = unregister
globals.SendScriptCallback = notify
-- ScriptVars stores all key types in a single string-keyed map. Reject
-- ambiguous keys, cycles and non-data values before changing the old entry.
local function validate(value, ancestors, depth, pathLength)
    local kind = type(value)
    if kind == "boolean" then return end
    if kind == "number" then
        assert(math.abs(value) < math.huge, "non-finite save value")
        return
    end
    if kind == "string" then
        assert(not value:find("\0",1,true), "embedded NUL in save string")
        return
    end
    assert(kind == "table" and getmetatable(value) == nil, "expected plain save data")
    assert(depth <= 8 and not ancestors[value], "nested or cyclic save state")
    ancestors[value] = true
    local keys = {}
    for key, child in pairs(value) do
        local k = type(key)
        assert(k == "boolean" or k == "string" or (k == "number" and
            key >= -2147483648 and key <= 2147483647 and key % 1 == 0), "invalid save key")
        local text = k == "number" and string.format("%d",key) or tostring(key)
        local length = pathLength + #text + 1
        assert(length < 1000 and not text:find("\0",1,true) and not keys[text], "ambiguous save key")
        keys[text] = true
        validate(child,ancestors,depth+1,length)
    end
    ancestors[value] = nil
end
local stateKey = "gamma_events_v1"
local function native(name, veto, ...)
    if rawget(globals,"SendScriptCallback") ~= notify or not lists[name] then return true end
    if name == "save_state" or name == "load_state" then
        local vars = get_stored_vars()
        local stored = vars[stateKey]
        local data = stored and stored(true) or {}
        notify(name,data)
        if name == "save_state" then
            validate(data,{},1,#stateKey)
            vars[stateKey] = data
        end
        return true
    end
    if name == "actor_on_hud_animation_play" then
        local original, item, owner = ...
        local motion = {anm_name = original}
        notify(name,motion,item,owner)
        return motion.anm_name
    end
    if not veto then notify(name,...) return true end
    local flags = {ret_value = true}
    local count = select("#",...)
    if count == 0 then notify(name,flags)
    else
        local args = {...}
        args[count+1] = flags
        notify(name,unpack(args,1,count+1))
    end
    return flags.ret_value ~= false
end
return {send = native, subscriptions = lists}
