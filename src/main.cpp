#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <algorithm>
#include <functional>
#include <string>
#include <vector>
#include <cmath>
using std::min; using std::max;
#include <gdiplus.h>
#include "WebView2.h"
using namespace Gdiplus;

// ---------- COM callback helper ----------
template<class H, class A, class B>
class Cb : public H {
    ULONG m_ref = 1;
    std::function<HRESULT(A, B)> m_fn;
public:
    explicit Cb(std::function<HRESULT(A, B)> fn) : m_fn(std::move(fn)) {}
    ULONG   STDMETHODCALLTYPE AddRef()  override { return ++m_ref; }
    ULONG   STDMETHODCALLTYPE Release() override { ULONG n = --m_ref; if (!n) delete this; return n; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** p) override { *p = this; AddRef(); return S_OK; }
    HRESULT STDMETHODCALLTYPE Invoke(A a, B b) override { return m_fn(a, b); }
};
using EnvCb   = Cb<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, HRESULT, ICoreWebView2Environment*>;
using CtrlCb  = Cb<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller*>;
using SrcCb   = Cb<ICoreWebView2SourceChangedEventHandler, ICoreWebView2*, ICoreWebView2SourceChangedEventArgs*>;
using TitleCb = Cb<ICoreWebView2DocumentTitleChangedEventHandler, ICoreWebView2*, IUnknown*>;
using NewWinCb= Cb<ICoreWebView2NewWindowRequestedEventHandler, ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs*>;
using NavStartCb = Cb<ICoreWebView2NavigationStartingEventHandler, ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs*>;
using NavDoneCb  = Cb<ICoreWebView2NavigationCompletedEventHandler, ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*>;
using AccCb   = Cb<ICoreWebView2AcceleratorKeyPressedEventHandler, ICoreWebView2Controller*, ICoreWebView2AcceleratorKeyPressedEventArgs*>;

// ---------- State ----------
enum { H_NONE, H_CLOSE, H_MIN, H_MAX, H_SIDEBAR, H_BACK, H_FWD, H_SHARE, H_NEWTAB,
       H_OVERVIEW, H_PILL, H_RELOAD, H_TAB, H_TABCLOSE };
struct Hit {
    int id = H_NONE, idx = -1;
    bool operator==(const Hit& o) const { return id == o.id && idx == o.idx; }
    bool operator!=(const Hit& o) const { return !(*this == o); }
};
struct Tab {
    ICoreWebView2Controller* ctrl = nullptr;
    ICoreWebView2* wv = nullptr;
    std::wstring title, url;
    bool loading = false, dead = false;
};

static HWND g_hwnd = nullptr, g_edit = nullptr;
static int  g_dpi = 96;
static bool g_active = true, g_editing = false;
static HFONT  g_editFont = nullptr;
static HBRUSH g_white = nullptr;
static ICoreWebView2Environment* g_env = nullptr;
static std::vector<Tab*> g_tabs;
static int g_cur = -1;
static Hit g_hover;

static int   S(int v)   { return MulDiv(v, g_dpi, 96); }
static float F(float v) { return v * g_dpi / 96.f; }
static Tab*  Cur()      { return (g_cur >= 0 && g_cur < (int)g_tabs.size()) ? g_tabs[g_cur] : nullptr; }
static int   ChromeH()  { return S(52) + (g_tabs.size() > 1 ? S(30) : 0); }
static int   CW()       { RECT r; GetClientRect(g_hwnd, &r); return r.right; }
static void  Redraw()   { if (g_hwnd) { RECT r = {0, 0, 20000, S(90)}; InvalidateRect(g_hwnd, &r, FALSE); } }

static std::wstring DisplayText(const std::wstring& u) {
    if (u.empty() || u == L"about:blank") return L"";
    size_t p = u.find(L"://");
    std::wstring s = (p == std::wstring::npos) ? u : u.substr(p + 3);
    size_t e = s.find_first_of(L"/?#");
    if (e != std::wstring::npos) s = s.substr(0, e);
    if (s.rfind(L"www.", 0) == 0) s = s.substr(4);
    return s;
}

