// Included by GroupObject.cpp in the native Level Editor.
bool CGroupObject::GammaSaveTemplate(const char* path)
{
    using namespace GammaSDK;
    const auto root=Prefab::library();
    fs::path relative;
    if (!path || m_ObjectsInGroup.empty() || !Prefab::local(root,path,relative)) return false;
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(),ec);
    if (ec) return false;
    const bool exists=fs::exists(path,ec);
    if (ec) return false;
    fs::file_time_type stamp;
    if (exists) stamp=fs::last_write_time(path,ec);
    if (ec) return false;
    auto id=exists?Prefab::identity(path):xrGUID{};
    if (Prefab::key(id)==Prefab::Key{}) id=generate_guid();
    if (!GammaCheckTree(1,nullptr,id)) return false;
    const auto instance=GammaId;
    const auto source=GammaSource;
    GammaId=id;
    GammaSource={};
    CMemoryWriter data;
    SaveStream(data);
    GammaId=instance;
    GammaSource=source;
    if (!publish(path,data.pointer(),data.size(),exists?&stamp:nullptr)) return false;
    GammaSource=id;
    GammaRevision=Prefab::revision(path);
    SetRefName(relative.replace_extension().string().c_str());
    FS.rescan_path(root.string().c_str(),true);
    return true;
}
bool CGroupObject::GammaCheckTree(unsigned depth,CCustomObject* banned,xrGUID asset)
{
    if (depth>GammaSDK::Prefab::maxDepth || this==banned) return false;
    for (const auto& item:m_ObjectsInGroup) {
        if (item.pObject->FClassID!=OBJCLASS_GROUP) continue;
        auto* group=static_cast<CGroupObject*>(item.pObject);
        if (asset!=xrGUID{} && group->GammaSource==asset) return false;
        if (!group->GammaCheckTree(depth+1,banned,asset)) return false;
    }
    return true;
}
bool CGroupObject::GammaCanContain(CCustomObject* child)
{
    if (child->FClassID!=OBJCLASS_GROUP) return true;
    auto* nested=static_cast<CGroupObject*>(child);
    unsigned depth=2;
    for (CCustomObject* node=this;node;node=node->GetOwner()) {
        if (node==child) return false;
        ++depth;
    }
    return nested->GammaCheckTree(depth-1,this,{});
}
bool CGroupObject::GammaOverrides()
{
    for (const auto& item:m_ObjectsInGroup) {
        auto* object=item.pObject;
        if (object->m_CO_Flags.is_any(flObjectInGroupUnique|GammaSDK::Prefab::transformMask) ||
            (object->FClassID==OBJCLASS_GROUP && static_cast<CGroupObject*>(object)->GammaOverrides())) return true;
    }
    return false;
}
bool CGroupObject::GammaApplyTemplate(IReader& source,xrGUID asset)
{
    // IX appends loaded children to the scene immediately. Keep the live
    // instance intact until every new child has a valid reference and slot.
    CGroupObject candidate(nullptr,GetName());
    candidate.FParentTools=FParentTools;
    bool loaded=false;
    {
        GammaSDK::Instantiate createPlacements;
        unsigned depth=1;
        for (auto* node=GetOwner();node;node=node->GetOwner()) {
            if (asset!=xrGUID{} && node->FClassID==OBJCLASS_GROUP &&
                static_cast<CGroupObject*>(node)->GammaSource==asset) return false;
            ++depth;
        }
        loaded=candidate.LoadStream(source) && candidate.GammaCheckTree(depth,this,asset);
    }
    if (loaded) {
        candidate.UpdateTransform(true);
        candidate.NumSetPosition(GetPosition());
        candidate.NumSetRotation(GetRotation());
        candidate.NumSetScale(GetScale());
        candidate.UpdateTransform(true);
        loaded=GammaSync(candidate,false) && GammaSync(candidate,true);
    }
    if (loaded) {
        m_ObjectsInGroup.swap(candidate.m_ObjectsInGroup);
        for (auto& member:m_ObjectsInGroup)
            member.pObject->m_pOwnerObject=this;
    } else {
        Msg("! GRE rejected group update for %s",GetName());
    }
    candidate.Clear1();
    return loaded;
}
// IX retains a whole child via "Unique". Do not silently retarget an
// override by array index, or discard it when the template loses a slot.
bool CGroupObject::GammaSync(CGroupObject& other,bool apply) {
    using namespace GammaSDK::Prefab;
    using Member=SGroupObjectItem;
    auto& previous=m_ObjectsInGroup;
    auto& incoming=other.m_ObjectsInGroup;
    constexpr auto unique=CCustomObject::flObjectInGroupUnique;
    std::map<Key,Member*> slots;
    std::set<Key> overrides;
    for (auto& item:previous) {
        const auto id=key(item.gammaSlot);
        if (id!=Key{} && !slots.emplace(id,&item).second) return false;
        if (item.pObject->m_CO_Flags.is_any(unique|transformMask) ||
            (item.pObject->FClassID==OBJCLASS_GROUP && static_cast<CGroupObject*>(item.pObject)->GammaOverrides())) {
            if (id==Key{}) return false;
            overrides.insert(id);
        }
    }
    for (auto& item:incoming) {
        const auto id=key(item.gammaSlot);
        const auto prior=slots.find(id);
        if (prior==slots.end()) continue;
        if (prior->second->pObject->FClassID!=item.pObject->FClassID) return false;
        auto* old=prior->second->pObject;
        if (!apply && old->FClassID==OBJCLASS_GROUP && !old->m_CO_Flags.test(unique) &&
            !static_cast<CGroupObject*>(old)->GammaSync(*static_cast<CGroupObject*>(item.pObject),false)) return false;
        overrides.erase(id);
    }
    if (!overrides.empty()) return false;
    if (!apply) return true;
    for (auto& item:incoming) {
        item.pObject->m_CO_Flags.set(unique|transformMask,false);
        const auto prior=slots.find(key(item.gammaSlot));
        if (prior==slots.end()) continue;
        auto& old=*prior->second;
        if (old.pObject->m_CO_Flags.test(unique)) {
            std::swap(old,item);
            item.pObject->m_pOwnerObject=&other;
            old.pObject->m_pOwnerObject=this;
        } else {
            item.pObject->SetName(old.pObject->GetName());
            item.pObject->GammaId=old.pObject->GammaId;
            const auto keep=old.pObject->m_CO_Flags.get() & transformMask;
            item.pObject->m_CO_Flags.set(keep,true);
            if (keep&keepPosition) item.pObject->NumSetPosition(old.pObject->GetPosition());
            if (keep&keepRotation) item.pObject->NumSetRotation(old.pObject->GetRotation());
            if (keep&keepScale) item.pObject->NumSetScale(old.pObject->GetScale());
            if (keep) item.pObject->UpdateTransform(true);
            if (item.pObject->FClassID==OBJCLASS_GROUP) {
                auto& before=*static_cast<CGroupObject*>(old.pObject);
                auto& after=*static_cast<CGroupObject*>(item.pObject);
                if (after.GammaSource==before.GammaSource && before.RefCompare(after.RefName()))
                    after.GammaRevision=before.GammaRevision;
                before.GammaSync(after,true);
            }
        }
    }
    return true;
}
