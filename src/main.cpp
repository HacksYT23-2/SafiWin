#define NOMINMAX
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define INITGUID
#include <windows.h>
#include <dwmapi.h>
#include <commctrl.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <algorithm>
#include "WebView2.h"

// ── IDs ──────────────────────────────────────────────────────
#define ID_BACK          101
#define ID_FORWARD       102
#define ID_REFRESH       103
#define ID_ADDRESS       104
#define ID_SHARE_BTN     105
#define ID_SIDEBAR_BTN   106
#define ID_SHARE_COPY    201
#define ID_SHARE_BROWSER 202
#define ID_BM_ADD        203

// ── Layout ───────────────────────────────────────────────────
#define TAB_H       34
#define TOOLBAR_H   46
#define CHROME_H    (TAB_H + TOOLBAR_H)
#define TAB_MAX_W   176
#define TAB_MIN_W   72
#define TAB_CLS_W   16
#define SIDEBAR_W   260

// ── Colors ───────────────────────────────────────────────────
#define COL_CHROME     RGB(237,237,242)
#define COL_TAB_ACT    RGB(255,255,255)
#define COL_TAB_HOV    RGB(222,222,230)
#define COL_TAB_NRM    RGB(210,210,218)
#define COL_ADDR_BG    RGB(242,242,247)
#define COL_SIDEBAR_BG RGB(246,246,251)
#define COL_TEXT       RGB(28,28,30)
#define COL_SUBTEXT    RGB(110,110,116)
#define COL_BORDER     RGB(200,200,207)

// ── Types ────────────────────────────────────────────────────
struct Bookmark { std::wstring url, title; };
struct Tab {
    int                      id         = 0;
    ICoreWebView2Controller* controller = nullptr;
    ICoreWebView2*           webview    = nullptr;
    std::wstring             url        = L"safari://newtab";
    std::wstring             title      = L"New Tab";
};

// ── Globals ──────────────────────────────────────────────────
static HWND g_hwnd=nullptr, g_addrBar=nullptr;
static HWND g_back=nullptr, g_forward=nullptr, g_refresh=nullptr;
static HWND g_shareBtn=nullptr, g_sidebarBtn=nullptr;
static ICoreWebView2Environment* g_env=nullptr;

static std::vector<Tab>      g_tabs;
static int  g_activeTab=-1, g_nextTabId=0, g_hoverTab=-1;
static bool g_sidebarVisible=false;

static std::vector<Bookmark> g_bookmarks={
    {L"https://www.google.com",L"Google"},
    {L"https://www.youtube.com",L"YouTube"},
    {L"https://www.github.com",L"GitHub"},
    {L"https://www.reddit.com",L"Reddit"},
    {L"https://www.apple.com",L"Apple"},
};

static HBRUSH g_brChrome=nullptr, g_brAddr=nullptr, g_brSidebar=nullptr;
static HFONT  g_font=nullptr, g_boldFont=nullptr, g_iconFont=nullptr;
static WNDPROC g_addrOrig=nullptr;

