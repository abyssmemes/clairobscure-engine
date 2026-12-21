-- Loaded once after _G in xrGame. A project providing a dispatcher owns
-- all its event routes. Never chain another bus into an existing one.
local globals = _G
for _, key in ipairs({"RegisterScriptCallback","UnregisterScriptCallback","SendScriptCallback"}) do
    if rawget(globals,key) ~= nil then return end
end
local lists = {}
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
globals.RegisterScriptCallback = register
globals.UnregisterScriptCallback = unregister
globals.SendScriptCallback = notify
local function native(name, veto, ...)
    if rawget(globals,"SendScriptCallback") ~= notify or not lists[name] then return true end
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
