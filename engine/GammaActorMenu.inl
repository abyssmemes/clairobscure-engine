// Included in ui/UIActorMenuInitialize.cpp. Anomaly describes equipment slots
// as inventory_slot_wnd/slot in slot order. AXR has a named window for each.
// Slots 1-13 have the same numbers in both engines.
namespace GammaActorMenu {
struct Slot { LPCSTR name; u8 index; LPCSTR child; };
static const Slot slots[] = {
    {"dragdrop_knife", KNIFE_SLOT, "slot_dragdrop"}, {"knife_slot_highlight", KNIFE_SLOT, "slot_highlight"}, {"progess_bar_knife", KNIFE_SLOT, "slot_progress"},
    {"dragdrop_inv_slot1", INV_SLOT_2, "slot_dragdrop"}, {"inv_slot2_highlight", INV_SLOT_2, "slot_highlight"}, {"progess_bar_weapon1", INV_SLOT_2, "slot_progress"},
    {"dragdrop_inv_slot2", INV_SLOT_3, "slot_dragdrop"}, {"inv_slot3_highlight", INV_SLOT_3, "slot_highlight"}, {"progess_bar_weapon2", INV_SLOT_3, "slot_progress"},
    {"dragdrop_binocular", BINOCULAR_SLOT, "slot_dragdrop"}, {"binocular_slot_highlight", BINOCULAR_SLOT, "slot_highlight"},
    {"dragdrop_outfit", OUTFIT_SLOT, "slot_dragdrop"}, {"outfit_slot_highlight", OUTFIT_SLOT, "slot_highlight"}, {"progess_bar_outfit", OUTFIT_SLOT, "slot_progress"},
    {"dragdrop_pda", PDA_SLOT, "slot_dragdrop"}, {"pda_slot_highlight", PDA_SLOT, "slot_highlight"},
    {"dragdrop_detector", DETECTOR_SLOT, "slot_dragdrop"}, {"detector_slot_highlight", DETECTOR_SLOT, "slot_highlight"},
    {"dragdrop_torch", TORCH_SLOT, "slot_dragdrop"}, {"torch_slot_highlight", TORCH_SLOT, "slot_highlight"},
    {"dragdrop_helmet", HELMET_SLOT, "slot_dragdrop"}, {"helmet_slot_highlight", HELMET_SLOT, "slot_highlight"}, {"progess_bar_helmet", HELMET_SLOT, "slot_progress"},
    {"dragdrop_backpack", BACKPACK_SLOT, "slot_dragdrop"}, {"backpack_slot_highlight", BACKPACK_SLOT, "slot_highlight"},
};
template <typename Create>
static auto make(CUIXml& xml, LPCSTR name, CUIWindow* parent, Create create) -> decltype(create(name))
{
    XML_NODE* list = xml.NavigateToNode("inventory_slot_wnd", 0);
    if (!list || xml.NavigateToNode(name, 0)) return create(name);
    for (const Slot& slot : slots) {
        if (xr_strcmp(slot.name, name)) continue;
        XML_NODE* root = xml.GetLocalRoot();
        xml.SetLocalRoot(list);
        XML_NODE* node = xml.NavigateToNode("slot", slot.index - 1);
        R_ASSERT3(node, "Missing equipment slot in actor_menu.xml", name);
        xml.SetLocalRoot(node);
        auto* window = create(slot.child);
        xml.SetLocalRoot(root);
        return window;
    }
    return create(name);
}
}
