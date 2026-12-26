-- Plays a match in the place of the person who holds the camera: goes with its side, aims and shoots with the same keys
-- as a player. Only for films. Runs through the live link; match_player(false) stops it.
local M,K=gre_match,DIK_keys
local W,yaw,pitch,mark,seen_at,burst,pause,side,side_till,leader,trails,still,was=0,nil,0,nil,0,0,0,1,0,nil,{},0,nil
match_ammo=match_ammo or 'ammo_5.45x39_fmj'
local ready,load=0,0
local firing=false
local way,way_till,find,straight=nil,0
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
local around={} for i=0,7 do around[i+1]=V(math.sin(i*math.pi/4),0,math.cos(i*math.pi/4)) end
local function flat(a,b) return math.sqrt((a.x-b.x)^2+(a.z-b.z)^2) end
function straight(from,p,to)
  local d=V(to.x-p.x,0,to.z-p.z) local far=d:magnitude() if far<.1 then return true end d:normalize()
  local v=level.vertex_in_direction(from,d,far) return flat(level.vertex_position(v),to)<.8
end
-- wave over the net on which people of the game walk
function find(p,goal)
  local first=db.actor:level_vertex_id() local from,queue,head={[first]=0},{first},1
  while queue[head] and head<9000 do
    local v=queue[head] head=head+1 local q=level.vertex_position(v)
    if q:distance_to(goal)<3 then local out={} while v~=0 do table.insert(out,1,level.vertex_position(v)) v=from[v] end return out end
    for i=1,8 do local n=level.vertex_in_direction(v,around[i],1.45) if n~=v and not from[n] and flat(level.vertex_position(n),q)>.9 then from[n]=v queue[#queue+1]=n end end
  end
  return {}
end
match_sign,match_up=match_sign or 1,match_up or -1
local function step()
  if not match_on or not M.on() or device():is_paused() then trigger(false) return end
  local me=db.actor local mine=M.mine() if not mine then return end
  local dt=math.min(.05,device().time_delta/1000) local t=time_global()
  if (mine.health or 1)<=0 or not me:alive() then trigger(false) yaw=nil trails={} way=nil mark=nil return end
  if me.health<.7 then me.health=math.min(1,me.health+.02) end me.bleeding=1
  if t>ready then ready=t+1000
    local gun=match_gun or "wpn_ak74" local n=0
    if not me:object(gun) then alife_create_item(gun,me) else
      me:iterate_inventory(function(_,o) if o:section()==match_ammo then n=n+o:ammo_get_count() end end)
      if n<90 then for i=1,3 do alife_create_item(match_ammo,me) end end
      local w=me:active_item() if not w or w:section()~=gun then me:activate_slot(3) end
    end
  end
  local gun=me:active_item() if gun and t>load and gun:section()==(match_gun or "wpn_ak74") and gun:get_ammo_in_magazine()==0 then load=t+1500 trigger(false) level.press_action(K.DIK_R) level.release_action(K.DIK_R) end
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
    local at=me:level_vertex_id() local sx,sz=side*math.cos(yaw),-side*math.sin(yaw)
    if flat(level.vertex_position(level.vertex_in_direction(at,V(sx,0,sz),1.6)),me:position())>1 then level.hold_action(side>0 and K.DIK_D or K.DIK_A) else side_till=0 end
    if far>16 then level.hold_action(K.DIK_W) end
    still=t way=nil
  else
    trigger(false) mark=nil
    local p=me:position()
    if not way or t>way_till or #way==0 then
      -- the nearest enemy, wherever they are
      local goal,n for _,r in ipairs(M.state().rows) do local o=r.here and r.side~=mine.side and level.object_by_id(r.here)
        if o and o:alive() then local d=o:position():distance_to(p) if not n or d<n then n,goal=d,o:position() end end end
      way=goal and find(p,goal) or {} way_till=t+2500
    end
    while way[1] and V(way[1].x,p.y,way[1].z):distance_to(p)<.9 do table.remove(way,1) end
    if way[1] then
      local go=1 local at=me:level_vertex_id()
      for i=math.min(#way,9),2,-1 do if straight(at,p,way[i]) then go=i break end end
      for i=1,go-1 do table.remove(way,1) end
      local g=way[1] local ahead=way[math.min(#way,3)]
      local off=turn(V(ahead.x,ahead.y+1.5,ahead.z),eye,dt,7)
      -- the legs go to the next point, the eyes a little further
      local dx,dz=g.x-p.x,g.z-p.z local a=(math.atan2(dx,dz)-yaw+math.pi)%(2*math.pi)-math.pi
      if math.abs(a)<1.2 then level.hold_action(K.DIK_W) elseif math.abs(a)>2 then level.hold_action(K.DIK_S) end
      if a>.35 and a<2.7 then level.hold_action(K.DIK_D) elseif a<-.35 and a>-2.7 then level.hold_action(K.DIK_A) end
      if not was or was:distance_to(p)>.35 then was=V(p.x,p.y,p.z) still=t end
      if t-still>900 then level.press_action(K.DIK_SPACE) level.release_action(K.DIK_SPACE) still=t-300 way=nil end
    end
    local w=me:active_item() if w and t-seen_at>900 and t-seen_at<950 then level.press_action(K.DIK_R) level.release_action(K.DIK_R) end
  end
end
_G.match_find=find _G.match_step=step
if not _G.match_player then RegisterScriptCallback("actor_on_update",function() local ok,e=pcall(match_step) if not ok and not match_told then match_told=true printf("GRE film: %s",tostring(e)) end end) end
function _G.match_player(on) match_on=on if not on then trigger(false) end end
return "ok"
