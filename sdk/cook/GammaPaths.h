#pragma once
// The game graph of a location made anew from its walking map (level.ai, version 10): knots over the whole map,
// links between neighbours, the table that ties every cell to its knot, and the place where the player begins.
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <queue>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace GammaCore {
inline std::string writePaths(const std::vector<unsigned char>& ai,const std::filesystem::path& dir,const std::string& level,const std::string& section,const float* begin) {
    auto word=[&](size_t at) { uint32_t v; memcpy(&v,&ai[at],4); return v; };
    auto real=[&](size_t at) { float v; memcpy(&v,&ai[at],4); return v; };
    if (ai.size()<56 || word(0)!=10) throw std::runtime_error("The walking map is of an unknown kind");
    const uint32_t count=word(4),none=0x7fffff;
    if (!count || ai.size()<56+size_t(count)*23) throw std::runtime_error("The walking map is empty");
    const float cell=real(8),tall=real(12),low[3]={real(16),real(20),real(24)};
    const uint32_t row=uint32_t(std::floor((real(36)-real(24))/cell+1e-5f+1.5f));
    struct Spot { float x,y,z; };
    std::vector<Spot> at(count);
    for (uint32_t i=0;i<count;++i) {
        const auto* p=&ai[56+size_t(i)*23];
        const uint32_t flat=p[18]|p[19]<<8|p[20]<<16;
        at[i]={low[0]+flat/row*cell,low[1]+(p[21]|p[22]<<8)/65535.f*tall,low[2]+flat%row*cell};
    }
    auto link=[&](uint32_t i,int side) {
        static const int from[4]={0,2,5,8},shift[4]={0,7,6,5};
        return word(56+size_t(i)*23+from[side])>>shift[side]&none;
    };
    // People come by a link in both directions: a jump down is a way as well
    std::vector<std::vector<uint32_t>> next(count);
    for (uint32_t i=0;i<count;++i) for (int k=0;k<4;++k) if (const auto n=link(i,k);n<count) { next[i].push_back(n); next[n].push_back(i); }
    const float Step=12;
    std::vector<uint32_t> knots;
    std::vector<int> owner(count,-1);
    std::vector<float> far1(count,1e9f);
    using Item=std::pair<float,uint32_t>;
    auto spread=[&](uint32_t from) {
        const int id=int(knots.size());
        if (id>=65000) throw std::runtime_error("The location is too big");
        knots.push_back(from);
        std::priority_queue<Item,std::vector<Item>,std::greater<Item>> line;
        far1[from]=0; owner[from]=id; line.push({0,from});
        while (!line.empty()) {
            const auto [d,i]=line.top(); line.pop();
            if (d>far1[i]) continue;
            for (auto n:next[i]) if (d+cell<far1[n]-1e-4f) { far1[n]=d+cell; owner[n]=id; line.push({d+cell,n}); }
        }
    };
    for (uint32_t i=0;i<count;++i) if (far1[i]>Step) spread(i);
    std::map<int,std::map<int,float>> ways;
    auto between=[&](int a,int b) { const auto &p=at[knots[a]],&q=at[knots[b]]; return std::sqrt((p.x-q.x)*(p.x-q.x)+(p.y-q.y)*(p.y-q.y)+(p.z-q.z)*(p.z-q.z)); };
    for (uint32_t i=0;i<count;++i) for (auto n:next[i]) if (owner[i]!=owner[n]) ways[owner[i]][owner[n]]=ways[owner[n]][owner[i]]=between(owner[i],owner[n]);
    // Parts that are not tied by walking still belong to one location
    if (knots.size()==1) { uint32_t other=knots[0]==count-1?0:count-1; knots.push_back(other); ways[0][1]=ways[1][0]=between(0,1); }
    std::set<int> seen{0};
    for (int start=0;start<int(knots.size());++start) {
        if (!start || !seen.count(start)) {
            if (start) { ways[start][0]=ways[0][start]=between(0,start); seen.insert(start); }
            std::vector<int> line{start};
            while (!line.empty()) { const int k=line.back(); line.pop_back(); for (auto& [n,d]:ways[k]) if (seen.insert(n).second) line.push_back(n); }
        }
    }
    size_t edges=0;
    for (auto& [k,list]:ways) edges+=list.size();
    auto place=[&](const Spot& p) { std::ostringstream s; s<<p.x<<','<<p.y<<','<<p.z; return s.str(); };
    auto write=[&](const char* name,const std::string& text) {
        std::ofstream out(dir/name,std::ios::binary|std::ios::trunc);
        for (char c:text) { if (c=='\n') out<<'\r'; out<<c; }
        if (!out) throw std::runtime_error(name);
    };
    static const char Graph[]="7c0e5b52-46d1-4f0e-9a37-51d2ce40a001";
    auto digits=[](std::string s) { std::vector<unsigned char> v; std::string t; for (char c:s) if (c!='-') t+=c; for (size_t i=t.size();i>=2;i-=2) v.push_back((unsigned char)std::stoi(t.substr(i-2,2),nullptr,16)); return v; };
    std::string own;
    for (int i=15;i>=0;--i) { char b[3]; snprintf(b,3,"%02x",ai[40+i]); own+=b; if (i==12 || i==10 || i==8 || i==6) own+='-'; }
    const size_t n=knots.size();
    std::ostringstream head,levels,vertices,links,points;
    head<<"[header]\nversion = 10\nvertex_count = "<<n<<"\nedges_count = "<<edges<<"\npoint_count = "<<n<<"\nlevel_count = 1\nguid = "<<Graph<<"\n";
    levels<<"[0]\nname = "<<level<<"\nsection = "<<section<<"\noffset = 0,0,0\nid = 1\nguid = "<<own<<"\n";
    size_t edge=0;
    for (size_t i=0;i<n;++i) {
        const auto spot=place(at[knots[i]]);
        const auto& list=ways[int(i)];
        vertices<<"["<<i<<"]\nlevel_point = "<<spot<<"\ngame_point = "<<spot<<"\nlevel_id = 1\nlevel_vertex_id = "<<knots[i]<<"\nedge_offset = "<<n*42+edge*6<<
            "\nlevel_point_offset = "<<n*42+edges*6+i*20<<"\nedge_count = "<<list.size()<<"\nlevel_point_count = 1\nvertex_type = 0,0,0,0\n\n";
        for (auto& [to,d]:list) links<<"["<<edge++<<"]\ngame_vertex_id = "<<to<<"\ndistance = "<<d<<"\n\n";
        points<<"["<<i<<"]\nposition = "<<spot<<"\nlevel_vertex_id = "<<knots[i]<<"\ndistance = 0\n\n";
    }
    write("graphs_header.ltx",head.str()); write("graphs_levels.ltx",levels.str()); write("graphs_vertices.ltx",vertices.str());
    write("graphs_edges.ltx",links.str()); write("graphs_points.ltx",points.str());
    std::vector<unsigned char> cross(48+size_t(count)*6);
    auto put=[&](size_t to,uint32_t v) { memcpy(&cross[to],&v,4); };
    put(0,uint32_t(cross.size())); put(4,10); put(8,count); put(12,uint32_t(n));
    memcpy(&cross[16],&ai[40],16);
    const auto id=digits(Graph);
    memcpy(&cross[32],id.data(),16);
    for (uint32_t i=0;i<count;++i) { const uint16_t k=uint16_t(owner[i]); memcpy(&cross[48+size_t(i)*6],&k,2); memcpy(&cross[50+size_t(i)*6],&far1[i],4); }
    std::ofstream(dir/"graphs_cross_tables.gct",std::ios::binary).write(reinterpret_cast<const char*>(cross.data()),std::streamsize(cross.size()));
    uint32_t home=0;
    float best=1e30f;
    for (uint32_t i=0;i<count;++i) { const float x=at[i].x-begin[0],y=(at[i].y-begin[1])*3,z=at[i].z-begin[2],d=x*x+y*y+z*z; if (d<best) { best=d; home=i; } }
    std::string actor=R"([0]
id = 65535
net_action = 1
section = actor
name = actor
script_game_id = 0
script_rp = 254
position = @place@
direction = 0,@turn@,0
respawn_time = 0
parent_id = 65535
phantom_id = 65535
script_flags = 41
version = 128
game_type = 65535
script_version = 12
client_data = 
spawn_id = 0
abstract.game_vertex_id = @knot@
abstract.distance = 0
abstract.direct_control = 1
abstract.level_vertex_id = @cell@
abstract.flags = 4294967231
abstract.custom_data = 
abstract.story_id = 4294967295
abstract.spawn_story_id = 4294967295
dynamic_visual.visual_name = actors\stalker_hero\stalker_hero_1
dynamic_visual.visual_flags = 0
creature.team = 0
creature.squad = 0
creature.group = 0
creature.health = 1
creature.dynamic_out_restrictions = 
creature.dynamic_in_restrictions = 
creature.killer_id = 65535
creature.game_death_time = 0
creature.update_health = 1
creature.update_timestamp = 0
creature.update_flags = 200
creature.update_position = @place@
creature.update_model_yaw = @turn@
creature.update_torso_yaw = @turn@
creature.update_torso_pitch = 0
creature.update_torso_roll = 0
creature.update_team = 0
creature.update_squad = 0
creature.update_group = 0
trader.money = 0
trader.specific_character = 
trader.trader_flags = 0
trader.character_profile = actor
trader.community_index = 4294967295
trader.rank = 2147483649
trader.reputation = 2147483649
trader.character_name = 
trader.dead_body_can_take = 1
trader.dead_body_closed = 0
skeleton.name = $editor
skeleton.flags = 0
skeleton.source_id = 65535
actor.holder_id = 65535
actor.update_movement_state = 0
actor.update_acceleration = 0,0
actor.update_velocity = 0,0
actor.update_radiation = 0
actor.update_weapon = 252
actor.update_body = absent
actor.start_position_filled = 0
)";
    auto fill=[&](const std::string& what,const std::string& with) { for (size_t p;(p=actor.find(what))!=std::string::npos;) actor.replace(p,what.size(),with); };
    fill("@place@",place(at[home])); fill("@cell@",std::to_string(home)); fill("@knot@",std::to_string(owner[home])); fill("@turn@",std::to_string(begin[3]));
    write("alife_spawns.ltx",actor);
    for (auto* empty:{"artefact_spawns.ltx","patrols.ltx","patrol_points.ltx","patrol_links.ltx"}) write(empty,"");
    write("header.ltx",std::string("[header]\nversion = 10\nguid = 1d2f7c11-90ab-4c34-8a55-0a4be1cf2002\ngraph_guid = ")+Graph+"\nobjects = 1\nlevel_count = 1\n");
    return std::to_string(count)+" cells, "+std::to_string(n)+" knots, "+std::to_string(edges)+" links";
}
}
