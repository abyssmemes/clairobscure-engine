#include "../engine/GammaDatabase.cpp"
#include "../engine/GammaMip12.h"
#include "../engine/GammaGeometry12.h"
#include "../engine/GammaNavigation.h"
#include "../engine/GammaLtx.h"
#include <cassert>
#include <iostream>
#include <set>

using namespace GammaCore;
#ifdef GRE_R4_MIPS
extern "C" int lzo1x_1_compress(const unsigned char*,size_t,unsigned char*,size_t*,void*);
static void test_packed_image(const Bytes& original){
    std::vector<size_t> work(16384);
    Bytes packed(original.size()+original.size()/16+67);
    size_t n=packed.size();
    assert(lzo1x_1_compress(original.data(),original.size(),packed.data(),&n,work.data())==0);
    assert(n!=original.size());
    // Exercise a nonzero archive offset and the exact reader used by R4.
    std::ofstream stream("image.db",std::ios::binary);
    stream.write("DDS test",8);
    stream.write(reinterpret_cast<const char*>(packed.data()),n);
    stream.close();
    assert(stream);
    GammaMip12::Job job;
    static_cast<GammaMip12::File&>(job.source)={"image.db",8,unsigned(original.size()),unsigned(n)};
    job.run(2048);
    assert(job.lod>0&&!job.data.empty());
    for(;;){
        const auto& range=job.source.chain.at(job.lod);
        assert(job.data.size()==128+range.length);
        assert(!std::memcmp(original.data()+range.start,job.data.data()+128,range.length));
        if(!job.lod)break;
        --job.lod;
        job.run();
    }
    --job.source.stored;
    job.run();
    assert(job.data.empty());
    std::cout<<"R4 LZO roundtrip "<<original.size()<<" -> "<<n<<", truncated entry rejected"<<std::endl;
}
#endif

static void test_codecs() {
    assert(crc32(reinterpret_cast<const Byte*>("123456789"),9)==0xcbf43926u);
    Bytes compressed{21,'a','b','c','d',76,0,17,0,0};
    Byte result[7];
    GammaLzo::expand(compressed,result,sizeof(result));
    assert(!std::memcmp(result,"abcdabc",7));
    auto reject=[&](const Bytes& input,size_t size){
        try { GammaLzo::expand(input,result,size); } catch(const std::runtime_error&) {return;}
        assert(false);
    };
    reject(compressed,6);
    compressed[6]=80;
    reject(compressed,7);
    compressed.resize(3);
    reject(compressed,7);
    try { DirectoryDecoder(Bytes{9,0,0,0,0}).decode(); assert(false); }
    catch(const std::runtime_error&) {}
    assert(!valid_key("../textures/a") && !valid_key("a/../../b") && !valid_key("a:/b"));
}

static void test_settings() {
    std::unordered_map<std::string,std::string> files{
        {"system.ltx","#include \"items\\food.ltx\"\n[med]:base,food\nprice=40\nflag\n"},
        {"items/food.ltx","#include \"../base.ltx\"\n[food]:base\nclass = FOOD ; ignore\ntext=\"keep ; //\n two\" // ignore\n"},
        {"base.ltx","[Base]\nclass=OBJECT\nweight=0.3\nprice=12\n"}
    };
    GammaLtx::Settings ini;
    std::string error;
    auto read=[&](const std::string& path,std::string& out){
        if(!files.count(path))return false;
        out=files.at(path);return true;
    };
    assert(GammaLtx::load(ini,"system.ltx",read,error));
    assert(ini.files.size()==3 && ini.names.size()==3);
    assert(*ini.lookup("MED","class")=="FOOD" && *ini.lookup("med","price")=="40");
    assert(*ini.lookup("med","text")=="\"keep ; //\r\n two\"" && ini.lookup("med","flag")->empty());
    for(auto malformed:{"#include \"system.ltx\"","#include \"../../bad.ltx\"","[x]:missing","[x]\na=\"bad","[x]\n[X]"}){
        files["system.ltx"]=malformed;
        assert(!GammaLtx::load(ini,"system.ltx",read,error));
        assert(!error.empty() && *ini.lookup("med","weight")=="0.3");
    }
}

