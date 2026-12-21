// Included from psy_dog.cpp. A graph selects the desired number on the
// parent. Only the normal AI tick can spawn or dismiss children.
bool CPsyDog::GammaThinkPhantoms(){
    if(m_gamma_requested<0)return false;
    const unsigned requested=unsigned(m_gamma_requested);
    while(m_storage.size()>requested){
        auto* child=m_storage.back();
        unregister_phantom(child);
        child->destroy_from_parent();
    }
    if(m_storage.size()>=requested)return true;
    // Count requests as well as live children: Level().Send is asynchronous.
    unsigned reserved=0;
    for(unsigned i=0;i<m_max_phantoms_count;++i)
        if(m_phantoms_die_time[i]==s_phantom_alive_flag)++reserved;
    if(reserved>=requested)return true;
    for(unsigned i=0;i<m_max_phantoms_count;++i){
        const auto last=m_phantoms_die_time[i];
        if(last==s_phantom_alive_flag)continue;
        if(last!=s_phantom_immediate_respawn_flag&&time()-last<=m_time_phantom_respawn)continue;
        if(spawn_phantom())m_phantoms_die_time[i]=s_phantom_alive_flag;
        break;
    }
    return true;
}

int CPsyDog::GammaPhantoms(int command,int value){
    if(!g_Alive()||getDestroy()||H_Parent())return -1;
    switch(command){
    case 0:return m_max_phantoms_count;
    case 1:return int(m_storage.size());
    case 2:
        if(value<0||unsigned(value)>=m_storage.size()||m_storage[value]->getDestroy())return -1;
        return m_storage[value]->ID();
    case 5: // Inspector defaults never overwrite an explicit graph order.
        if(GammaRegistry::monsterRule(ID(),GammaRegistry::MonsterRule::Pack))return 1;
        if(value<0||value>m_max_phantoms_count)return -1;
        m_gamma_requested=value;
        return 1;
    case 3:
        if(value< -1||value>m_max_phantoms_count||
           !GammaRegistry::setMonsterRule(ID(),GammaRegistry::MonsterRule::Pack,u64(value+2)))return -1;
        m_gamma_requested=value;
        return 1;
    case 4:return m_gamma_requested+1; // Zero is AI mode. Reserve -1 for an invalid owner.
    }
    return -1;
}

int GammaPsyDogCommand(unsigned id,int command,int value){
    if(!g_pGameLevel||!id||id>=65535)return -1;
    auto* dog=smart_cast<CPsyDog*>(Level().Objects.net_Find(u16(id)));
    return dog?dog->GammaPhantoms(command,value):-1;
}
