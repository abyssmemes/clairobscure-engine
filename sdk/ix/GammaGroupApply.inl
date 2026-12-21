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
bool CGroupObject::GammaApplyTemplate(IReader& source)
{
    // IX appends loaded children to the scene immediately. Keep the live
    // instance intact until every new child has a valid reference and slot.
    CGroupObject candidate(nullptr,GetName());
    candidate.FParentTools=FParentTools;
    bool loaded=false;
    {
        GammaSDK::Instantiate createPlacements;
        loaded=candidate.LoadStream(source);
    }
    if (loaded) {
        candidate.UpdateTransform(true);
        candidate.NumSetPosition(GetPosition());
        candidate.NumSetRotation(GetRotation());
        candidate.NumSetScale(GetScale());
        candidate.UpdateTransform(true);
        loaded=GammaSDK::Prefab::synchronize(m_ObjectsInGroup,candidate.m_ObjectsInGroup);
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