static void test_mips(const Database& db){
    unsigned checked[2]={},detailed[2]={};
    for(const auto& pair:db.records){
        const auto& key=pair.first;
        const auto& e=pair.second;
        const unsigned packed=e.size!=e.packed;
        if(checked[packed]>=32||key.find("textures/")!=0||key.size()<5||
           key.substr(key.size()-4)!=".dds"||e.size<65536||e.size>(8u<<20))continue;
        GammaMip12::Job job;
        static_cast<GammaMip12::File&>(job.source)={db.archives[e.archive].string(),e.offset,e.size,e.packed};
        job.run(2048);
        if(job.unsupported)continue;
        Bytes full(e.size);
        assert(read_file(&db,key.c_str(),full.data(),e.size));
        auto verify=[&](){
            const auto& m=job.source.chain.at(job.lod);
            assert(job.data.size()==128+m.length && m.start+m.length<=full.size());
            assert(!std::memcmp(job.data.data()+128,full.data()+m.start,m.length));
            assert(dword(job.data.data()+16)==m.width&&dword(job.data.data()+12)==m.height);
        };
        assert(!job.data.empty());
        verify();
        ++checked[packed];
        if(job.lod){
            assert(job.source.chain[job.lod].edge()<=256);
            job.lod=0;
            job.run();
            verify();
#ifdef GRE_R4_MIPS
            if(!detailed[0]&&!detailed[1])test_packed_image(full);
#endif
            ++detailed[packed];
            job.source.header[4]^=1;
            job.run();
            assert(job.data.empty());
        }
        if(checked[0]==32&&checked[1]==32)break;
    }
    std::cout<<"DDS entries plain "<<checked[0]<<" LZO "<<checked[1]<<" upgrades "
             <<detailed[0]<<"/"<<detailed[1]<<std::endl;
    assert(checked[0]+checked[1]&&detailed[0]+detailed[1]);
}

static void test_geometry(const Database& db){
    using namespace GammaGeometry12;
    const char* key="levels/zaton/level.geom";
    auto data=std::make_shared<Bytes>(file_size(&db,key));
    assert(!data->empty()&&read_file(&db,key,data->data(),unsigned(data->size())));
    GammaLevel12::Layout layout;
    assert(layout.parse({data->data(),data->size()}));
    // Abandon the consumer while the bounded producer still has work.
    { Decoder cancelled(data,layout); }
    assert(data.use_count()==1);
    auto invalid=layout;
    --invalid.vb.front().data.n;
    {
        Decoder broken(data,std::move(invalid));
        Slice s;
        Decoder::State state;
        do{state=broken.poll(s);std::this_thread::yield();}while(state==Decoder::State::Waiting||state==Decoder::State::Ready);
        assert(state==Decoder::State::Invalid);
    }
    std::weak_ptr<Bytes> mapping=data;
    size_t bytes=0;
    unsigned vb=0,ib=0,offset=0,parts=0;
    {
        Decoder decoder(data,layout);
        data.reset();
        std::vector<GammaFrame12::Vertex> decoded;
        Slice s;
        for(;;){
            auto state=decoder.poll(s);
            if(state==Decoder::State::Complete)break;
            if(state==Decoder::State::Waiting){std::this_thread::yield();continue;}
            assert(state==Decoder::State::Ready&&!mapping.expired());
            assert(s.offset==offset&&s.size()&&s.size()<=Slice::capacity&&offset+s.size()<=s.total);
            if(s.vertex()){
                assert(s.id==vb&&!ib);
                if(!offset)assert(GammaLevel12::Layout::unpack(layout.vb.at(vb),decoded));
                assert(s.total==decoded.size()*sizeof(decoded.front()));
                assert(!std::memcmp(s.data(),reinterpret_cast<const Byte*>(decoded.data())+offset,s.size()));
            }else{
                assert(s.id==ib&&vb==layout.vb.size()&&s.total==layout.ib.at(ib).n);
                assert(!std::memcmp(s.data(),layout.ib.at(ib).p+offset,s.size()));
            }
            ++parts;bytes+=s.size();offset+=s.size();
            if(offset==s.total){
                if(s.vertex())++vb;else ++ib;
                offset=0;
            }
        }
    }
    assert(mapping.expired()&&!offset&&vb==layout.vb.size()&&ib==layout.ib.size());
    std::cout<<"R4 geometry vb="<<vb<<" ib="<<ib<<" slices="<<parts<<" bytes="<<bytes<<std::endl;
}

