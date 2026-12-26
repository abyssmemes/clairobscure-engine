-- One take of a match for the film: a look from above, the page of the match, fights, the table, the end of a round
local M=gre_match
local function hidden(f,name) for i=1,60 do local n,v=debug.getupvalue(f,i) if n==name then return v end if not n then return end end end
local function V(x,y,z) return vector():set(x,y,z) end
local begun,at,ended=nil,1,nil
local function pad() return hidden(clair_match.open_page,"pad") end
local eyes={{0,-34,17,-66,-20,0,-45},{4,-24,16,-52,-8,0,-28},{8.5,-12,13,-38,-2,0,-6}}
local function above(t)
  local i=1 while i<#eyes-1 and t>eyes[i+1][1] do i=i+1 end local a,b=eyes[i],eyes[i+1]
  local k=math.max(0,math.min(1,t/8.5)) local out={}
  for c=2,7 do local p,q,r=eyes[1][c],eyes[2][c],eyes[3][c] out[c]=(1-k)^2*p+2*k*(1-k)*(2*q-(p+r)/2)+k*k*r end
  local d=V(out[5]-out[2],out[6]-out[3],out[7]-out[4]):normalize()
  level.set_cam_custom_position_direction(V(out[2],out[3],out[4]),V(d:getH(),d:getP(),0),1,false,false)
end
local steps={
 {8.5,function() M.begin(5) level.remove_cam_custom_position_direction() get_console():execute("hud_draw on") end},
 {9.5,function() local m=hidden(M.begin,"match") for _,r in ipairs(m.rows) do if r.key=="me" then r.money=4300 end end clair_match.open_page() end},
 {13,function() M.buy("wpn_ak74") end},{14.2,function() M.buy("medkit") end},
 {16.5,function() local p=pad() if p then p:HideDialog() end match_player(true) end},
 {78,function() SendScriptCallback("on_key_press",bind_to_dik(key_bindings.kSCORES)) end},
 {84,function() SendScriptCallback("on_key_release",bind_to_dik(key_bindings.kSCORES)) end},
}
function _G.match_film_step()
  if not begun then return end
  local t=(time_global()-begun)/1000
  if t<8.5 then above(t) end
  -- the round is played to its real end, by the clock or by the score
  if t>20 and M.state().over then ended=ended or t if t>ended+7 then begun=nil match_player(false) get_console():execute("gre_film stop") return end end
  while begun and steps[at] and t>=steps[at][1] do at=at+1 local ok,e=pcall(steps[at-1][2]) if not ok then printf("GRE film: %s",tostring(e)) end end
end
if not _G.match_film_on then _G.match_film_on=true RegisterScriptCallback("actor_on_update",function() match_film_step() end) end
function _G.match_film(file) at=1 ended=nil M.finish() begun=time_global() get_console():execute("hud_draw off") get_console():execute("gre_film "..file.." 60 45") end
return "ok"
