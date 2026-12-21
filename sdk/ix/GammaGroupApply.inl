// Included by GroupObject.cpp in the native Level Editor.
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
