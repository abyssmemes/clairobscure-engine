// Included in ui/UIRankingWnd.cpp. Port of Monolith's CoC ranking page.
#include "UIHint.h"
#include "UIStatic.h"
#include "UICursor.h"

static LPCSTR GammaRankingText(LPCSTR function, u8 index)
{
    luabind::functor<LPCSTR> call;
    if (!ai().script_engine().functor(function, call)) return "";
    const LPCSTR text = call(index);
    return text ? text : "";
}
GammaRankingRow::~GammaRankingRow()
{
    if (attached()) list->RemoveWindow(this);
    xr_delete(hint);
}
GammaRanking::~GammaRanking() { delete_data(rows); }

bool GammaRankingRow::attached() const
{
    const auto& items = list->Items();
    return std::find(items.begin(), items.end(), this) != items.end();
}
void GammaRankingRow::init(CUIXml& xml, u8 row, LPCSTR node)
{
    CUIXmlInit::InitWindow(xml, node, 0, this);
    XML_NODE* root = xml.GetLocalRoot();
    xml.SetLocalRoot(xml.NavigateToNode(node, 0));
    index = row;
    name = UIHelper::CreateTextWnd(xml, "name", this);
    descr = UIHelper::CreateTextWnd(xml, "descr", this);
    icon = UIHelper::CreateStatic(xml, "icon", this);
    hint = UIHelper::CreateHint(xml, "hint_wnd");
    xml.SetLocalRoot(root);
    for (CUITextWnd* text : {name, descr}) {
        text->TextItemControl().SetColoringMode(true);
        text->TextItemControl().SetUseNewLineMode(true);
    }
    Show(false);
}
void GammaRankingRow::Update()
{
    luabind::functor<bool> visible;
    if (!ai().script_engine().functor("pda.coc_rankings_can_show", visible)) return;
    const bool show = visible(index), present = attached();
    if (show == present) return;
    if (!show) {
        list->RemoveWindow(this);
        Show(false);
        return;
    }
    name->SetText(GammaRankingText("pda.coc_rankings_set_name", index));
    descr->SetText(GammaRankingText("pda.coc_rankings_set_description", index));
    descr->AdjustHeightToText();
    const float height = descr->GetWndSize().y + 30.f;
    if (height > GetWndSize().y) SetWndSize(Fvector2().set(GetWndSize().x, height));
    hint->set_text(CStringTable().translate(GammaRankingText("pda.coc_rankings_set_hint", index)).c_str());
    const LPCSTR texture = GammaRankingText("pda.coc_rankings_set_icon", index);
    if (*texture) icon->InitTexture(texture);
    list->AddWindow(this, false);
    Show(true);
}
void GammaRankingRow::DrawHint()
{
    Frect area;
    GetAbsoluteRect(area);
    if (area.in(UI().GetUICursor().GetCursorPosition())) hint->Draw();
}
void GammaRankingRow::Reset()
{
    if (attached()) {
        list->RemoveWindow(this);
        Show(false);
    }
    CUIWindow::Reset();
}

bool CUIRankingWnd::GammaInit()
{
    if (!FS.path_exist("$gre_gamma$")) return false;
    CUIXml xml;
    xml.Load(CONFIG_PATH, UI_PATH, PDA_RANKING_XML);
    CUIXmlInit::InitWindow(xml, "main_wnd", 0, this);
    m_delay = u32(xml.ReadAttribInt("main_wnd", 0, "delay", 3000));
    m_background = UIHelper::CreateFrameWindow(xml, "background", this);
    m_down_background = UIHelper::CreateFrameWindow(xml, "down_background", this);

    XML_NODE* root = xml.GetLocalRoot();
    XML_NODE* stats = xml.NavigateToNode("stat_info", 0);
    xml.SetLocalRoot(stats);
    m_stat_count = u32(xml.GetNodesNum(stats, "stat"));
    R_ASSERT2(m_stat_count <= max_stat_info, "Too many rows in pda_ranking.xml");
    const u32 color = CUIXmlInit::GetColor(xml, "value", 0, 0xffffffff);
    for (u32 i = 0; i < m_stat_count; ++i) {
        for (CUITextWnd** text : {&m_stat_caption[i], &m_stat_info[i]}) {
            *text = xr_new<CUITextWnd>();
            AttachChild(*text);
            (*text)->SetAutoDelete(true);
            CUIXmlInit::InitTextWnd(xml, "stat", i, *text);
        }
        m_stat_caption[i]->AdjustWidthToText();
        m_stat_info[i]->SetTextColor(color);
        m_stat_info[i]->TextItemControl().SetColoringMode(true);
        Fvector2 pos = m_stat_caption[i]->GetWndPos();
        pos.x += m_stat_caption[i]->GetWndSize().x + 5.f;
        m_stat_info[i]->SetWndPos(pos);
    }
    xml.SetLocalRoot(root);

    const auto scroll = [&](LPCSTR node, LPCSTR title) {
        auto* view = xr_new<CUIScrollView>();
        CUIXmlInit::InitScrollView(xml, node, 0, view);
        view->SetAutoDelete(true);
        AttachChild(view);
        view->SetWindowName(title);
        return view;
    };
    m_achievements_background = UIHelper::CreateFrameWindow(xml, "achievements_background", this);
    m_achievements = scroll("achievements_wnd", "achievements_list");
    for (const auto& item : pSettings->r_section("achievements").Data) add_achievement(xml, item.first);

    m_coc = xr_new<GammaRanking>();
    UIHelper::CreateFrameWindow(xml, "coc_ranking_background", this);
    m_coc->list = scroll("coc_ranking_wnd", "coc_ranking_list");
    u8 count = 50;
    luabind::functor<int> size;
    if (ai().script_engine().functor("pda.get_rankings_array_size", size)) {
        const int rows = size();
        count = u8(clampr(rows, 0, 254));
    }
    for (u32 i = 1; i <= count; ++i) {
        m_coc->rows.push_back(xr_new<GammaRankingRow>(m_coc->list));
        m_coc->rows.back()->init(xml, u8(i), "coc_ranking_itm");
    }
    m_coc->actorList = scroll("coc_ranking_wnd_actor", "coc_ranking_list_actor");
    m_coc->rows.push_back(xr_new<GammaRankingRow>(m_coc->actorList));
    m_coc->rows.back()->init(xml, u8(count + 1), "coc_ranking_itm_actor");
    xml.SetLocalRoot(root);
    return true;
}
void CUIRankingWnd::GammaUpdate()
{
    for (auto* achievement : m_achieves_vec) achievement->Update();
    for (auto* row : m_coc->rows) row->Update();
    luabind::functor<LPCSTR> value;
    if (!ai().script_engine().functor("pda.get_stat", value)) return;
    for (u32 i = 0; i < m_stat_count; ++i) {
        const LPCSTR text = value(i);
        m_stat_info[i]->SetTextColor(color_rgba(170, 170, 170, 255));
        m_stat_info[i]->SetTextST(text ? text : "");
    }
}
