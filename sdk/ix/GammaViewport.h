#pragma once

namespace GammaSDK {
// Control overlays at draw time. Leave layer visibility and export flags intact.
extern ECORE_API bool allHelpers;
inline bool spawnHelpers() {
    return allHelpers || LTools->GetTarget()==OBJCLASS_SPAWNPOINT;
}
inline bool drawLayer(ObjClassID layer) {
    if (allHelpers || LTools->GetTarget()==layer) return true;
    switch (layer) {
    case OBJCLASS_SECTOR:
    case OBJCLASS_PORTAL:
    case OBJCLASS_AIMAP:
    case OBJCLASS_SOUND_ENV:
    case OBJCLASS_SOUND_SRC:
    case OBJCLASS_WAY:
    case OBJCLASS_SHAPE:
    case OBJCLASS_FOG_VOL:
        return false;
    default: return true;
    }
}
}
