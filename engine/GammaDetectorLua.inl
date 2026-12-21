#include "Actor.h"
#include "inventory.h"
#include "CustomDetector.h"

namespace GammaDetectorLua {
static CCustomDetector* equipped(CScriptGameObject* self)
{
    auto* owner=smart_cast<CActor*>(&self->object());
    if(!owner || owner!=Actor())return nullptr;
    return smart_cast<CCustomDetector*>(owner->inventory().ItemFromSlot(DETECTOR_SLOT));
}
static void show(CScriptGameObject* self,bool fast)
{
    if(auto* detector=equipped(self))detector->ShowDetector(fast);
}
static void hide(CScriptGameObject* self,bool fast)
{
    if(auto* detector=equipped(self))detector->HideDetector(fast);
}
static void forceHide(CScriptGameObject* self)
{
    if(auto* detector=equipped(self))detector->FinishHide(true);
}
}