// ---------- Geometry ----------
static POINT BtnPos(int id, int w) {
    int y = S(26);
    switch (id) {
    case H_CLOSE:    return POINT{S(20), y};
    case H_MIN:      return POINT{S(40), y};
    case H_MAX:      return POINT{S(60), y};
    case H_SIDEBAR:  return POINT{S(104), y};
    case H_BACK:     return POINT{S(146), y};
    case H_FWD:      return POINT{S(178), y};
    case H_SHARE:    return POINT{w - S(100), y};
    case H_NEWTAB:   return POINT{w - S(64), y};
    case H_OVERVIEW: return POINT{w - S(28), y};
    }
    return POINT{0, 0};
}
static RECT PillRect(int w) {
    int left = S(200), right = w - S(140);
    int pw = std::min(right - left, S(620));
    if (pw < S(120)) pw = S(120);
    int x = std::max(left, (w - pw) / 2);
    return RECT{x, S(11), x + pw, S(41)};
}
static bool Near(int x, int y, POINT c, int r) { int dx = x - c.x, dy = y - c.y; return dx*dx + dy*dy <= r*r; }

static Hit HitTest(int x, int y) {
    int w = CW(); Hit h;
    int ids[] = {H_CLOSE, H_MIN, H_MAX, H_SIDEBAR, H_BACK, H_FWD, H_SHARE, H_NEWTAB, H_OVERVIEW};
    for (int id : ids)
        if (Near(x, y, BtnPos(id, w), id <= H_MAX ? S(8) : S(14))) { h.id = id; return h; }
    RECT p = PillRect(w);
    if (!g_editing && Near(x, y, POINT{p.right - S(18), S(26)}, S(12))) { h.id = H_RELOAD; return h; }
    if (x >= p.left && x < p.right && y >= p.top && y < p.bottom) { h.id = H_PILL; return h; }
    if (g_tabs.size() > 1 && y >= S(52) && y < S(82)) {
        int n = (int)g_tabs.size(), tw = w / n;
        int i = std::min(x / tw, n - 1);
        h.idx = i; h.id = H_TAB;
        if (Near(x, y, POINT{i * tw + S(16), S(67)}, S(9))) h.id = H_TABCLOSE;
    }
    return h;
}

// ---------- Tab / page logic ----------
static void UpdateBounds() {
    if (!g_hwnd) return;
    RECT rc; GetClientRect(g_hwnd, &rc);
    int e = IsZoomed(g_hwnd) ? 0 : S(3);   // thin margin keeps window edges grabbable
    rc.top = ChromeH(); rc.left += e; rc.right -= e; rc.bottom -= e;
    for (Tab* t : g_tabs) if (t->ctrl) t->ctrl->put_Bounds(rc);
}
static void UpdateTitle() {
    Tab* t = Cur();
    std::wstring s = (t && !t->title.empty()) ? t->title + L" \u2014 Safari" : L"Safari";
    SetWindowText(g_hwnd, s.c_str());
}
static void FocusPage() {
    Tab* t = Cur();
    if (t && t->ctrl) t->ctrl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
}
static void PlaceEdit() {
    RECT p = PillRect(CW()); int eh = S(19);
    SetWindowPos(g_edit, nullptr, p.left + S(14), p.top + (p.bottom - p.top - eh) / 2,
                 p.right - p.left - S(28), eh, SWP_NOZORDER | SWP_NOACTIVATE);
}
static void BeginEdit(bool blank) {
    Tab* t = Cur();
    std::wstring s = (blank || !t || t->url == L"about:blank") ? L"" : t->url;
    g_editing = true;
    SetWindowText(g_edit, s.c_str());
    PlaceEdit();
    ShowWindow(g_edit, SW_SHOW);
    SetFocus(g_edit);
    SendMessage(g_edit, EM_SETSEL, 0, -1);
    Redraw();
}
static void EndEdit() {
    if (!g_editing) return;
    g_editing = false;
    ShowWindow(g_edit, SW_HIDE);
    Redraw();
}
static std::wstring UrlEncode(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string u(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, &u[0], n, nullptr, nullptr);
    const char* hx = "0123456789ABCDEF";
    std::wstring o;
    for (unsigned char c : u) {
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            c == '-' || c == '_' || c == '.' || c == '~') o += (wchar_t)c;
        else if (c == ' ') o += L'+';
        else { o += L'%'; o += (wchar_t)hx[c >> 4]; o += (wchar_t)hx[c & 15]; }
    }
    return o;
}
static void NavigateTo(std::wstring s) {
    size_t a = s.find_first_not_of(L" \t\r\n");
    if (a == std::wstring::npos) return;
    s = s.substr(a, s.find_last_not_of(L" \t\r\n") - a + 1);
    std::wstring url;
    bool hasScheme = s.find(L"://") != std::wstring::npos || s.rfind(L"about:", 0) == 0 || s.rfind(L"data:", 0) == 0;
    bool local = s.rfind(L"localhost", 0) == 0;
    bool hostLike = s.find(L' ') == std::wstring::npos && (s.find(L'.') != std::wstring::npos || local);
    if (hasScheme) url = s;
    else if (hostLike) url = (local ? L"http://" : L"https://") + s;
    else url = L"https://www.google.com/search?q=" + UrlEncode(s);
    Tab* t = Cur();
    if (t && t->wv) t->wv->Navigate(url.c_str());
}