// Inspect the IK chunks directly, including models with unsupported render surfaces.
// Read only from the merged archive index and leave all game data in place.
static void inspect_joints(Database& db){
    GammaLtx::Settings config;
    std::string error;
    if(GammaLtx::load(config,"system.ltx",[&](const std::string& key,std::string& out){
        auto path="configs/"+key;
        Bytes data(file_size(&db,path.c_str()));
        if(data.empty()||!read_file(&db,path.c_str(),data.data(),unsigned(data.size())))return false;
        out.assign(data.begin(),data.end());
        return true;
    },error)){
        for(const auto& name:config.names){
            const auto* cls=config.lookup(name,"class");
            if(!cls||(*cls!="O_PHYSIC"&&*cls!="O_PHYS_S"&&*cls!="O_HLAMP"&&*cls!="SO_HLAMP"))continue;
            const auto* visual=config.lookup(name,"visual");
            const auto* fixed=config.lookup(name,"fixed_bones");
            std::cout<<"physics section="<<name<<" class="<<*cls<<" visual="<<(visual?*visual:"-")
                     <<" fixed="<<(fixed?*fixed:"-")<<std::endl;
        }
    }
    size_t models=0,rigs=0,sliders=0,breakable=0,skipped=0;
    for(const auto& [name,entry]:db.records){
        if(name.compare(0,7,"meshes/")!=0||name.size()<11||name.compare(name.size()-4,4,".ogf"))continue;
        ++models;
        Bytes data(entry.size);
        if(!read_file(&db,name.c_str(),data.data(),entry.size)){++skipped;continue;}
        size_t at=0;
        unsigned kind=0,count=0;
        std::vector<std::string> joints;
        while(at<data.size()){
            if(data.size()-at<8){++skipped;break;}
            const unsigned id=dword(&data[at]),size=dword(&data[at+4]);
            at+=8;
            if(size>data.size()-at||id==(0x80000000u|16u)){++skipped;break;}
            const size_t end=at+size;
            if(id==1&&size>=2)kind=data[at+1];
            if(id==13&&size>=4){
                count=dword(&data[at]);
                size_t off=at+4;
                for(unsigned i=0;i<count&&i<32&&off<end;++i){
                    const auto begin=off;
                    while(off<end&&data[off])++off;
                    if(off==end)break;
                    joints.emplace_back(reinterpret_cast<const char*>(&data[begin]),off-begin);
                    ++off;
                    while(off<end&&data[off])++off;
                    if(end-off<61)break;
                    off+=61;
                }
            }
            if(id!=16){at=end;continue;}
            ++rigs;
            if(kind==10&&count>=3&&count<=32&&name.find("dynamics/light/")!=std::string::npos)
                std::cout<<"fixture "<<name<<" type="<<kind<<" bones="<<count<<std::endl;
            unsigned bone=0,root_shape=0;
            while(at<end){
                if(end-at<4)break;
                const unsigned version=dword(&data[at]);
                if(version>1)break;
                at+=4;
                while(at<end&&data[at])++at;
                if(at==end)break;
                ++at;
                // Shape header and shape, joint kind, three limits, spring and
                // damping, break data, optional friction, rest pose, mass and COM.
                const size_t stride=112+4+48+20+4*version+24+16;
                if(end-at<stride)break;
                if(name.find("dynamics/light/")!=std::string::npos&&kind==10&&count>=4&&bone<joints.size())
                    std::cout<<"  "<<joints[bone]<<" shape="<<word(&data[at])<<" joint="<<dword(&data[at+112])
                             <<" flags="<<dword(&data[at+172])<<std::endl;
                if(dword(&data[at+172])&1u){
                    float strength[2];
                    std::memcpy(strength,&data[at+176],sizeof(strength));
                    std::cout<<"breakable "<<name<<" type="<<kind<<" bone="<<bone
                        <<" shape="<<word(&data[at])<<" joint="<<dword(&data[at+112])
                        <<" force="<<strength[0]<<" torque="<<strength[1]<<std::endl;
                    ++breakable;
                }
                if(!bone)root_shape=word(&data[at]);
                if(dword(&data[at+112])==5){
                    float limits[6];
                    std::memcpy(limits,&data[at+116],sizeof(limits));
                    std::cout<<"guide "<<name<<" type="<<kind<<" bone="<<bone<<" travel="<<limits[0]<<","<<limits[1]
                        <<" twist="<<limits[4]<<","<<limits[5]<<" rootShape="<<root_shape<<" movingShape="<<word(&data[at])<<std::endl;
                    ++sliders;
                }
                at+=stride;
                ++bone;
            }
            if(at!=end||!bone)++skipped;
            break;
        }
    }
    std::cout<<"OGF models="<<models<<" IK="<<rigs<<" guides="<<sliders<<" breakable="<<breakable<<" unreadable="<<skipped<<std::endl;
    assert(models&&rigs&&!skipped);
}

