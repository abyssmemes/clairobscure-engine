-- Scatter: many copies of a model or a thing around the selected object. One scattering is one step of undo.
local kinds = {"model", "thing"}
local set = {what = "model", find = "", pick = nil, count = 20, radius = 10, low = 0.8, high = 1.2, turn = true}
local found, said = {}, ""

local function kind(what) return what == "thing" and "spawn" or "scene_object" end
local function around()
	local o = coe.find{selected = true, limit = 1}.objects[1]
	if o then return o.position end
	error("Select an object in the scene, the others go around it", 0)
end

local function scatter(s, middle)
	local operations = {}
	for i = 1, math.min(500, math.max(1, s.count)) do
		local angle, far = math.random() * 2 * math.pi, math.sqrt(math.random()) * s.radius
		local size = s.low + math.random() * (s.high - s.low)
		operations[i] = {op = "add", type = kind(s.what), reference = s.pick, ground = true,
			position = {middle[1] + math.cos(angle) * far, middle[2] + 2, middle[3] + math.sin(angle) * far},
			rotation = {0, s.turn and math.random(0, 359) or 0, 0},
			scale = s.what == "model" and {size, size, size} or nil}
	end
	return #coe.edit{operations = operations}.ids
end

coe.panel("Scatter", function()
	local changed
	set.what, changed = ui.choose("what", kinds, set.what)
	if changed then found, set.pick = {}, nil end
	set.find = ui.input("name", set.find)
	ui.button("Find", function()
		found = coe.library{type = kind(set.what), text = set.find, limit = 200}.names
		set.pick = found[1]
		said = #found == 0 and "Nothing has this name" or ""
	end)
	set.pick = ui.choose("which", found, set.pick)
	ui.separator()
	set.count = ui.number("how many", set.count, 1, 500, 1)
	set.radius = ui.number("radius, m", set.radius, 0.5, 200)
	if set.what == "model" then
		set.low = ui.number("smallest", set.low, 0.1, 5)
		set.high = ui.number("largest", set.high, 0.1, 5)
	end
	set.turn = ui.check("turn at random", set.turn)
	ui.button("Scatter", function()
		if not set.pick then said = "Find something first" return end
		local good, answer = pcall(function() return scatter(set, around()) end)
		said = good and "Put " .. answer .. ", Ctrl+Z takes them back" or tostring(answer)
	end)
	if said ~= "" then ui.text(said, true) end
end)

coe.menu("Put the selected on the ground", function()
	local operations = {}
	for i, o in ipairs(coe.find{selected = true, limit = 200}.objects) do operations[i] = {op = "transform", id = o.id, ground = true} end
	if #operations > 0 then coe.edit{operations = operations} end
end, "Every selected object goes down to the first surface under it")

coe.tool("scatter", "Puts count copies of reference (what: model or thing) within radius metres of the point position", function(a)
	return {put = scatter({what = a.what or "model", pick = a.reference, count = a.count or 10, radius = a.radius or 10,
		low = a.low or 0.8, high = a.high or 1.2, turn = a.turn ~= false}, a.position)}
end)