static void CreateTab(const std::wstring& url) {
    if (!g_env) return;
    Tab* t = new Tab;
    t->url = url;
    t->title = (url == L"about:blank") ? L"Start Page" : DisplayText(url);
    if (Tab* c = Cur()) if (c->ctrl) c->ctrl->put_IsVisible(FALSE);
    g_tabs.push_back(t);
    g_cur = (int)g_tabs.size() - 1;
    UpdateBounds(); UpdateTitle(); Redraw();

    g_env->CreateCoreWebView2Controller(g_hwnd, new CtrlCb([t](HRESULT hr, ICoreWebView2Controller* c) -> HRESULT {
        if (t->dead) { if (SUCCEEDED(hr) && c) c->Close(); delete t; return S_OK; }
        if (FAILED(hr) || !c) { MessageBox(g_hwnd, L"Could not create web view.", L"Safari", MB_OK); return hr; }
        t->ctrl = c; c->AddRef();
        c->get_CoreWebView2(&t->wv);
        c->put_IsVisible(Cur() == t ? TRUE : FALSE);
        UpdateBounds();

        EventRegistrationToken tok;
        t->wv->add_SourceChanged(new SrcCb([t](ICoreWebView2* s, ICoreWebView2SourceChangedEventArgs*) -> HRESULT {
            LPWSTR u = nullptr;
            if (SUCCEEDED(s->get_Source(&u)) && u) { t->url = u; CoTaskMemFree(u); }
            Redraw(); return S_OK;
        }), &tok);
        t->wv->add_DocumentTitleChanged(new TitleCb([t](ICoreWebView2* s, IUnknown*) -> HRESULT {
            LPWSTR u = nullptr;
            if (SUCCEEDED(s->get_DocumentTitle(&u)) && u) { t->title = u; CoTaskMemFree(u); }
            if (Cur() == t) UpdateTitle();
            Redraw(); return S_OK;
        }), &tok);
        t->wv->add_NavigationStarting(new NavStartCb([t](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs*) -> HRESULT {
            t->loading = true; Redraw(); return S_OK;
        }), &tok);
        t->wv->add_NavigationCompleted(new NavDoneCb([t](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*) -> HRESULT {
            t->loading = false; Redraw(); return S_OK;
        }), &tok);
        t->wv->add_NewWindowRequested(new NewWinCb([](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* a) -> HRESULT {
            LPWSTR u = nullptr;
            a->put_Handled(TRUE);
            if (SUCCEEDED(a->get_Uri(&u)) && u) {
                PostMessage(g_hwnd, WM_APP + 2, 0, (LPARAM)new std::wstring(u));
                CoTaskMemFree(u);
            }
            return S_OK;
        }), &tok);
        c->add_AcceleratorKeyPressed(new AccCb([](ICoreWebView2Controller*, ICoreWebView2AcceleratorKeyPressedEventArgs* a) -> HRESULT {
            COREWEBVIEW2_KEY_EVENT_KIND k; UINT vk = 0;
            a->get_KeyEventKind(&k); a->get_VirtualKey(&vk);
            if ((k == COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN || k == COREWEBVIEW2_KEY_EVENT_KIND_SYSTEM_KEY_DOWN) &&
                (GetKeyState(VK_CONTROL) & 0x8000) && (vk == 'T' || vk == 'W' || vk == 'L' || vk == 'R')) {
                PostMessage(g_hwnd, WM_APP + 1, vk, 0);
                a->put_Handled(TRUE);
            }
            return S_OK;
        }), &tok);

        t->wv->Navigate(t->url.c_str());
        return S_OK;
    }));
}

