local get=npe_mcm and npe_mcm.npe_get_setting
if get then npe_mcm.npe_get_setting=function(g,n) if g=="general" and n=="enable" then return false end return get(g,n) end end
if npe_dialog_tutorial and npe_dialog_tutorial.GUI and npe_dialog_tutorial.GUI:IsShown() then npe_dialog_tutorial.GUI:Close() end
if game.has_active_tutorial() then game.stop_tutorial() end
gre_live.fly(true)
if live.immortal then pcall(live.immortal,true) end
level.disable_input()
gre_live.set("weather","w_clear1") gre_live.set("hour",11) gre_live.set("clock",1)
return "ok"