// ── Homepage ─────────────────────────────────────────────────
static const char* HP_HTML=R"(<!DOCTYPE html><html><head><meta charset="UTF-8"><title>Start Page</title>
<style>
*{margin:0;padding:0;box-sizing:border-box}
body{font-family:-apple-system,'Segoe UI',sans-serif;background:linear-gradient(135deg,#e8eaf6,#fce4ec 50%,#e3f2fd);min-height:100vh;display:flex;flex-direction:column;align-items:center;justify-content:center;color:#1c1c1e}
.clock{font-size:68px;font-weight:200;letter-spacing:-2px;margin-bottom:4px}
.date{font-size:17px;color:#6e6e73;margin-bottom:44px}
.search{background:rgba(255,255,255,.75);backdrop-filter:blur(20px);border-radius:22px;padding:12px 22px;width:520px;font-size:16px;border:1px solid rgba(0,0,0,.08);outline:none;color:#1c1c1e;text-align:center;box-shadow:0 2px 20px rgba(0,0,0,.08);transition:box-shadow .2s}
.search:focus{box-shadow:0 2px 30px rgba(0,0,0,.15);background:rgba(255,255,255,.95)}
.search::placeholder{color:#8e8e93}
.favs{margin-top:48px;display:flex;gap:24px;flex-wrap:wrap;justify-content:center}
.fav{display:flex;flex-direction:column;align-items:center;gap:7px;cursor:pointer}
.icon{width:56px;height:56px;border-radius:14px;display:flex;align-items:center;justify-content:center;font-size:24px;box-shadow:0 2px 12px rgba(0,0,0,.12);background:rgba(255,255,255,.85);transition:transform .15s}
.fav:hover .icon{transform:scale(1.08)}
.label{font-size:11px;color:#6e6e73}
</style></head><body>
<div class="clock" id="c">00:00</div>
<div class="date" id="d"></div>
<input class="search" id="s" placeholder="Search or enter website name" autofocus>
<div class="favs">
  <div class="fav" onclick="go('https://www.google.com')"><div class="icon">🔍</div><span class="label">Google</span></div>
  <div class="fav" onclick="go('https://www.youtube.com')"><div class="icon">▶️</div><span class="label">YouTube</span></div>
  <div class="fav" onclick="go('https://www.github.com')"><div class="icon">🐙</div><span class="label">GitHub</span></div>
  <div class="fav" onclick="go('https://www.reddit.com')"><div class="icon">🤖</div><span class="label">Reddit</span></div>
  <div class="fav" onclick="go('https://twitter.com')"><div class="icon">🐦</div><span class="label">Twitter</span></div>
  <div class="fav" onclick="go('https://www.apple.com')"><div class="icon">🍎</div><span class="label">Apple</span></div>
</div>
<script>
function tick(){var n=new Date(),h=String(n.getHours()).padStart(2,'0'),m=String(n.getMinutes()).padStart(2,'0');document.getElementById('c').textContent=h+':'+m;var dy=['Sunday','Monday','Tuesday','Wednesday','Thursday','Friday','Saturday'],mo=['January','February','March','April','May','June','July','August','September','October','November','December'];document.getElementById('d').textContent=dy[n.getDay()]+', '+mo[n.getMonth()]+' '+n.getDate();}
tick();setInterval(tick,10000);
function go(u){location.href=u;}
document.getElementById('s').addEventListener('keydown',function(e){if(e.key!=='Enter')return;var v=this.value.trim();if(!v)return;location.href=/^https?:\/\//i.test(v)?v:(/^[a-zA-Z0-9-]+\.[a-zA-Z]{2,}/.test(v)&&!v.includes(' '))?'https://'+v:'https://www.google.com/search?q='+encodeURIComponent(v);});
</script></body></html>)";

// ── Forward declarations ──────────────────────────────────────
static void NavigateTo(std::wstring url);
static void LoadHomepage(ICoreWebView2* wv=nullptr);
static void UpdateBounds();
static void UpdateToolbarButtons();
static void CreateNewTab(std::wstring url=L"");
static void SwitchToTab(int idx);
static void CloseTab(int idx);

// ── Helpers ───────────────────────────────────────────────────
static int CalcTabWidth(){
    if(g_tabs.empty())return TAB_MAX_W;
    RECT rc;GetClientRect(g_hwnd,&rc);
    int w=(rc.right-44)/(int)g_tabs.size();
    return (std::max)(TAB_MIN_W,(std::min)(TAB_MAX_W,w));
}
static int  TabLeft(int i){return i*CalcTabWidth();}
static int  HitTestTab(int x,int y){
    if(y<0||y>=TAB_H)return -1;
    int i=x/CalcTabWidth();
    return(i>=0&&i<(int)g_tabs.size())?i:-1;
}
static bool IsCloseHit(int x,int y,int i){
    int tw=CalcTabWidth(),x0=TabLeft(i)+tw-TAB_CLS_W-6,y0=(TAB_H-TAB_CLS_W)/2;
    return x>=x0&&x<=x0+TAB_CLS_W&&y>=y0&&y<=y0+TAB_CLS_W;
}
static bool IsNewTabHit(int x,int y){
    int nx=(int)g_tabs.size()*CalcTabWidth()+6;
    return y>=5&&y<TAB_H-4&&x>=nx&&x<nx+26;
}
static Tab* FindTab(int id){for(auto&t:g_tabs)if(t.id==id)return &t;return nullptr;}
static int  TabIdx(int id){for(int i=0;i<(int)g_tabs.size();i++)if(g_tabs[i].id==id)return i;return -1;}

static void EnableRoundedCorners(HWND hwnd){
    DWORD p=2;DwmSetWindowAttribute(hwnd,33,&p,sizeof(p));
    MARGINS m={1,1,1,1};DwmExtendFrameIntoClientArea(hwnd,&m);
}

static void UpdateBounds(){
    for(int i=0;i<(int)g_tabs.size();i++){
        if(!g_tabs[i].controller)continue;
        bool act=(i==g_activeTab);
        g_tabs[i].controller->put_IsVisible(act?TRUE:FALSE);
        if(act){
            RECT rc;GetClientRect(g_hwnd,&rc);
            rc.top+=CHROME_H;
            rc.left+=g_sidebarVisible?SIDEBAR_W:0;
            if(rc.top<rc.bottom&&rc.left<rc.right)
                g_tabs[i].controller->put_Bounds(rc);
        }
    }
}

static void LoadHomepage(ICoreWebView2* wv){
    if(!wv){
        if(g_activeTab<0||g_activeTab>=(int)g_tabs.size())return;
        wv=g_tabs[g_activeTab].webview;
        g_tabs[g_activeTab].url=L"safari://newtab";
        g_tabs[g_activeTab].title=L"New Tab";
    }
    if(!wv)return;
    std::string h(HP_HTML);std::wstring w(h.begin(),h.end());
    wv->NavigateToString(w.c_str());
    SetWindowText(g_addrBar,L"safari://newtab");
}

static void NavigateTo(std::wstring url){
    if(url.empty()||url==L"safari://newtab"){LoadHomepage();return;}
    bool proto=url.find(L"://")!=std::wstring::npos;
    bool dot  =url.find(L".")  !=std::wstring::npos;
    bool space=url.find(L" ")  !=std::wstring::npos;
    if(!proto){
        if(!space&&dot)url=L"https://"+url;
        else{std::wstring q;for(auto c:url)q+=(c==L' ')?L'+':c;url=L"https://www.google.com/search?q="+q;}
    }
    if(g_activeTab>=0&&g_activeTab<(int)g_tabs.size()){
        g_tabs[g_activeTab].url=url;
        if(g_tabs[g_activeTab].webview)g_tabs[g_activeTab].webview->Navigate(url.c_str());
        SetWindowText(g_addrBar,url.c_str());
    }
}

static void UpdateToolbarButtons(){
    if(g_activeTab<0||g_activeTab>=(int)g_tabs.size()||!g_tabs[g_activeTab].webview){
        EnableWindow(g_back,FALSE);EnableWindow(g_forward,FALSE);return;
    }
    BOOL b=FALSE,f=FALSE;
    g_tabs[g_activeTab].webview->get_CanGoBack(&b);
    g_tabs[g_activeTab].webview->get_CanGoForward(&f);
    EnableWindow(g_back,b);EnableWindow(g_forward,f);
}

static void CopyToClipboard(const std::wstring& txt){
    if(!OpenClipboard(g_hwnd))return;
    EmptyClipboard();
    size_t b=(txt.size()+1)*sizeof(wchar_t);
    HGLOBAL hg=GlobalAlloc(GMEM_MOVEABLE,b);
    if(hg){memcpy(GlobalLock(hg),txt.c_str(),b);GlobalUnlock(hg);SetClipboardData(CF_UNICODETEXT,hg);}
    CloseClipboard();
}

// ── Drawing ───────────────────────────────────────────────────
static void DrawTabBar(HDC dc,int width){
    SetBkMode(dc,TRANSPARENT);
    HFONT of=(HFONT)SelectObject(dc,g_font);
    int tw=CalcTabWidth();

    for(int i=0;i<(int)g_tabs.size();i++){
        int x=TabLeft(i);
        bool act=(i==g_activeTab),hov=(i==g_hoverTab&&!act);
        RECT r={x,0,x+tw,TAB_H};
        HBRUSH b=CreateSolidBrush(act?COL_TAB_ACT:hov?COL_TAB_HOV:COL_TAB_NRM);
        FillRect(dc,&r,b);DeleteObject(b);

        // Active tab: blue top bar
        if(act){
            HPEN p=CreatePen(PS_SOLID,2,RGB(0,122,255));
            HPEN op=(HPEN)SelectObject(dc,p);
            MoveToEx(dc,x+3,1,nullptr);LineTo(dc,x+tw-3,1);
            SelectObject(dc,op);DeleteObject(p);
        } else if(i+1<(int)g_tabs.size()&&i+1!=g_activeTab){
            HPEN p=CreatePen(PS_SOLID,1,COL_BORDER);
            HPEN op=(HPEN)SelectObject(dc,p);
            MoveToEx(dc,x+tw-1,8,nullptr);LineTo(dc,x+tw-1,TAB_H-8);
            SelectObject(dc,op);DeleteObject(p);
        }

        // Close (×) button
        int cx=x+tw-TAB_CLS_W-6,cy=(TAB_H-TAB_CLS_W)/2;
        RECT cr={cx,cy,cx+TAB_CLS_W,cy+TAB_CLS_W};
        SetTextColor(dc,COL_SUBTEXT);
        DrawText(dc,L"\u00D7",1,&cr,DT_CENTER|DT_VCENTER|DT_SINGLELINE);

        // Tab title
        RECT tr={x+10,0,cx-4,TAB_H};
        SetTextColor(dc,act?COL_TEXT:COL_SUBTEXT);
        DrawText(dc,g_tabs[i].title.c_str(),-1,&tr,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    }

    // "+" New tab button
    int nx=(int)g_tabs.size()*tw+6;
    if(nx+26<width){
        RECT nr={nx,7,nx+22,TAB_H-7};
        HBRUSH nb=CreateSolidBrush(COL_TAB_NRM);
        HPEN np=CreatePen(PS_SOLID,1,COL_BORDER);
        HPEN op=(HPEN)SelectObject(dc,np);HBRUSH ob=(HBRUSH)SelectObject(dc,nb);
        RoundRect(dc,nr.left,nr.top,nr.right,nr.bottom,6,6);
        SelectObject(dc,op);SelectObject(dc,ob);DeleteObject(np);DeleteObject(nb);
        SetTextColor(dc,COL_TEXT);
        DrawText(dc,L"+",1,&nr,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    }
    SelectObject(dc,of);
}

static void DrawSidebar(HDC dc,int clientH){
    RECT sr={0,CHROME_H,SIDEBAR_W,clientH};
    FillRect(dc,&sr,g_brSidebar);

    HPEN p=CreatePen(PS_SOLID,1,COL_BORDER);HPEN op=(HPEN)SelectObject(dc,p);
    MoveToEx(dc,SIDEBAR_W-1,CHROME_H,nullptr);LineTo(dc,SIDEBAR_W-1,clientH);
    SelectObject(dc,op);DeleteObject(p);

    SetBkMode(dc,TRANSPARENT);
    HFONT of=(HFONT)SelectObject(dc,g_boldFont);
    RECT hr={12,CHROME_H+12,SIDEBAR_W-12,CHROME_H+36};
    SetTextColor(dc,COL_TEXT);
    DrawText(dc,L"Bookmarks",-1,&hr,DT_LEFT|DT_VCENTER|DT_SINGLELINE);
    SelectObject(dc,g_font);

    int y=CHROME_H+44;
    for(auto&bm:g_bookmarks){
        if(y+30>clientH)break;
        RECT ir={8,y,SIDEBAR_W-8,y+26};
        HBRUSH ib=CreateSolidBrush(RGB(255,255,255));
        HPEN   ip=CreatePen(PS_SOLID,1,COL_BORDER);
        HPEN   iop=(HPEN)SelectObject(dc,ip);
        HBRUSH iob=(HBRUSH)SelectObject(dc,ib);
        RoundRect(dc,ir.left,ir.top,ir.right,ir.bottom,7,7);
        SelectObject(dc,iop);SelectObject(dc,iob);DeleteObject(ip);DeleteObject(ib);

        RECT ic={ir.left+6,y,ir.left+22,y+26};
        SetTextColor(dc,COL_SUBTEXT);
        DrawText(dc,L"\u25C8",1,&ic,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        RECT tc={ir.left+24,y,ir.right-6,y+26};
        SetTextColor(dc,COL_TEXT);
        DrawText(dc,bm.title.c_str(),-1,&tc,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
        y+=30;
    }
    SelectObject(dc,of);
}

// ── COM Callbacks ─────────────────────────────────────────────
class NavCompleted:public ICoreWebView2NavigationCompletedEventHandler{
    int m_id;ULONG m_ref=1;
public:
    NavCompleted(int id):m_id(id){}
    ULONG   STDMETHODCALLTYPE AddRef()  override{return ++m_ref;}
    ULONG   STDMETHODCALLTYPE Release() override{return --m_ref?m_ref:(delete this,0u);}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r,void**p)override{
        if(IsEqualIID(r,IID_IUnknown)||IsEqualIID(r,IID_ICoreWebView2NavigationCompletedEventHandler))
        {*p=this;AddRef();return S_OK;}*p=nullptr;return E_NOINTERFACE;}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*sender,ICoreWebView2NavigationCompletedEventArgs*)override{
        LPWSTR uri=nullptr;
        if(SUCCEEDED(sender->get_Source(&uri))&&uri){
            std::wstring src(uri);CoTaskMemFree(uri);
            Tab*t=FindTab(m_id);
            if(t&&src!=L"about:blank"&&src.rfind(L"data:",0)!=0){
                t->url=src;
                int idx=TabIdx(m_id);
                if(idx==g_activeTab){SetWindowText(g_addrBar,src.c_str());UpdateToolbarButtons();}
            }
        }
        return S_OK;}
};

class TitleChanged:public ICoreWebView2DocumentTitleChangedEventHandler{
    int m_id;ULONG m_ref=1;
public:
    TitleChanged(int id):m_id(id){}
    ULONG   STDMETHODCALLTYPE AddRef()  override{return ++m_ref;}
    ULONG   STDMETHODCALLTYPE Release() override{return --m_ref?m_ref:(delete this,0u);}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r,void**p)override{
        if(IsEqualIID(r,IID_IUnknown)||IsEqualIID(r,IID_ICoreWebView2DocumentTitleChangedEventHandler))
        {*p=this;AddRef();return S_OK;}*p=nullptr;return E_NOINTERFACE;}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*sender,IUnknown*)override{
        LPWSTR t=nullptr;
        if(SUCCEEDED(sender->get_DocumentTitle(&t))&&t){
            Tab*tab=FindTab(m_id);
            if(tab){
                tab->title=t;
                int idx=TabIdx(m_id);
                if(idx==g_activeTab)SetWindowText(g_hwnd,(tab->title+L" \u2013 Safari").c_str());
                RECT r={0,0,32767,TAB_H};InvalidateRect(g_hwnd,&r,FALSE);
            }
            CoTaskMemFree(t);
        }
        return S_OK;}
};

class CtrlCreated:public ICoreWebView2CreateCoreWebView2ControllerCompletedHandler{
    int m_id;std::wstring m_url;ULONG m_ref=1;
public:
    CtrlCreated(int id,std::wstring url):m_id(id),m_url(url){}
    ULONG   STDMETHODCALLTYPE AddRef()  override{return ++m_ref;}
    ULONG   STDMETHODCALLTYPE Release() override{return --m_ref?m_ref:(delete this,0u);}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r,void**p)override{
        if(IsEqualIID(r,IID_IUnknown)||IsEqualIID(r,IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler))
        {*p=this;AddRef();return S_OK;}*p=nullptr;return E_NOINTERFACE;}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr,ICoreWebView2Controller*ctrl)override{
        Tab*tab=FindTab(m_id);
        if(!tab){if(SUCCEEDED(hr)&&ctrl){ctrl->Close();ctrl->Release();}return S_OK;}
        if(FAILED(hr)){MessageBox(g_hwnd,L"WebView2 controller failed.",L"Safari",MB_OK|MB_ICONERROR);return hr;}
        tab->controller=ctrl;ctrl->AddRef();
        ctrl->get_CoreWebView2(&tab->webview);
        ICoreWebView2Settings*s=nullptr;
        if(SUCCEEDED(tab->webview->get_Settings(&s))&&s){
            s->put_IsStatusBarEnabled(FALSE);
            s->put_AreDefaultContextMenusEnabled(TRUE);
            s->Release();
        }
        EventRegistrationToken tok;
        tab->webview->add_NavigationCompleted(new NavCompleted(m_id),&tok);
        tab->webview->add_DocumentTitleChanged(new TitleChanged(m_id),&tok);
        int idx=TabIdx(m_id);
        if(idx==g_activeTab){
            UpdateBounds();
            if(m_url==L"safari://newtab"||m_url.empty())LoadHomepage(tab->webview);
            else tab->webview->Navigate(m_url.c_str());
        }else{
            ctrl->put_IsVisible(FALSE);
        }
        return S_OK;}
};

class EnvCreated:public ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler{
    HWND m_hwnd;ULONG m_ref=1;
public:
    EnvCreated(HWND h):m_hwnd(h){}
    ULONG   STDMETHODCALLTYPE AddRef()  override{return ++m_ref;}
    ULONG   STDMETHODCALLTYPE Release() override{return --m_ref?m_ref:(delete this,0u);}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r,void**p)override{
        if(IsEqualIID(r,IID_IUnknown)||IsEqualIID(r,IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler))
        {*p=this;AddRef();return S_OK;}*p=nullptr;return E_NOINTERFACE;}
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr,ICoreWebView2Environment*env)override{
        if(FAILED(hr)){
            MessageBox(m_hwnd,L"WebView2 Runtime not found.\nGet it at: https://developer.microsoft.com/microsoft-edge/webview2/",L"Safari",MB_OK|MB_ICONERROR);
            return hr;}
        g_env=env;g_env->AddRef();
        CreateNewTab();
        return S_OK;}
};

// ── Tab operations ────────────────────────────────────────────
static void SwitchToTab(int idx){
    if(idx<0||idx>=(int)g_tabs.size()||idx==g_activeTab)return;
    if(g_activeTab>=0&&g_activeTab<(int)g_tabs.size())
        if(g_tabs[g_activeTab].controller)g_tabs[g_activeTab].controller->put_IsVisible(FALSE);
    g_activeTab=idx;
    if(g_tabs[idx].controller){
        UpdateBounds();
        SetWindowText(g_addrBar,g_tabs[idx].url.c_str());
        SetWindowText(g_hwnd,(g_tabs[idx].title+L" \u2013 Safari").c_str());
        UpdateToolbarButtons();
    }
    InvalidateRect(g_hwnd,nullptr,FALSE);
}

static void CloseTab(int idx){
    if(idx<0||idx>=(int)g_tabs.size())return;
    if(g_tabs[idx].webview)g_tabs[idx].webview->Release();
    if(g_tabs[idx].controller){g_tabs[idx].controller->Close();g_tabs[idx].controller->Release();}
    g_tabs.erase(g_tabs.begin()+idx);
    if(g_tabs.empty()){CreateNewTab();return;}
    if(g_activeTab>idx)g_activeTab--;
    else if(g_activeTab>=(int)g_tabs.size())g_activeTab=(int)g_tabs.size()-1;
    if(g_activeTab>=0&&g_tabs[g_activeTab].controller){
        UpdateBounds();
        SetWindowText(g_addrBar,g_tabs[g_activeTab].url.c_str());
        UpdateToolbarButtons();
    }
    InvalidateRect(g_hwnd,nullptr,FALSE);
}

static void CreateNewTab(std::wstring url){
    if(g_activeTab>=0&&g_activeTab<(int)g_tabs.size())
        if(g_tabs[g_activeTab].controller)g_tabs[g_activeTab].controller->put_IsVisible(FALSE);
    Tab t;t.id=g_nextTabId++;
    t.url=url.empty()?L"safari://newtab":url;
    g_tabs.push_back(t);
    g_activeTab=(int)g_tabs.size()-1;
    SetWindowText(g_addrBar,t.url==L"safari://newtab"?L"safari://newtab":t.url.c_str());
    SetWindowText(g_hwnd,L"New Tab \u2013 Safari");
    if(g_env)g_env->CreateCoreWebView2Controller(g_hwnd,new CtrlCreated(t.id,t.url));
    InvalidateRect(g_hwnd,nullptr,FALSE);
}

// ── Address bar subclass ─────────────────────────────────────
LRESULT CALLBACK AddrProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp){
    if(msg==WM_KEYDOWN&&wp==VK_RETURN){
        wchar_t buf[2048]={};GetWindowText(hwnd,buf,2048);
        NavigateTo(buf);return 0;
    }
    if(msg==WM_SETFOCUS)PostMessage(hwnd,EM_SETSEL,0,-1);
    return CallWindowProc(g_addrOrig,hwnd,msg,wp,lp);
}

// ── WndProc ───────────────────────────────────────────────────
LRESULT CALLBACK WndProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp){
    switch(msg){
    case WM_CREATE:{
        g_hwnd=hwnd;
        EnableRoundedCorners(hwnd);
        g_brChrome =CreateSolidBrush(COL_CHROME);
        g_brAddr   =CreateSolidBrush(COL_ADDR_BG);
        g_brSidebar=CreateSolidBrush(COL_SIDEBAR_BG);
        g_font    =CreateFont(14,0,0,0,FW_NORMAL,  0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Segoe UI");
        g_boldFont=CreateFont(14,0,0,0,FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Segoe UI");
        g_iconFont=CreateFont(16,0,0,0,FW_NORMAL,  0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Segoe UI Symbol");

        g_back      =CreateWindow(L"BUTTON",L"\u2039",WS_CHILD|WS_VISIBLE|BS_FLAT,8,  TAB_H+9,30,28,hwnd,(HMENU)ID_BACK,       nullptr,nullptr);
        g_forward   =CreateWindow(L"BUTTON",L"\u203A",WS_CHILD|WS_VISIBLE|BS_FLAT,40, TAB_H+9,30,28,hwnd,(HMENU)ID_FORWARD,    nullptr,nullptr);
        g_refresh   =CreateWindow(L"BUTTON",L"\u21BB",WS_CHILD|WS_VISIBLE|BS_FLAT,72, TAB_H+9,30,28,hwnd,(HMENU)ID_REFRESH,    nullptr,nullptr);
        g_sidebarBtn=CreateWindow(L"BUTTON",L"\u2630",WS_CHILD|WS_VISIBLE|BS_FLAT,106,TAB_H+9,30,28,hwnd,(HMENU)ID_SIDEBAR_BTN,nullptr,nullptr);
        g_addrBar   =CreateWindowEx(0,L"EDIT",L"safari://newtab",WS_CHILD|WS_VISIBLE|ES_AUTOHSCROLL|ES_CENTER,140,TAB_H+11,600,24,hwnd,(HMENU)ID_ADDRESS,nullptr,nullptr);
        g_shareBtn  =CreateWindow(L"BUTTON",L"\u2191",WS_CHILD|WS_VISIBLE|BS_FLAT,0,TAB_H+9,30,28,hwnd,(HMENU)ID_SHARE_BTN,nullptr,nullptr);

        HWND btns[]={g_back,g_forward,g_refresh,g_sidebarBtn,g_shareBtn};
        for(HWND h:btns)SendMessage(h,WM_SETFONT,(WPARAM)g_iconFont,TRUE);
        SendMessage(g_addrBar,WM_SETFONT,(WPARAM)g_font,TRUE);

        g_addrOrig=(WNDPROC)SetWindowLongPtr(g_addrBar,GWLP_WNDPROC,(LONG_PTR)AddrProc);
        CreateCoreWebView2EnvironmentWithOptions(nullptr,nullptr,nullptr,new EnvCreated(hwnd));
        return 0;}

    case WM_SIZE:{
        int w=LOWORD(lp);
        int addrX=144,shareW=30,shareX=w-shareW-8;
        int addrW=shareX-addrX-6;if(addrW<60)addrW=60;
        SetWindowPos(g_addrBar, nullptr,addrX, TAB_H+11,addrW,24,SWP_NOZORDER);
        SetWindowPos(g_shareBtn,nullptr,shareX,TAB_H+9, shareW,28,SWP_NOZORDER);
        UpdateBounds();InvalidateRect(hwnd,nullptr,TRUE);
        return 0;}

    case WM_PAINT:{
        PAINTSTRUCT ps;HDC dc=BeginPaint(hwnd,&ps);
        RECT rc;GetClientRect(hwnd,&rc);
        RECT chr={0,0,rc.right,CHROME_H};FillRect(dc,&chr,g_brChrome);
        DrawTabBar(dc,rc.right);
        HPEN sep=CreatePen(PS_SOLID,1,COL_BORDER);HPEN osep=(HPEN)SelectObject(dc,sep);
        MoveToEx(dc,0,CHROME_H-1,nullptr);LineTo(dc,rc.right,CHROME_H-1);
        SelectObject(dc,osep);DeleteObject(sep);
        if(g_sidebarVisible)DrawSidebar(dc,rc.bottom);
        EndPaint(hwnd,&ps);
        return 0;}

    case WM_ERASEBKGND:return 1;

    case WM_LBUTTONDOWN:{
        int x=(int)(short)LOWORD(lp),y=(int)(short)HIWORD(lp);
        if(y<TAB_H){
            if(IsNewTabHit(x,y)){CreateNewTab();return 0;}
            int t=HitTestTab(x,y);
            if(t>=0){if(IsCloseHit(x,y,t))CloseTab(t);else SwitchToTab(t);}
            return 0;
        }
        if(g_sidebarVisible&&x<SIDEBAR_W&&y>=CHROME_H){
            int i=(y-(CHROME_H+44))/30;
            if(i>=0&&i<(int)g_bookmarks.size())NavigateTo(g_bookmarks[i].url);
            return 0;
        }
        return 0;}

    case WM_MOUSEMOVE:{
        int x=(int)(short)LOWORD(lp),y=(int)(short)HIWORD(lp);
        int old=g_hoverTab;
        g_hoverTab=(y<TAB_H)?HitTestTab(x,y):-1;
        if(g_hoverTab!=old){RECT r={0,0,32767,TAB_H};InvalidateRect(hwnd,&r,FALSE);}
        TRACKMOUSEEVENT tme={sizeof(tme),TME_LEAVE,hwnd,0};TrackMouseEvent(&tme);
        return 0;}

    case WM_MOUSELEAVE:
        g_hoverTab=-1;{RECT r={0,0,32767,TAB_H};InvalidateRect(hwnd,&r,FALSE);}
        return 0;

    case WM_COMMAND:
        switch(LOWORD(wp)){
        case ID_BACK:
            if(g_activeTab>=0&&g_tabs[g_activeTab].webview){
                BOOL b=FALSE;g_tabs[g_activeTab].webview->get_CanGoBack(&b);
                if(b)g_tabs[g_activeTab].webview->GoBack();else LoadHomepage();
            }break;
        case ID_FORWARD:
            if(g_activeTab>=0&&g_tabs[g_activeTab].webview){
                BOOL f=FALSE;g_tabs[g_activeTab].webview->get_CanGoForward(&f);
                if(f)g_tabs[g_activeTab].webview->GoForward();
            }break;
        case ID_REFRESH:
            if(g_activeTab>=0&&g_tabs[g_activeTab].webview)g_tabs[g_activeTab].webview->Reload();
            break;
        case ID_SIDEBAR_BTN:
            g_sidebarVisible=!g_sidebarVisible;
            UpdateBounds();InvalidateRect(hwnd,nullptr,TRUE);
            break;
        case ID_SHARE_BTN:{
            HMENU m=CreatePopupMenu();
            AppendMenu(m,MF_STRING,ID_SHARE_COPY,   L"Copy Link");
            AppendMenu(m,MF_STRING,ID_SHARE_BROWSER,L"Open in Default Browser");
            AppendMenu(m,MF_SEPARATOR,0,nullptr);
            AppendMenu(m,MF_STRING,ID_BM_ADD,       L"Add Bookmark");
            RECT r;GetWindowRect(g_shareBtn,&r);
            TrackPopupMenu(m,TPM_LEFTALIGN|TPM_TOPALIGN,r.left,r.bottom,0,hwnd,nullptr);
            DestroyMenu(m);break;}
        case ID_SHARE_COPY:
            if(g_activeTab>=0)CopyToClipboard(g_tabs[g_activeTab].url);
            break;
        case ID_SHARE_BROWSER:
            if(g_activeTab>=0&&g_tabs[g_activeTab].url!=L"safari://newtab")
                ShellExecute(nullptr,L"open",g_tabs[g_activeTab].url.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
            break;
        case ID_BM_ADD:
            if(g_activeTab>=0&&g_tabs[g_activeTab].url!=L"safari://newtab"){
                g_bookmarks.push_back({g_tabs[g_activeTab].url,g_tabs[g_activeTab].title});
                if(g_sidebarVisible)InvalidateRect(hwnd,nullptr,FALSE);
            }break;
        }
        return 0;

    case WM_CTLCOLOREDIT:
        if((HWND)lp==g_addrBar){SetBkColor((HDC)wp,COL_ADDR_BG);SetTextColor((HDC)wp,COL_TEXT);return(LRESULT)g_brAddr;}
        return(LRESULT)g_brChrome;
    case WM_CTLCOLORBTN:
    case WM_CTLCOLORSTATIC:
        SetBkColor((HDC)wp,COL_CHROME);return(LRESULT)g_brChrome;

    case WM_DESTROY:
        for(auto&t:g_tabs){
            if(t.webview)t.webview->Release();
            if(t.controller){t.controller->Close();t.controller->Release();}
        }
        if(g_env)g_env->Release();
        DeleteObject(g_brChrome);DeleteObject(g_brAddr);DeleteObject(g_brSidebar);
        DeleteObject(g_font);DeleteObject(g_boldFont);DeleteObject(g_iconFont);
        PostQuitMessage(0);return 0;
    }
    return DefWindowProc(hwnd,msg,wp,lp);
}

// ── WinMain ───────────────────────────────────────────────────
int WINAPI WinMain(HINSTANCE hInst,HINSTANCE,LPSTR,int nShow){
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    InitCommonControls();
    WNDCLASSEX wc={sizeof(wc)};
    wc.lpfnWndProc=WndProc;wc.hInstance=hInst;
    wc.hCursor=LoadCursor(nullptr,IDC_ARROW);
    wc.hbrBackground=(HBRUSH)(COLOR_WINDOW+1);
    wc.lpszClassName=L"SafariBrowser";
    wc.hIcon=LoadIcon(nullptr,IDI_APPLICATION);
    RegisterClassEx(&wc);
    HWND hwnd=CreateWindowEx(0,L"SafariBrowser",L"Safari",
        WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,1280,820,
        nullptr,nullptr,hInst,nullptr);
    ShowWindow(hwnd,nShow);UpdateWindow(hwnd);
    MSG msg;
    while(GetMessage(&msg,nullptr,0,0)){
        // Keyboard shortcuts
        if(msg.message==WM_KEYDOWN&&(GetKeyState(VK_CONTROL)&0x8000)){
            if(msg.wParam==L't'||msg.wParam==L'T'){CreateNewTab();continue;}
            if(msg.wParam==L'w'||msg.wParam==L'W'){if(g_activeTab>=0)CloseTab(g_activeTab);continue;}
            if(msg.wParam==L'l'||msg.wParam==L'L'){SetFocus(g_addrBar);SendMessage(g_addrBar,EM_SETSEL,0,-1);continue;}
            if(msg.wParam==L'r'||msg.wParam==L'R'){if(g_activeTab>=0&&g_tabs[g_activeTab].webview)g_tabs[g_activeTab].webview->Reload();continue;}
        }
        TranslateMessage(&msg);DispatchMessage(&msg);
    }
    CoUninitialize();
    return(int)msg.wParam;
}