static void SwitchTab(int i) {
    if (i < 0 || i >= (int)g_tabs.size() || i == g_cur) return;
    if (Tab* c = Cur()) if (c->ctrl) c->ctrl->put_IsVisible(FALSE);
    g_cur = i;
    Tab* n = Cur();
    if (n->ctrl) n->ctrl->put_IsVisible(TRUE);
    EndEdit(); UpdateBounds(); UpdateTitle(); FocusPage(); Redraw();
}
static void CloseTab(int i) {
    if (i < 0 || i >= (int)g_tabs.size()) return;
    Tab* t = g_tabs[i];
    g_tabs.erase(g_tabs.begin() + i);
    if (t->ctrl) {
        t->ctrl->Close();
        if (t->wv) t->wv->Release();
        t->ctrl->Release();
        delete t;
    } else t->dead = true;
    if (g_tabs.empty()) { g_cur = -1; DestroyWindow(g_hwnd); return; }
    if (i < g_cur) g_cur--;
    else if (g_cur >= (int)g_tabs.size()) g_cur = (int)g_tabs.size() - 1;
    Tab* n = Cur();
    if (n->ctrl) n->ctrl->put_IsVisible(TRUE);
    EndEdit(); UpdateBounds(); UpdateTitle(); FocusPage(); Redraw();
}

// ---------- Drawing ----------
static void RRect(GraphicsPath& p, float x, float y, float w, float h, float r) {
    float d = r * 2;
    p.AddArc(x, y, d, d, 180.f, 90.f);
    p.AddArc(x + w - d, y, d, d, 270.f, 90.f);
    p.AddArc(x + w - d, y + h - d, d, d, 0.f, 90.f);
    p.AddArc(x, y + h - d, d, d, 90.f, 90.f);
    p.CloseFigure();
}
static void RoundPen(Pen& p) { p.SetLineCap(LineCapRound, LineCapRound, DashCapRound); p.SetLineJoin(LineJoinRound); }

