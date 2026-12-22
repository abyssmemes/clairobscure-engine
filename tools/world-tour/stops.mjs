// Writes the test script that visits every location of the one world, some roads between them and runs
// along three roads turning round. The engine log gets the frame rate of every stop.
//   node tools/world-tour/stops.mjs <unpacked all.spawn> <gre_probe.script>
import fs from 'node:fs';
const W=JSON.parse(fs.readFileSync('.build/world/world.json')).locations,t=fs.readFileSync('.build/world/spawn/graphs_vertices.ltx','latin1').replaceAll('\r\n','\n').trim().split('\n\n'),old=fs.readFileSync(process.argv[2]+'/graphs_vertices.ltx','latin1').replaceAll('\r\n','\n').trim().split('\n\n'),lv={};
for(const b of fs.readFileSync(process.argv[2]+'/graphs_levels.ltx','latin1').replaceAll('\r\n','\n').trim().split('\n\n'))lv[b.match(/^id = (.*)$/m)[1]]=b.match(/^name = (.*)$/m)[1];
const best={};old.forEach((b,i)=>{const n=lv[b.match(/^level_id = (.*)$/m)[1]],o=W[n];if(!o)return;const p=t[i].match(/^level_point = (.*)$/m)[1].split(',').map(Number),c=[(o.walk[0]+o.walk[2])/2+o.offset[0],(o.walk[1]+o.walk[3])/2+o.offset[2]],d=Math.hypot(p[0]-c[0],p[2]-c[1]);if(!best[n]||d<best[n].d)best[n]={d,p};});
const order=Object.keys(W).sort((a,b)=>W[a].offset[2]-W[b].offset[2]).filter(n=>n!=='l01_escape');order.unshift('l01_escape');
// also the middles of roads over the new land, looking along the road
const roads=JSON.parse(fs.readFileSync('.build/world/land/land.json')).roads.filter(r=>r.points.length>40).sort((a,b)=>b.length-a.length).filter((r,i)=>i%4===0).slice(0,8);for(const r of roads){const m=r.points.length>>1,n='road_'+r.from+'_'+r.to;best[n]={p:r.points[m],look:[0,1,2].map(k=>r.points[m+4][k]-r.points[m][k])};order.splice(1,0,n);}
const runs=roads.slice(0,3);for(const r of runs)order.splice(9,0,'run_'+r.from+'_'+r.to);for(const r of runs){const at=Math.max(0,(r.points.length>>1)-20);best['run_'+r.from+'_'+r.to]={p:r.points[at],look:[0,1,2].map(k=>r.points[at+4][k]-r.points[at][k])};}
const src=`-- Test only: visits every location of the world and logs the frame rate.
local stops={${order.map(n=>`{"${n}",${best[n].p.map(v=>v.toFixed(2)).join(',')}${best[n].look?','+best[n].look.map(v=>v.toFixed(2)).join(','):''}}`).join(',')}}
local at,ready,frames,mark,worst,next_at,shown=0,nil,0,0,0,0,false
local tracks={${runs.map(r=>`["run_${r.from}_${r.to}"]={${r.points.slice(Math.max(0,(r.points.length>>1)-20),(r.points.length>>1)+20).map(p=>`{${p.map(v=>v.toFixed(2)).join(',')}}`).join(',')}}`).join(',')}}
local last,turned=0,0
-- Runs along the road at 7 m/s and turns round every two seconds.
local function run(now)
    local path=tracks[stops[at] and stops[at][1]]
    if not path then last=now return end
    local way=(now-(next_at-10000))*0.007
    for i=2,#path do
        local a,b=path[i-1],path[i]
        local d=math.sqrt((b[1]-a[1])^2+(b[3]-a[3])^2)
        if way<=d then local k=way/d; db.actor:set_actor_position(vector():set(a[1]+(b[1]-a[1])*k,a[2]+(b[2]-a[2])*k+0.3,a[3]+(b[3]-a[3])*k)); break end
        way=way-d
    end
    if now-turned>2000 then turned=now; local s=stops[at]; db.actor:set_actor_direction(-math.atan2(s[5],s[7])+(math.floor(now/2000)%2)*math.pi) end
end
local function tick()
    local now=time_global()
    if not ready then ready=now+15000; db.actor:invulnerable(true); return end
    if now<ready then return end
    db.actor.radiation=0; db.actor.health=1
    if now>=next_at then
        at=at+1; if at>#stops then if at==#stops+1 then printf("GRE probe: tour done"); flush() end; next_at=now+1e9; return end
        local s=stops[at]; db.actor:set_actor_position(vector():set(s[2],s[3]+0.5,s[4])); if s[5] then db.actor:set_actor_direction(-math.atan2(s[5],s[7])) else db.actor:set_actor_direction(at) end
        next_at=now+10000; mark=now+4500; frames=0; worst=0; shown=false
    end
    if at>0 and stops[at] then run(now) end
    if now<mark then return end
    frames=frames+1; worst=math.max(worst,device().time_delta or 0)
    if not shown and now-mark>3500 then shown=true
        local p=db.actor:position()
        printf("GRE probe: stop=%s x=%s y=%s z=%s fps=%s worst=%sms node=%s people=%s",stops[at][1],math.floor(p.x),math.floor(p.y*10)/10,math.floor(p.z),math.floor(frames*10000/(now-mark))/10,worst,level.vertex_id(p),db.OnlineStalkers and #db.OnlineStalkers)
        local near,mid,far,kinds=0,0,0,{}
        for id=1,65534 do local o=level.object_by_id(id); if o then local d=o:position():distance_to(p); if d<200 then near=near+1 elseif d<500 then mid=mid+1 else far=far+1; local k=o:section():sub(1,14); kinds[k]=(kinds[k] or 0)+1 end end end
        local list={}; for k,n in pairs(kinds) do list[#list+1]={k,n} end; table.sort(list,function(a,b) return a[2]>b[2] end); local text=''; for i=1,math.min(12,#list) do text=text..' '..list[i][1]..'='..list[i][2] end
        printf('GRE live: near %s mid %s far %s:%s',near,mid,far,text); flush()
    end
end
function on_game_start()
    local plain=alife_storage_manager.get_game_object_state
    alife_storage_manager.get_game_object_state=function(obj,create) if not obj then printf("GRE probe: state of nothing %s",debug and debug.traceback and debug.traceback() or "?"); return end return plain(obj,create) end
    if level.name()~="fake_start" then RegisterScriptCallback("actor_on_update",tick) end end
`;fs.writeFileSync(process.argv[3],src);console.log(order.map(n=>n+' '+best[n].p.map(Math.round)).join('\n'));
