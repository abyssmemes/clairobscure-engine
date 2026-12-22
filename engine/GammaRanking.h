#pragma once
// CoC ranking list on the PDA page used by Anomaly. Rows come from pda.script.
class CUIXml; class CUIStatic; class CUITextWnd; class UIHint; class CUIScrollView; class CUIFrameWindow;
class GammaRankingRow : public CUIWindow {
    CUIScrollView* list;
    CUITextWnd* name = nullptr;
    CUITextWnd* descr = nullptr;
    CUIStatic* icon = nullptr;
    UIHint* hint = nullptr;
    u8 index = 0;
    bool attached() const;
public:
    explicit GammaRankingRow(CUIScrollView* parent) : list(parent) {}
    virtual ~GammaRankingRow();
    void init(CUIXml& xml, u8 row, LPCSTR node);
    virtual void Update();
    virtual void DrawHint();
    virtual void Reset();
};
struct GammaRanking {
    CUIScrollView* list = nullptr;
    CUIScrollView* actorList = nullptr;
    xr_vector<GammaRankingRow*> rows; // the last row belongs to the player
    ~GammaRanking();
};