static void DrawChrome(Graphics& g, int w) {
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);

    int tb = S(52), ch = ChromeH();
    bool multi = g_tabs.size() > 1;
    Color tbC = g_active ? Color(238, 236, 238) : Color(246, 245, 246);
    Color ic  = g_active ? Color(96, 96, 102)   : Color(172, 172, 178);
    Color dis = g_active ? Color(190, 190, 196) : Color(208, 208, 212);
    { SolidBrush b(tbC); g.FillRectangle(&b, 0, 0, w, tb); }
    if (multi) { SolidBrush b(g_active ? Color(222, 220, 222) : Color(236, 235, 236)); g.FillRectangle(&b, 0, tb, w, ch - tb); }
    { Pen ln(Color(198, 196, 198), 1.f);
      g.DrawLine(&ln, 0.f, (float)ch - 0.5f, (float)w, (float)ch - 0.5f);
      if (multi) g.DrawLine(&ln, 0.f, (float)tb - 0.5f, (float)w, (float)tb - 0.5f); }

    auto hover = [&](int id) {
        if (g_hover.id != id) return;
        POINT c = BtnPos(id, w);
        GraphicsPath p; RRect(p, c.x - F(15), c.y - F(13), F(30), F(26), F(6));
        SolidBrush hb(Color(20, 0, 0, 0)); g.FillPath(&hb, &p);
    };

    // traffic lights
    {
        struct TL { int id; Color f, e, glyph; };
        TL tl[3] = {
            {H_CLOSE, Color(255, 95, 87),  Color(224, 68, 62),  Color(110, 15, 10)},
            {H_MIN,   Color(254, 188, 46), Color(222, 161, 35), Color(110, 70, 0)},
            {H_MAX,   Color(40, 200, 64),  Color(27, 172, 46),  Color(10, 80, 15)}};
        bool grp = g_hover.id >= H_CLOSE && g_hover.id <= H_MAX;
        for (auto& t : tl) {
            POINT c = BtnPos(t.id, w); float r = F(6);
            SolidBrush fb(g_active ? t.f : Color(206, 204, 206));
            Pen ep(g_active ? t.e : Color(190, 188, 190), 1.f);
            g.FillEllipse(&fb, c.x - r, c.y - r, r * 2, r * 2);
            g.DrawEllipse(&ep, c.x - r, c.y - r, r * 2, r * 2);
            if (grp && g_active) {
                Pen gp(t.glyph, F(1.4f)); RoundPen(gp); float k = F(3.f);
                if (t.id == H_CLOSE) { g.DrawLine(&gp, c.x - k, c.y - k, c.x + k, c.y + k); g.DrawLine(&gp, c.x - k, c.y + k, c.x + k, c.y - k); }
                else if (t.id == H_MIN) g.DrawLine(&gp, c.x - F(3.5f), (float)c.y, c.x + F(3.5f), (float)c.y);
                else {
                    SolidBrush gb(t.glyph);
                    PointF a[3] = {{c.x - F(3.2f), c.y + F(3.2f)}, {c.x - F(3.2f), c.y - F(1.f)}, {c.x + F(1.f), c.y + F(3.2f)}};
                    PointF b[3] = {{c.x + F(3.2f), c.y - F(3.2f)}, {c.x + F(3.2f), c.y + F(1.f)}, {c.x - F(1.f), c.y - F(3.2f)}};
                    g.FillPolygon(&gb, a, 3); g.FillPolygon(&gb, b, 3);
                }
            }
        }
    }

    Tab* ct = Cur();
    BOOL cb = FALSE, cf = FALSE;
    if (ct && ct->wv) { ct->wv->get_CanGoBack(&cb); ct->wv->get_CanGoForward(&cf); }

    // sidebar
    { hover(H_SIDEBAR); POINT c = BtnPos(H_SIDEBAR, w); Pen p(ic, F(1.5f));
      GraphicsPath rp; RRect(rp, c.x - F(9), c.y - F(7), F(18), F(14), F(3)); g.DrawPath(&p, &rp);
      g.DrawLine(&p, c.x - F(3), c.y - F(7), c.x - F(3), c.y + F(7)); }
    // back / forward
    { hover(H_BACK); POINT c = BtnPos(H_BACK, w); Pen p(cb ? ic : dis, F(2.f)); RoundPen(p);
      PointF pts[3] = {{c.x + F(3.5f), c.y - F(7)}, {c.x - F(3.5f), (float)c.y}, {c.x + F(3.5f), c.y + F(7)}};
      g.DrawLines(&p, pts, 3); }
    { hover(H_FWD); POINT c = BtnPos(H_FWD, w); Pen p(cf ? ic : dis, F(2.f)); RoundPen(p);
      PointF pts[3] = {{c.x - F(3.5f), c.y - F(7)}, {c.x + F(3.5f), (float)c.y}, {c.x - F(3.5f), c.y + F(7)}};
      g.DrawLines(&p, pts, 3); }
    // share
    { hover(H_SHARE); POINT c = BtnPos(H_SHARE, w); Pen p(ic, F(1.5f)); RoundPen(p);
      g.DrawLine(&p, (float)c.x, c.y - F(8.5f), (float)c.x, c.y + F(2.5f));
      PointF ar[3] = {{c.x - F(3.5f), c.y - F(5.f)}, {(float)c.x, c.y - F(8.8f)}, {c.x + F(3.5f), c.y - F(5.f)}};
      g.DrawLines(&p, ar, 3);
      PointF bx[6] = {{c.x - F(3.5f), c.y - F(2.f)}, {c.x - F(6.f), c.y - F(2.f)}, {c.x - F(6.f), c.y + F(7.f)},
                      {c.x + F(6.f), c.y + F(7.f)}, {c.x + F(6.f), c.y - F(2.f)}, {c.x + F(3.5f), c.y - F(2.f)}};
      g.DrawLines(&p, bx, 6); }
    // new tab
    { hover(H_NEWTAB); POINT c = BtnPos(H_NEWTAB, w); Pen p(ic, F(1.6f)); RoundPen(p);
      g.DrawLine(&p, c.x - F(6), (float)c.y, c.x + F(6), (float)c.y);
      g.DrawLine(&p, (float)c.x, c.y - F(6), (float)c.x, c.y + F(6)); }
    // tab overview
    { hover(H_OVERVIEW); POINT c = BtnPos(H_OVERVIEW, w); Pen p(ic, F(1.4f));
      GraphicsPath b1, b2; RRect(b1, c.x - F(3), c.y - F(8), F(11), F(11), F(2.f)); RRect(b2, c.x - F(8), c.y - F(3), F(11), F(11), F(2.f));
      g.DrawPath(&p, &b1); SolidBrush fb(tbC); g.FillPath(&fb, &b2); g.DrawPath(&p, &b2); }

    // address pill
    {
        RECT pr = PillRect(w);
        float px = (float)pr.left, py = (float)pr.top, pw = (float)(pr.right - pr.left), ph = (float)(pr.bottom - pr.top);
        float cy = (float)S(26);
        bool hv = (g_hover.id == H_PILL || g_hover.id == H_RELOAD);
        Color pc = g_editing ? Color(255, 255, 255) : !g_active ? Color(234, 233, 234) : hv ? Color(212, 210, 212) : Color(222, 220, 222);
        GraphicsPath pp; RRect(pp, px, py, pw, ph, F(7));
        SolidBrush pb(pc); g.FillPath(&pb, &pp);
        if (g_editing) { Pen ring(Color(170, 40, 140, 255), F(3.f)); g.DrawPath(&ring, &pp); }
        else {
            FontFamily ff(L"Segoe UI");
            Font fAddr(&ff, F(13.5f), FontStyleRegular, UnitPixel);
            std::wstring url = ct ? ct->url : L"";
            std::wstring txt = DisplayText(url);
            bool blank = txt.empty();
            if (blank) txt = L"Search or enter website name";
            bool secure = url.rfind(L"https://", 0) == 0;
            Color tc = blank ? Color(128, 128, 134) : Color(48, 48, 54);
            RectF m; g.MeasureString(txt.c_str(), -1, &fAddr, PointF(0.f, 0.f), &m);
            float maxW = pw - F(80), textW = std::min(m.Width, maxW);
            float lockW = (secure && !blank) ? F(15) : 0.f;
            float sx = px + (pw - (lockW + textW)) / 2;
            if (lockW > 0) {
                SolidBrush lb(tc); GraphicsPath bp; RRect(bp, sx, cy - F(1.5f), F(9), F(7), F(1.5f)); g.FillPath(&lb, &bp);
                Pen lp(tc, F(1.3f)); g.DrawArc(&lp, sx + F(1.5f), cy - F(6.5f), F(6), F(9), 180.f, 180.f);
            }
            StringFormat sf; sf.SetAlignment(StringAlignmentNear); sf.SetLineAlignment(StringAlignmentCenter);
            sf.SetTrimming(StringTrimmingEllipsisCharacter); sf.SetFormatFlags(StringFormatFlagsNoWrap);
            SolidBrush tbr(tc);
            g.DrawString(txt.c_str(), -1, &fAddr, RectF(sx + lockW, py, textW + F(6), ph), &sf, &tbr);

            // reload / stop
            POINT rc = {pr.right - S(18), S(26)};
            Pen rp(ic, F(1.5f)); RoundPen(rp);
            if (ct && ct->loading) {
                float k = F(4.f);
                g.DrawLine(&rp, rc.x - k, rc.y - k, rc.x + k, rc.y + k);
                g.DrawLine(&rp, rc.x - k, rc.y + k, rc.x + k, rc.y - k);
            } else {
                float r = F(5.5f);
                g.DrawArc(&rp, rc.x - r, rc.y - r, r * 2, r * 2, -50.f, 290.f);
                float th = 240.f * 3.14159265f / 180.f;
                PointF e(rc.x + r * cosf(th), rc.y + r * sinf(th));
                PointF tg(-sinf(th), cosf(th)), nm(cosf(th), sinf(th));
                PointF tri[3] = {{e.X + tg.X * F(3.8f), e.Y + tg.Y * F(3.8f)},
                                 {e.X + nm.X * F(3.2f), e.Y + nm.Y * F(3.2f)},
                                 {e.X - nm.X * F(3.2f), e.Y - nm.Y * F(3.2f)}};
                SolidBrush ab(ic); g.FillPolygon(&ab, tri, 3);
            }
        }
    }

    // tab bar
    if (multi) {
        FontFamily ff(L"Segoe UI");
        Font fTab(&ff, F(12.5f), FontStyleRegular, UnitPixel);
        StringFormat sf; sf.SetAlignment(StringAlignmentCenter); sf.SetLineAlignment(StringAlignmentCenter);
        sf.SetTrimming(StringTrimmingEllipsisCharacter); sf.SetFormatFlags(StringFormatFlagsNoWrap);
        int n = (int)g_tabs.size(), tw = w / n;
        for (int i = 0; i < n; i++) {
            int x0 = i * tw, x1 = (i == n - 1) ? w : x0 + tw;
            bool sel = (i == g_cur);
            if (sel) { SolidBrush sb(g_active ? Color(246, 245, 246) : Color(250, 249, 250)); g.FillRectangle(&sb, x0, tb, x1 - x0, ch - tb - 1); }
            else if (i > 0 && i - 1 != g_cur) { Pen sp(Color(196, 194, 196), 1.f); g.DrawLine(&sp, (float)x0 + 0.5f, (float)tb + F(7), (float)x0 + 0.5f, (float)ch - F(7)); }
            std::wstring title = g_tabs[i]->title.empty() ? g_tabs[i]->url : g_tabs[i]->title;
            SolidBrush tbr(sel ? Color(40, 40, 46) : Color(112, 112, 118));
            g.DrawString(title.c_str(), -1, &fTab, RectF((float)x0 + F(28), (float)tb, (float)(x1 - x0) - F(56), (float)S(30)), &sf, &tbr);
            if (g_hover.idx == i && (g_hover.id == H_TAB || g_hover.id == H_TABCLOSE)) {
                float cx = (float)x0 + F(16), cyy = (float)tb + F(15);
                if (g_hover.id == H_TABCLOSE) { SolidBrush hb(Color(30, 0, 0, 0)); g.FillEllipse(&hb, cx - F(8), cyy - F(8), F(16), F(16)); }
                Pen xp(Color(90, 90, 96), F(1.4f)); RoundPen(xp); float k = F(3.2f);
                g.DrawLine(&xp, cx - k, cyy - k, cx + k, cyy + k);
                g.DrawLine(&xp, cx - k, cyy + k, cx + k, cyy - k);
            }
        }
    }
}

