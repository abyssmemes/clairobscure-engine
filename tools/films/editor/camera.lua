-- smooth ways of the free camera: film_cam({{seconds, x,y,z, tx,ty,tz}, ...})
local keys, begun
local function at(a,b,k) return a+(b-a)*k end
local function V(x,y,z) return vector():set(x,y,z) end
local function step()
  if not keys then return end
  local t=(device():time_global()-begun)/1000
  local n=#keys
  local i=1 while i<n and t>=keys[i+1][1] do i=i+1 end
  local a,b=keys[i],keys[math.min(i+1,n)]
  local k=b[1]>a[1] and math.min(1,(t-a[1])/(b[1]-a[1])) or 1
  local function P(j) return keys[math.max(1,math.min(n,j))] end
  local p0,p3=P(i-1),P(i+2)
  local out={}
  for c=2,7 do
    local m1=(b[c]-p0[c])*.5 local m2=(p3[c]-a[c])*.5
    if i==1 then m1=0 end if i+1>=n then m2=0 end
    local k2,k3=k*k,k*k*k
    out[c]=(2*k3-3*k2+1)*a[c]+(k3-2*k2+k)*m1+(-2*k3+3*k2)*b[c]+(k3-k2)*m2
  end
  local p=V(out[2],out[3],out[4])
  live.look_from(p, V(out[5],out[6],out[7]):sub(p))
  if t>=keys[n][1] then keys=nil end
end
function _G.film_cam(k) keys,begun=k,device():time_global() step() end
if not _G.film_cam_on then _G.film_cam_on=true RegisterScriptCallback("actor_on_update",function() _G.film_cam_step() end) end
_G.film_cam_step=step
