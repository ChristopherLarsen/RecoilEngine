-- This file is part of the Spring engine (GPL v2 or later), see LICENSE.html.
function gadget:GetInfo()
	return {name = "Collision volume reset", desc = "02-018: scripted shape changes and restoration", layer = 1000000, enabled = true}
end
if not gadgetHandler:IsSyncedCode() then
	function gadget:RecvFromSynced(name)
		if name == "volume_reset_quit" then Spring.SendCommands("quitforce") end
	end
	return
end

local unpack = table.unpack or unpack
local function exercise(id, read, write)
	local base = {read(id)}
	assert(#base == 10)
	for _, shape in ipairs({{12, 14, 16, -2, 3, 4, 2, 1, 0}, {18, 18, 18, 1, -2, 3, 3, 0, 2}}) do
		write(id, unpack(shape))
		local changed = {read(id)}
		for i = 1, 9 do assert(changed[i] == shape[i], "shape field " .. i) end
		assert(not pcall(write, id, 12), "incomplete shape was accepted")
		write(id)
		local restored = {read(id)}
		for i = 1, 10 do assert(restored[i] == base[i], "restored field " .. i) end
	end
end

function gadget:GameFrame(frame)
	if frame ~= 1 then return end
	local ok, err = pcall(function()
		local u = assert(Spring.CreateUnit("t1_land_tank_a", 192, Spring.GetGroundHeight(192, 192), 192, 1, 0))
		local f = assert(Spring.CreateFeature("bf_badlands_rock_a", 256, Spring.GetGroundHeight(256, 256), 256, 0, 0))
		exercise(u, Spring.GetUnitCollisionVolumeData, Spring.SetUnitCollisionVolumeData)
		exercise(f, Spring.GetFeatureCollisionVolumeData, Spring.SetFeatureCollisionVolumeData)
	end)
	Spring.Echo("[CollisionVolumeReset]", ok and "PASS" or ("FAIL " .. tostring(err)))
	SendToUnsynced("volume_reset_quit")
end