// ---------- Window procedure ----------
static void RunShortcut(UINT vk) {
    switch (vk) {
    case 'T': if (g_env) { CreateTab(L"about:blank"); BeginEdit(true); } break;
    case 'W': CloseTab(g_cur); break;
    case 'L': BeginEdit(false); break;
    case 'R': if (Cur() && Cur()->wv) Cur()->wv->Reload(); break;
    }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g_hwnd = hwnd;
        g_white = CreateSolidBrush(RGB(255, 255, 255));
        g_edit = CreateWindowEx(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd, (HMENU)1, nullptr, nullptr);
        g_editFont = CreateFont(-S(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        SendMessage(g_edit, WM_SETFONT, (WPARAM)g_editFont, TRUE);
        CreateCoreWebView2EnvironmentWithOptions(nullptr, nullptr, nullptr,
            new EnvCb([](HRESULT hr, ICoreWebView2Environment* e) -> HRESULT {
                if (FAILED(hr) || !e) { MessageBox(g_hwnd, L"WebView2 failed to start.\nIs the WebView2 Runtime installed?", L"Safari", MB_OK); return hr; }
                g_env = e; g_env->AddRef();
                CreateTab(L"https://www.apple.com");
                return S_OK;
            }));
        return 0;
    }
    case WM_NCCALCSIZE:
        if (wp) {
            NCCALCSIZE_PARAMS* p = (NCCALCSIZE_PARAMS*)lp;
            if (IsZoomed(hwnd)) {
                int fx = GetSystemMetrics(SM_CXFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                int fy = GetSystemMetrics(SM_CYFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                p->rgrc[0].left += fx; p->rgrc[0].right -= fx; p->rgrc[0].top += fy; p->rgrc[0].bottom -= fy;
            }
            return 0;
        }
        break;
    case WM_NCHITTEST: {
        POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        RECT wr; GetWindowRect(hwnd, &wr);
        if (!IsZoomed(hwnd)) {
            int b = S(6);
            bool L = pt.x < wr.left + b, R = pt.x >= wr.right - b, T = pt.y < wr.top + b, B = pt.y >= wr.bottom - b;
            if (T && L) return HTTOPLEFT;     if (T && R) return HTTOPRIGHT;
            if (B && L) return HTBOTTOMLEFT;  if (B && R) return HTBOTTOMRIGHT;
            if (L) return HTLEFT; if (R) return HTRIGHT; if (T) return HTTOP; if (B) return HTBOTTOM;
        }
        ScreenToClient(hwnd, &pt);
        Hit h = HitTest(pt.x, pt.y);
        if (pt.y < S(52) && h.id == H_NONE) return HTCAPTION;
        return HTCLIENT;
    }
    case WM_GETMINMAXINFO: {
        MINMAXINFO* m = (MINMAXINFO*)lp;
        m->ptMinTrackSize.x = S(640); m->ptMinTrackSize.y = S(360);
        return 0;
    }
    case WM_SIZE:
        UpdateBounds();
        if (g_editing) PlaceEdit();
        Redraw();
        return 0;
    case WM_ACTIVATE:
        g_active = LOWORD(wp) != WA_INACTIVE;
        Redraw();
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc; GetClientRect(hwnd, &rc);
        int w = rc.right, ch = ChromeH();
        if (w > 0 && ch > 0) {
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, w, ch);
            HGDIOBJ old = SelectObject(mem, bmp);
            { Graphics g(mem); DrawChrome(g, w); }
            BitBlt(hdc, 0, 0, w, ch, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem);
            RECT rest = {0, ch, w, rc.bottom};
            FillRect(hdc, &rest, g_white);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CTLCOLOREDIT:
        if ((HWND)lp == g_edit) {
            SetTextColor((HDC)wp, RGB(30, 30, 34));
            SetBkColor((HDC)wp, RGB(255, 255, 255));
            return (LRESULT)g_white;
        }
        break;
    case WM_COMMAND:
        if (HIWORD(wp) == EN_KILLFOCUS && (HWND)lp == g_edit) EndEdit();
        return 0;
    case WM_MOUSEMOVE: {
        Hit h = HitTest(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        if (h != g_hover) { g_hover = h; Redraw(); }
        TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&tme);
        return 0;
    }
    case WM_MOUSELEAVE:
        g_hover = Hit(); Redraw();
        return 0;
    case WM_LBUTTONDOWN: {
        Hit h = HitTest(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        if (h.id != H_PILL) SetFocus(hwnd);
        Tab* t = Cur();
        switch (h.id) {
        case H_CLOSE:   PostMessage(hwnd, WM_CLOSE, 0, 0); break;
        case H_MIN:     ShowWindow(hwnd, SW_MINIMIZE); break;
        case H_MAX:     ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE); break;
        case H_BACK:    if (t && t->wv) t->wv->GoBack(); break;
        case H_FWD:     if (t && t->wv) t->wv->GoForward(); break;
        case H_NEWTAB:  RunShortcut('T'); break;
        case H_PILL:    if (!g_editing) BeginEdit(false); break;
        case H_RELOAD:  if (t && t->wv) { if (t->loading) t->wv->Stop(); else t->wv->Reload(); } break;
        case H_TAB:     SwitchTab(h.idx); break;
        case H_TABCLOSE: CloseTab(h.idx); break;
        }
        g_hover = HitTest(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        Redraw();
        return 0;
    }
    case WM_APP + 1: RunShortcut((UINT)wp); return 0;
    case WM_APP + 2: {
        std::wstring* s = (std::wstring*)lp;
        if (s) { CreateTab(*s); delete s; }
        return 0;
    }
    case WM_DESTROY:
        for (Tab* t : g_tabs) if (t->ctrl) { t->ctrl->Close(); if (t->wv) t->wv->Release(); t->ctrl->Release(); }
        g_tabs.clear();
        if (g_env) g_env->Release();
        DeleteObject(g_white); DeleteObject(g_editFont);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int nShow) {
    SetProcessDPIAware();
    HDC dc = GetDC(nullptr); g_dpi = GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(nullptr, dc);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    GdiplusStartupInput gsi; ULONG_PTR gtok = 0;
    GdiplusStartup(&gtok, &gsi, nullptr);

    WNDCLASSEX wc = {sizeof(wc)};
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInst;
    wc.hCursor       = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"SafariBrowser";
    wc.hIcon         = LoadIcon(nullptr, IDI_APPLICATION);
    RegisterClassEx(&wc);

    HWND hwnd = CreateWindowEx(0, L"SafariBrowser", L"Safari",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, S(1280), S(820),
        nullptr, nullptr, hInst, nullptr);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(hwnd, nShow);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessage(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_KEYDOWN) {
            if (msg.hwnd == g_edit && g_editing) {
                if (msg.wParam == VK_RETURN) {
                    wchar_t buf[2048] = {};
                    GetWindowText(g_edit, buf, 2048);
                    EndEdit(); NavigateTo(buf); FocusPage();
                    continue;
                }
                if (msg.wParam == VK_ESCAPE) { EndEdit(); FocusPage(); continue; }
            }
            if ((GetKeyState(VK_CONTROL) & 0x8000) &&
                (msg.wParam == 'T' || msg.wParam == 'W' || msg.wParam == 'L' || msg.wParam == 'R')) {
                PostMessage(g_hwnd, WM_APP + 1, msg.wParam, 0);
                continue;
            }
        }
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    GdiplusShutdown(gtok);
    CoUninitialize();
    return (int)msg.wParam;
}