int wmain(int argc,wchar_t** argv) {
    test_codecs();
    test_settings();
    const bool onlyMips=argc>1&&std::wstring(argv[1])==L"--mips";
    const bool onlyGeometry=argc>1&&std::wstring(argv[1])==L"--geometry";
    const bool onlyJoints=argc>1&&std::wstring(argv[1])==L"--joints";
    if(onlyMips||onlyGeometry||onlyJoints)assert(argc>2);
    for (int i=(onlyMips||onlyGeometry||onlyJoints)?2:1;i<argc;++i) {
        auto db=std::unique_ptr<Database,decltype(&close_database)>(open_database(argv[i]),close_database);
        assert(db && !file_size(db.get(),"../level"));
        if(onlyJoints){inspect_joints(*db);continue;}
        if(onlyMips){test_mips(*db);continue;}
        if(onlyGeometry){test_geometry(*db);continue;}
        auto read=[&](std::string key){
            Bytes bytes(file_size(db.get(),key.c_str()));
            assert(!bytes.empty() && !read_file(db.get(),key.c_str(),bytes.data(),unsigned(bytes.size()-1)));
            assert(read_file(db.get(),key.c_str(),bytes.data(),unsigned(bytes.size())));
            return bytes;
        };
        // A payload with an altered checksum must not be returned to the caller.
        auto& entry=db->records.at("levels/zaton/level");
        entry.crc^=1;
        Bytes bad(entry.size);
        assert(!read_file(db.get(),"levels/zaton/level",bad.data(),entry.size));
        entry.crc^=1;
        auto spawn=read("spawns/all.spawn");
        GammaSpawn::Graph graph;
        GammaSpawn::Span source{spawn.data(),spawn.size()},chunks[5];
        assert(source.split(chunks) && graph.load(source));
        const auto guid=graph.guid;
        assert(!graph.load({source.p,source.n-1}));
        auto corrupt=[&](const uint8_t* field){
            auto& byte=spawn[field-source.p];
            byte^=255;
            assert(!graph.load(source) && graph.guid==guid);
            byte^=255;
        };
        corrupt(chunks[4].p+11); // graph GUID differs from spawn header
        corrupt(chunks[1].p+8);  // count differs from spawn header
        const auto base=chunks[4].p;
        size_t offset=28;
        for(unsigned j=0;j<base[27];++j){
            while(base[offset])++offset;
            offset+=14;
            while(base[offset])++offset;
            offset+=17;
        }
        corrupt(base+offset+35); // first edge range outside packed table
        corrupt(base+offset+42*graph.vertices.size()+1); // edge target
        assert(graph.load(source));
        std::vector<bool> mask(graph.vertices.size());
        auto path=graph.route(292,868,mask);
        assert(!path.empty() && path.front()==292 && path.back()==868);
        mask[822]=true;
        assert(graph.route(292,868,mask).empty());
        std::cout<<"SPAWN "<<graph.spawns.size()<<" vertices "<<graph.vertices.size()
                 <<" edges "<<graph.edges.size()<<" route "<<path.size()<<std::endl;
        GammaLtx::Settings config;
        std::string error;
        assert(GammaLtx::load(config,"system.ltx",[&](const std::string& key,std::string& out){
            auto bytes=read("configs/"+key);
            out.assign(bytes.begin(),bytes.end());
            return true;
        },error));
        assert(config.files.size()==187 && config.names.size()==4109);
        assert(*config.lookup("medkit","class")=="S_FOOD");
        unsigned items=0;
        for(auto& s:graph.spawns){
            const auto* section=config.find(s.section);
            if(!section||!section->values.count("inv_weight"))continue;
            GammaSpawn::ItemState state;
            bool gun=section->values.count("ammo_mag_size")&&section->values.count("ammo_class");
            assert(state.read(s,gun,section->values.count("box_size")&&!gun));
            if(s.section=="ammo_5.45x39_fmj")assert(state.rounds<=60);
            ++items;
        }
        assert(items==1234);
        std::cout<<"SETTINGS "<<config.files.size()<<" files "<<config.names.size()<<" sections "<<items<<" individual items"<<std::endl;
        unsigned regions=0;
        for(unsigned id=0;id<graph.regions.size();++id){
            auto& region=graph.regions[id];
            if(region.empty())continue;
            auto bytes=read("levels/"+region+"/level.ai");
            auto* expected=graph.region_guids[id].data();
            GammaSpawn::Navigation grid;
            GammaSpawn::Span buffer{bytes.data(),bytes.size()};
            assert(!grid.load({bytes.data(),bytes.size()-1},expected));
            bytes[40]^=1;
            assert(!grid.load(buffer,expected));
            bytes[40]^=1;
            assert(grid.load(buffer,expected));
            auto saved=bytes[56];
            bytes[56]^=64;
            GammaSpawn::Navigation wrong;
            assert(!wrong.load(buffer,expected));
            bytes[56]=saved;
            unsigned searched=0,local=0,unreachable=0;
            for(unsigned j=0;j<graph.vertices.size();++j){
                auto& from=graph.vertices[j];
                if(from.region!=id)continue;
                assert(from.node<grid.count);
                auto point=grid.center(from.node);
                assert(grid.nearest(point,0,0)>=0);
                for(unsigned k=from.first;k<from.first+from.count;++k){
                    const auto& to=graph.vertices[graph.edges[k].target];
                    if(to.region!=id)continue;
                    ++local;
                    unsigned visited=0;
                    auto steps=grid.route(from.node,to.node,{},32768,visited);
                    if(steps.empty()){++unreachable;continue;}
                    assert(steps.front()==from.node&&steps.back()==to.node);
                    searched=std::max(searched,visited);
                    for(size_t q=1;q<steps.size();++q)assert(grid.connected(steps[q-1],steps[q]));
                    if(j==292&&graph.edges[k].target==6){
                        assert(!grid.route(from.node,to.node,{steps[12]},32768,visited).empty());
                        assert(grid.route(from.node,to.node,{to.node},32768,visited).empty());
                        assert(grid.route(from.node,to.node,{},1,visited).empty()&&visited==1);
                    }
                }
            }
            std::cout<<"NAV "<<region<<" cells "<<grid.count<<" local "<<local<<" missing "<<unreachable
                     <<" peak search "<<searched<<std::endl;
            assert(local && unreachable==0);
            ++regions;
        }
        assert(regions==5);
        auto data=read("LEVELS\\ZATON\\LEVEL"), geom=read("levels/zaton/level.geom");
        auto cform=read("levels/zaton/level.cform");
        GammaLevel12::Layout layout;
        GammaLevel12::Level level;
        assert(layout.parse({geom.data(),geom.size()}));
        assert(level.parse({data.data(),data.size()},layout,true));
        std::set<std::string> names;
        for (auto& m:level.materials) if (!m.texture.empty()) names.insert(normalize(m.texture));
        unsigned found=0;
        for (auto& name:names) {
            auto key="levels/zaton/"+name+".dds";
            if (!file_size(db.get(),key.c_str())) key="textures/"+name+".dds";
            if (!file_size(db.get(),key.c_str())) {std::cout<<"Missing "<<key<<std::endl;continue;}
            auto dds=read(key);
            assert(dds.size()>=128 && dword(dds.data())==0x20534444);
            ++found;
        }
        std::cout<<"DB entries "<<db->records.size()<<" meshes "<<level.meshes.size()
                 <<" DDS "<<found<<"/"<<names.size()<<" CFORM "<<cform.size()<<std::endl;
        assert(found==names.size() && found>=300 && level.meshes.size()>=13000);
    }
}
