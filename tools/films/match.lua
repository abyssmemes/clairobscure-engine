-- Plays a match in the place of the person who holds the camera: goes with its side, aims and shoots with the same keys
-- as a player. Only for films. Runs through the live link; match_player(false) stops it.
local M,K=gre_match,DIK_keys
local W,yaw,pitch,mark,seen_at,burst,pause,side,side_till,leader,trails,still,was=0,nil,0,nil,0,0,0,1,0,nil,{},0,nil
local firing=false
local function V(x,y,z) return vector():set(x,y,z) end
local function row(id) for _,r in ipairs(M.state().rows) do if r.here==id then return r end end end
local function chest(o) local ok,p=pcall(function() return o:bone_position("bip01_spine1") end) return ok and p or o:position():add(V(0,1.2,0)) end
local function clear(from,to)
  local d=V(to.x-from.x,to.y-from.y,to.z-from.z) local far=d:magnitude() d:normalize()
  local r=ray_pick(from,d,far,2,db.actor) return not r:query() or r:get_distance()>far-.3 or r:get_distance()==0
end
local function trigger(on) if on~=firing then firing=on if on then level.press_action(K.MOUSE_1) else level.release_action(K.MOUSE_1) end end end
local function turn(to,from,dt,quick)
  local dx,dy,dz=to.x-from.x,to.y-from.y,to.z-from.z
  local y,p=math.atan2(dx,dz),math.atan2(dy,math.sqrt(dx*dx+dz*dz))
  if not yaw then local c=device().cam_dir yaw=math.atan2(c.x,c.z) pitch=0 end
  local a=(y-yaw+math.pi)%(2*math.pi)-math.pi local b=p-pitch
  local k=1-math.exp(-dt*quick)
  yaw=yaw+math.max(-6*dt,math.min(6*dt,a*k)) pitch=pitch+math.max(-4*dt,math.min(4*dt,b*k))
  db.actor:set_actor_direction(match_sign*yaw,match_up*pitch)
  return math.abs(a)+math.abs(b)
end
match_sign,match_up=match_sign or -1,match_up or -1
local function step()
  if not match_on or not M.on() or device():is_paused() then trigger(false) return end
  local me=db.actor local mine=M.mine() if not mine then return end
  local dt=math.min(.05,device().time_delta/1000) local t=time_global()
  if (mine.health or 1)<=0 or not me:alive() then trigger(false) yaw=nil trails={} mark=nil return end
  if me.health<.45 then me.health=math.min(1,me.health+.25) end
  local eye=device().cam_pos local best,far
  for _,r in ipairs(M.state().rows) do
    local o=r.here and r.key~=mine.key and level.object_by_id(r.here)
    if o and o:alive() then
      if r.side~=mine.side then
        local c=chest(o) local d=c:distance_to(eye)-(mark==r.here and 6 or 0)
        if d<45 and (not far or d<far) and clear(eye,c) then best,far=o,d end
      else
        local q=trails[r.here] or {} trails[r.here]=q local p=o:position()
        if #q==0 or q[#q]:distance_to(p)>1.1 then q[#q+1]=V(p.x,p.y,p.z) if #q>160 then table.remove(q,1) end end
      end
    end
  end
  if best then
    if mark~=best:id() then mark=best:id() burst,pause=0,t+180 end
    seen_at=t local off=turn(chest(best),eye,dt,13)
    if firing and t>burst then trigger(false) pause=t+170 elseif not firing and t>pause and off<.05 then trigger(true) burst=t+330 end
    if t>side_till then side=-side side_till=t+500+math.random(500) end
    level.hold_action(side>0 and K.DIK_D or K.DIK_A) if far>16 then level.hold_action(K.DIK_W) end
    still=t
  else
    trigger(false) mark=nil
    local p=me:position()
    if not leader or not trails[leader] or not level.object_by_id(leader) or not level.object_by_id(leader):alive() then
      leader=nil local n for id,q in pairs(trails) do local o=level.object_by_id(id) if o and o:alive() then for i=#q,1,-1 do local d=q[i]:distance_to(p) if not n or d<n then n,leader=d,id end end end end
    end
    local q=leader and trails[leader]
    if q and #q>0 then
      -- the farthest point of the way of the friend that is seen from here
      local go=1 for i=#q,1,-1 do if q[i]:distance_to(p)<9 and clear(V(p.x,p.y+1,p.z),V(q[i].x,q[i].y+1,q[i].z)) then go=i break end end
      for i=1,go-1 do table.remove(q,1) end
      local g=q[1] local d=g:distance_to(p)
      turn(V(g.x,g.y+1.55+(eye.y-p.y-1.6),g.z),eye,dt,6)
      if d>1.6 or #q>2 then level.hold_action(K.DIK_W) if t-seen_at>1500 then level.hold_action(K.DIK_LSHIFT) end end
      if not was or was:distance_to(p)>.35 then was=V(p.x,p.y,p.z) still=t end
      if t-still>1500 then level.press_action(K.DIK_SPACE) level.release_action(K.DIK_SPACE) still=t-700 trails[leader]=nil leader=nil end
    end
    local w=me:active_item() if w and t-seen_at>900 and t-seen_at<950 then level.press_action(K.DIK_R) level.release_action(K.DIK_R) end
  end
end
_G.match_step=step
if not _G.match_player then RegisterScriptCallback("actor_on_update",function() local ok,e=pcall(match_step) if not ok and not match_told then match_told=true printf("GRE film: %s",tostring(e)) end end) end
function _G.match_player(on) match_on=on if not on then trigger(false) end end
return "ok"
