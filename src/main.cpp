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
#include <cstring>
#include <objidl.h>
using std::min;
using std::max;
#include <gdiplus.h>
#include "WebView2.h"

// ── IDs ──────────────────────────────────────────────────────
#define ID_BACK          101
#define ID_FORWARD       102
#define ID_REFRESH       103
#define ID_ADDRESS       104
#define ID_SHARE_BTN     105
#define ID_SIDEBAR_BTN   106
#define ID_NEWTAB        107
#define ID_SHARE_COPY    201
#define ID_SHARE_BROWSER 202
#define ID_BM_ADD        203

// ── Layout ───────────────────────────────────────────────────
#define TAB_H       34
#define TOOLBAR_H   48
#define CHROME_H    (ChromeH()) // tab bar only shows with 2+ tabs
#define TAB_MIN_W   72
#define TAB_CLS_W   16
#define SIDEBAR_W   260
#define WM_SHORTCUT (WM_APP+1)

// ── Colors ───────────────────────────────────────────────────
// Neutral light theme.
#define COL_CHROME     RGB(246,246,247)
#define COL_TAB_ACT    RGB(255,255,255)
#define COL_TAB_HOV    RGB(226,226,229)
#define COL_TAB_NRM    RGB(234,234,236)
#define COL_ADDR_BG    RGB(233,233,236)
#define COL_SIDEBAR_BG RGB(242,242,244)
#define COL_TEXT       RGB(29,29,31)
#define COL_SUBTEXT    RGB(105,105,112)
#define COL_BORDER     RGB(214,214,218)

// ── Types ────────────────────────────────────────────────────
struct Bookmark { std::wstring url, title; };
struct Tab {
    int                      id         = 0;
    ICoreWebView2Controller* controller = nullptr;
    ICoreWebView2*           webview    = nullptr;
    std::wstring             url        = L"safiwin://newtab";
    std::wstring             title      = L"New Tab";
};

// ── Globals ──────────────────────────────────────────────────
static HWND g_hwnd=nullptr, g_addrBar=nullptr;
static HWND g_back=nullptr, g_forward=nullptr, g_refresh=nullptr;
static HWND g_shareBtn=nullptr, g_sidebarBtn=nullptr, g_newTabBtn=nullptr;
static ICoreWebView2Environment* g_env=nullptr;

static std::vector<Tab>      g_tabs;
static int  g_activeTab=-1, g_nextTabId=0, g_hoverTab=-1;
static bool g_sidebarVisible=false;
static int ChromeH(){return TOOLBAR_H+(g_tabs.size()>1?TAB_H:0);}

static std::vector<Bookmark> g_bookmarks={
    {L"https://www.google.com",L"Google"},
    {L"https://www.youtube.com",L"YouTube"},
    {L"https://www.github.com",L"GitHub"},
    {L"https://www.reddit.com",L"Reddit"},
    {L"https://www.apple.com",L"Apple"},
};

static HBRUSH g_brChrome=nullptr, g_brAddr=nullptr, g_brSidebar=nullptr;
static HFONT  g_font=nullptr, g_boldFont=nullptr;
static WNDPROC g_addrOrig=nullptr;
static RECT g_pill={0,0,0,0};

// ── Homepage ─────────────────────────────────────────────────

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
    RECT rc;GetClientRect(g_hwnd,&rc);
    int n=(std::max)(1,(int)g_tabs.size());
    return (std::max)(TAB_MIN_W,(int)(rc.right-8)/n);
}
static int  TabLeft(int i){return 4+i*CalcTabWidth();}
static int  HitTestTab(int x,int y){
    if(y<TOOLBAR_H||y>=CHROME_H)return -1;
    if(x<4)return -1;
    int i=(x-4)/CalcTabWidth();
    return(i>=0&&i<(int)g_tabs.size())?i:-1;
}
static bool IsCloseHit(int x,int y,int i){
    int x0=TabLeft(i)+8,y0=TOOLBAR_H+(TAB_H-TAB_CLS_W)/2-2;
    return x>=x0&&x<=x0+TAB_CLS_W&&y>=y0&&y<=y0+TAB_CLS_W;
}
static Tab* FindTab(int id){for(auto&t:g_tabs)if(t.id==id)return &t;return nullptr;}
static int  TabIdx(int id){for(int i=0;i<(int)g_tabs.size();i++)if(g_tabs[i].id==id)return i;return -1;}

static void EnableRoundedCorners(HWND hwnd){
    DWORD p=2;
    DwmSetWindowAttribute(hwnd,33,&p,sizeof(p));

    // Windows 11 title bar: match the browser toolbar.
    BOOL darkMode=FALSE;
    COLORREF caption=COL_CHROME;
    COLORREF captionText=COL_TEXT;
    COLORREF border=COL_BORDER;
    DwmSetWindowAttribute(hwnd,20,&darkMode,sizeof(darkMode)); // immersive dark mode
    DwmSetWindowAttribute(hwnd,35,&caption,sizeof(caption));   // caption color
    DwmSetWindowAttribute(hwnd,36,&captionText,sizeof(captionText)); // caption text
    DwmSetWindowAttribute(hwnd,34,&border,sizeof(border));    // window border

    MARGINS m={1,1,1,1};
    DwmExtendFrameIntoClientArea(hwnd,&m);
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

static std::wstring ExeDir() {
    wchar_t p[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, p, MAX_PATH);
    std::wstring s(p);
    return s.substr(0, s.find_last_of(L"\\/") + 1);
}

static std::string LoadFileAsString(const std::wstring& name) {
    std::wstring path = ExeDir() + name;
    HANDLE hf = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return "";

    DWORD sz = GetFileSize(hf, nullptr);
    if (sz == INVALID_FILE_SIZE) {
        CloseHandle(hf);
        return "";
    }

    std::string buf(sz, '\0');
    DWORD read = 0;
    if (sz > 0) {
        if (!ReadFile(hf, &buf[0], sz, &read, nullptr)) {
            CloseHandle(hf);
            return "";
        }
        buf.resize(read);
    }

    CloseHandle(hf);
    return buf;
}

static void LoadHomepage(ICoreWebView2* wv) {
    if (!wv) {
        if (g_activeTab < 0 || g_activeTab >= (int)g_tabs.size()) return;
        wv = g_tabs[g_activeTab].webview;
        g_tabs[g_activeTab].url   = L"safiwin://newtab";
        g_tabs[g_activeTab].title = L"New Tab";
    }
    if (!wv) return;

    // src/homepage.html is the current version; a copy next to the exe is the backup.
    std::string html = LoadFileAsString(L"src\\homepage.html");
    if (html.empty()) html = LoadFileAsString(L"homepage.html");
    if (html.empty()) {
        // Fallback minimal page.
        html = "<html><body style='font-family:sans-serif;text-align:center;padding-top:200px'>"
               "<h1>SafiWin</h1><p>homepage.html not found</p></body></html>";
    }

    // homepage.html is expected to be UTF-8. Convert it to UTF-16 for WebView2.
    int wideLen = MultiByteToWideChar(CP_UTF8, 0, html.data(),
        (int)html.size(), nullptr, 0);
    std::wstring whtml;
    if (wideLen > 0) {
        whtml.resize(wideLen);
        MultiByteToWideChar(CP_UTF8, 0, html.data(), (int)html.size(),
            &whtml[0], wideLen);
    } else {
        // Fallback for plain ASCII/legacy homepage files.
        whtml.assign(html.begin(), html.end());
    }
    wv->NavigateToString(whtml.c_str());
    if (g_activeTab >= 0 && g_activeTab < (int)g_tabs.size() && g_tabs[g_activeTab].webview == wv)
        SetWindowText(g_addrBar, L"safiwin://newtab");
}

static std::wstring EncodeQuery(const std::wstring& q){
    int n=WideCharToMultiByte(CP_UTF8,0,q.data(),(int)q.size(),nullptr,0,nullptr,nullptr);
    std::string u(n,'\0');
    if(n>0)WideCharToMultiByte(CP_UTF8,0,q.data(),(int)q.size(),&u[0],n,nullptr,nullptr);
    const wchar_t* hex=L"0123456789ABCDEF";
    std::wstring out;
    for(unsigned char c:u){
        if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c=='~')out+=(wchar_t)c;
        else if(c==' ')out+=L'+';
        else{out+=L'%';out+=hex[c>>4];out+=hex[c&15];}
    }
    return out;
}

static void NavigateTo(std::wstring url){
    if(url.empty()||url==L"safiwin://newtab"){LoadHomepage();return;}
    bool proto=url.find(L"://")!=std::wstring::npos;
    bool dot  =url.find(L".")  !=std::wstring::npos;
    bool space=url.find(L" ")  !=std::wstring::npos;
    if(!proto){
        if(!space&&dot)url=L"https://"+url;
        else url=L"https://www.google.com/search?q="+EncodeQuery(url);
    }
    if(g_activeTab>=0&&g_activeTab<(int)g_tabs.size()){
        g_tabs[g_activeTab].url=url;
        if(g_tabs[g_activeTab].webview)g_tabs[g_activeTab].webview->Navigate(url.c_str());
        SetWindowText(g_addrBar,url.c_str());
        if(g_tabs[g_activeTab].controller)g_tabs[g_activeTab].controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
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

// ── Icons (assets\ui\*.ico) ───
// Draws an icon centred in rc. Returns false if the file is missing.
static bool DrawIconFile(HDC dc,const wchar_t* name,const RECT& rc,int size,BYTE alpha=255){
    std::wstring path=ExeDir()+L"assets\\ui\\"+name+L".ico";
    HICON icon=(HICON)LoadImageW(nullptr,path.c_str(),IMAGE_ICON,size,size,LR_LOADFROMFILE);
    if(!icon)return false;
    int w=rc.right-rc.left,h=rc.bottom-rc.top;
    // Draw over a copy of the background, then blend, so disabled icons can fade.
    HDC mem=CreateCompatibleDC(dc);
    HBITMAP bmp=CreateCompatibleBitmap(dc,w,h);
    HGDIOBJ old=SelectObject(mem,bmp);
    BitBlt(mem,0,0,w,h,dc,rc.left,rc.top,SRCCOPY);
    DrawIconEx(mem,(w-size)/2,(h-size)/2,icon,size,size,0,nullptr,DI_NORMAL);
    BLENDFUNCTION blend={AC_SRC_OVER,0,alpha,0};
    GdiAlphaBlend(dc,rc.left,rc.top,w,h,mem,0,0,w,h,blend);
    SelectObject(mem,old);DeleteObject(bmp);DeleteDC(mem);DestroyIcon(icon);
    return true;
}

// ── Drawing ───────────────────────────────────────────────────
// Anti-aliased rounded rectangle
static void FillRound(HDC dc,const RECT& r,COLORREF fill,COLORREF line,int d){
    using namespace Gdiplus;
    Graphics g(dc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    REAL x=r.left+0.5f,y=r.top+0.5f,w=r.right-r.left-1.0f,h=r.bottom-r.top-1.0f;
    GraphicsPath path;
    path.AddArc(x,y,(REAL)d,(REAL)d,180,90);
    path.AddArc(x+w-d,y,(REAL)d,(REAL)d,270,90);
    path.AddArc(x+w-d,y+h-d,(REAL)d,(REAL)d,0,90);
    path.AddArc(x,y+h-d,(REAL)d,(REAL)d,90,90);
    path.CloseFigure();
    SolidBrush brush(Color(255,GetRValue(fill),GetGValue(fill),GetBValue(fill)));
    Pen pen(Color(255,GetRValue(line),GetGValue(line),GetBValue(line)),1.0f);
    g.FillPath(&brush,&path);
    g.DrawPath(&pen,&path);
}

static void DrawTabBar(HDC dc,int width){
    SetBkMode(dc,TRANSPARENT);
    HGDIOBJ of=SelectObject(dc,g_font);
    if(g_tabs.size()<2){SelectObject(dc,of);return;}
    int tw=CalcTabWidth();
    for(int i=0;i<(int)g_tabs.size();i++){
        int x=TabLeft(i);
        if(x>=width)break;
        bool act=(i==g_activeTab),hov=(i==g_hoverTab&&!act);
        RECT r={x+2,TOOLBAR_H,x+tw-2,CHROME_H-6};
        FillRound(dc,r,act?COL_TAB_ACT:hov?COL_TAB_HOV:COL_TAB_NRM,act?COL_BORDER:hov?COL_TAB_HOV:COL_TAB_NRM,12);

        // Close button on the left
        RECT cr={x+8,r.top,x+24,r.bottom};
        DrawIconFile(dc,L"stop",cr,12);

        RECT tr={x+28,r.top,x+tw-28,r.bottom};
        SetTextColor(dc,act?COL_TEXT:COL_SUBTEXT);
        DrawText(dc,g_tabs[i].title.c_str(),-1,&tr,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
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
        DrawIconFile(dc,L"bookmark",ic,16);
        RECT tc={ir.left+24,y,ir.right-6,y+26};
        SetTextColor(dc,COL_TEXT);
        DrawText(dc,bm.title.c_str(),-1,&tc,DT_NOPREFIX|DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
        y+=30;
    }
    SelectObject(dc,of);
}

// ── COM Callbacks ─────────────────────────────────────────────
static void ShowUrl(int id,ICoreWebView2*sender){
    LPWSTR uri=nullptr;
    if(FAILED(sender->get_Source(&uri))||!uri)return;
    std::wstring src(uri);CoTaskMemFree(uri);
    Tab*t=FindTab(id);
    if(!t)return;
    t->url=(src==L"about:blank"||src.rfind(L"data:",0)==0)?L"safiwin://newtab":src;
    if(TabIdx(id)==g_activeTab){
        if(GetFocus()!=g_addrBar)SetWindowText(g_addrBar,t->url.c_str());
        UpdateToolbarButtons();
    }
}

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
        ShowUrl(m_id,sender);return S_OK;}
};

class SourceChanged:public ICoreWebView2SourceChangedEventHandler{
    int m_id;ULONG m_ref=1;
public:
    SourceChanged(int id):m_id(id){}
    ULONG   STDMETHODCALLTYPE AddRef()  override{return ++m_ref;}
    ULONG   STDMETHODCALLTYPE Release() override{return --m_ref?m_ref:(delete this,0u);}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r,void**p)override{
        if(IsEqualIID(r,IID_IUnknown)||IsEqualIID(r,IID_ICoreWebView2SourceChangedEventHandler))
        {*p=this;AddRef();return S_OK;}*p=nullptr;return E_NOINTERFACE;}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*sender,ICoreWebView2SourceChangedEventArgs*)override{
        ShowUrl(m_id,sender);return S_OK;}
};

// Shortcuts pressed while a web page has focus
static bool IsShortcut(WPARAM k){return k=='T'||k=='W'||k=='L'||k=='R';}
class KeyPressed:public ICoreWebView2AcceleratorKeyPressedEventHandler{
    ULONG m_ref=1;
public:
    ULONG   STDMETHODCALLTYPE AddRef()  override{return ++m_ref;}
    ULONG   STDMETHODCALLTYPE Release() override{return --m_ref?m_ref:(delete this,0u);}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r,void**p)override{
        if(IsEqualIID(r,IID_IUnknown)||IsEqualIID(r,IID_ICoreWebView2AcceleratorKeyPressedEventHandler))
        {*p=this;AddRef();return S_OK;}*p=nullptr;return E_NOINTERFACE;}
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2Controller*,ICoreWebView2AcceleratorKeyPressedEventArgs*a)override{
        COREWEBVIEW2_KEY_EVENT_KIND kind;UINT key=0;
        a->get_KeyEventKind(&kind);a->get_VirtualKey(&key);
        bool ctrl=(GetKeyState(VK_CONTROL)&0x8000)&&!(GetKeyState(VK_MENU)&0x8000);
        if(kind==COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN&&ctrl&&IsShortcut(key)){
            a->put_Handled(TRUE);
            PostMessage(g_hwnd,WM_SHORTCUT,key,0); // act after this event returns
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
                if(idx==g_activeTab)SetWindowText(g_hwnd,(tab->title+L" \u2013 SafiWin").c_str());
                RECT r={0,TOOLBAR_H,32767,CHROME_H};InvalidateRect(g_hwnd,&r,FALSE);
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
        if(FAILED(hr)){MessageBox(g_hwnd,L"WebView2 controller failed.",L"SafiWin",MB_OK|MB_ICONERROR);return hr;}
        tab->controller=ctrl;ctrl->AddRef();
        ctrl->get_CoreWebView2(&tab->webview);
        ICoreWebView2Settings*s=nullptr;
        if(SUCCEEDED(tab->webview->get_Settings(&s))&&s){
            s->put_IsStatusBarEnabled(FALSE);
            s->put_AreDefaultContextMenusEnabled(TRUE);
            s->Release();
        }
        EventRegistrationToken tok;
        // WebView2 keeps its own reference, so release ours after registering.
        auto*nav=new NavCompleted(m_id);tab->webview->add_NavigationCompleted(nav,&tok);nav->Release();
        auto*src=new SourceChanged(m_id);tab->webview->add_SourceChanged(src,&tok);src->Release();
        auto*ttl=new TitleChanged(m_id);tab->webview->add_DocumentTitleChanged(ttl,&tok);ttl->Release();
        auto*key=new KeyPressed();ctrl->add_AcceleratorKeyPressed(key,&tok);key->Release();
        if(m_url==L"safiwin://newtab"||m_url.empty())LoadHomepage(tab->webview);
        else tab->webview->Navigate(m_url.c_str());
        if(TabIdx(m_id)==g_activeTab)UpdateBounds();
        else ctrl->put_IsVisible(FALSE);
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
            MessageBox(m_hwnd,L"WebView2 Runtime not found.\nGet it at: https://developer.microsoft.com/microsoft-edge/webview2/",L"SafiWin",MB_OK|MB_ICONERROR);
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
        SetWindowText(g_hwnd,(g_tabs[idx].title+L" \u2013 SafiWin").c_str());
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
        SetWindowText(g_hwnd,(g_tabs[g_activeTab].title+L" \u2013 SafiWin").c_str());
        UpdateToolbarButtons();
    }
    InvalidateRect(g_hwnd,nullptr,FALSE);
}

static void CreateNewTab(std::wstring url){
    if(g_activeTab>=0&&g_activeTab<(int)g_tabs.size())
        if(g_tabs[g_activeTab].controller)g_tabs[g_activeTab].controller->put_IsVisible(FALSE);
    Tab t;t.id=g_nextTabId++;
    t.url=url.empty()?L"safiwin://newtab":url;
    g_tabs.push_back(t);
    g_activeTab=(int)g_tabs.size()-1;
    SetWindowText(g_addrBar,t.url==L"safiwin://newtab"?L"safiwin://newtab":t.url.c_str());
    SetWindowText(g_hwnd,L"New Tab \u2013 SafiWin");
    UpdateBounds();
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


// ── SafiWin toolbar icon drawing ──────────────────────────────
static void DrawToolbarGlyph(HDC dc, int id, const RECT& rc, bool disabled) {
    const wchar_t* name =
        id==ID_BACK        ? L"back" :
        id==ID_FORWARD     ? L"forward" :
        id==ID_REFRESH     ? L"reload" :
        id==ID_SIDEBAR_BTN ? L"sidebar" :
        id==ID_SHARE_BTN   ? L"share" : L"new-tab";
    DrawIconFile(dc,name,rc,id==ID_REFRESH?16:20,disabled?80:255);
}

static void DrawToolbarButton(const DRAWITEMSTRUCT* dis) {
    if(!dis) return;
    HDC dc=dis->hDC; RECT rc=dis->rcItem;
    bool pressed=(dis->itemState & ODS_SELECTED)!=0;
    bool disabled=(dis->itemState & ODS_DISABLED)!=0;
    COLORREF base=dis->CtlID==ID_REFRESH?COL_ADDR_BG:COL_CHROME; // reload sits in the address bar
    COLORREF bg=pressed?COL_TAB_HOV:base;
    HBRUSH brush=CreateSolidBrush(bg);
    FillRect(dc,&rc,brush); DeleteObject(brush);
    DrawToolbarGlyph(dc,(int)dis->CtlID,rc,disabled);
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

        g_sidebarBtn=CreateWindow(L"BUTTON",L"Sidebar",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,10,10,30,28,hwnd,(HMENU)ID_SIDEBAR_BTN,nullptr,nullptr);
        g_back      =CreateWindow(L"BUTTON",L"Back",   WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,52,10,30,28,hwnd,(HMENU)ID_BACK,       nullptr,nullptr);
        g_forward   =CreateWindow(L"BUTTON",L"Forward",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,84,10,30,28,hwnd,(HMENU)ID_FORWARD,    nullptr,nullptr);
        g_refresh   =CreateWindow(L"BUTTON",L"Reload", WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,0, 12,26,24,hwnd,(HMENU)ID_REFRESH,    nullptr,nullptr);
        g_addrBar   =CreateWindowEx(0,L"EDIT",L"safiwin://newtab",WS_CHILD|WS_VISIBLE|ES_AUTOHSCROLL|ES_CENTER,140,15,400,18,hwnd,(HMENU)ID_ADDRESS,nullptr,nullptr);
        g_shareBtn  =CreateWindow(L"BUTTON",L"Share",  WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,0, 10,30,28,hwnd,(HMENU)ID_SHARE_BTN,  nullptr,nullptr);

        g_newTabBtn =CreateWindow(L"BUTTON",L"New Tab",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,0, 10,30,28,hwnd,(HMENU)ID_NEWTAB,     nullptr,nullptr);

        SendMessage(g_addrBar,WM_SETFONT,(WPARAM)g_font,TRUE);

        g_addrOrig=(WNDPROC)SetWindowLongPtr(g_addrBar,GWLP_WNDPROC,(LONG_PTR)AddrProc);
        // Keep cookies, history and logins in AppData, never in the project folder.
        wchar_t appData[MAX_PATH]={};
        DWORD len=GetEnvironmentVariableW(L"LOCALAPPDATA",appData,MAX_PATH);
        std::wstring dataDir=(len>0&&len<MAX_PATH)?std::wstring(appData)+L"\\SafiWin":L"";
        auto*env=new EnvCreated(hwnd);
        CreateCoreWebView2EnvironmentWithOptions(nullptr,dataDir.empty()?nullptr:dataDir.c_str(),nullptr,env);
        env->Release();
        return 0;}

    case WM_SIZE:{
        int w=LOWORD(lp);
        int pw=(std::max)(120,(std::min)(640,w-260));
        int px=(std::max)(122,(w-pw)/2);
        g_pill={px,8,px+pw,40};
        SetWindowPos(g_addrBar,  nullptr,px+34,16,pw-68,17,SWP_NOZORDER);
        SetWindowPos(g_refresh,  nullptr,px+pw-30,12,26,24,SWP_NOZORDER);
        SetWindowPos(g_shareBtn, nullptr,w-74,10,30,28,SWP_NOZORDER);
        SetWindowPos(g_newTabBtn,nullptr,w-40,10,30,28,SWP_NOZORDER);
        UpdateBounds();InvalidateRect(hwnd,nullptr,TRUE);
        return 0;}

    case WM_SHORTCUT:
        if(wp=='T')CreateNewTab();
        else if(wp=='W'){if(g_activeTab>=0)CloseTab(g_activeTab);}
        else if(wp=='L'){SetFocus(g_addrBar);SendMessage(g_addrBar,EM_SETSEL,0,-1);}
        else if(wp=='R')SendMessage(hwnd,WM_COMMAND,ID_REFRESH,0);
        return 0;

    case WM_DRAWITEM:
        DrawToolbarButton((const DRAWITEMSTRUCT*)lp);
        return TRUE;

    case WM_PAINT:{
        PAINTSTRUCT ps;HDC dc=BeginPaint(hwnd,&ps);
        RECT rc;GetClientRect(hwnd,&rc);
        RECT chr={0,0,rc.right,CHROME_H};FillRect(dc,&chr,g_brChrome);
        FillRound(dc,g_pill,COL_ADDR_BG,COL_ADDR_BG,18);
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
        if(y>=TOOLBAR_H&&y<CHROME_H){
            int t=HitTestTab(x,y);
            if(t>=0){if(IsCloseHit(x,y,t))CloseTab(t);else SwitchToTab(t);}
            return 0;
        }
        if(g_sidebarVisible&&x<SIDEBAR_W&&y>=CHROME_H+44){
            int i=(y-(CHROME_H+44))/30;
            if(i>=0&&i<(int)g_bookmarks.size())NavigateTo(g_bookmarks[i].url);
            return 0;
        }
        return 0;}

    case WM_MOUSEMOVE:{
        int x=(int)(short)LOWORD(lp),y=(int)(short)HIWORD(lp);
        int old=g_hoverTab;
        g_hoverTab=HitTestTab(x,y);
        if(g_hoverTab!=old){RECT r={0,TOOLBAR_H,32767,CHROME_H};InvalidateRect(hwnd,&r,FALSE);}
        TRACKMOUSEEVENT tme={sizeof(tme),TME_LEAVE,hwnd,0};TrackMouseEvent(&tme);
        return 0;}

    case WM_MOUSELEAVE:
        g_hoverTab=-1;{RECT r={0,TOOLBAR_H,32767,CHROME_H};InvalidateRect(hwnd,&r,FALSE);}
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
        case ID_NEWTAB:
            CreateNewTab();
            break;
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
            if(g_activeTab>=0&&(g_tabs[g_activeTab].url.rfind(L"https://",0)==0||g_tabs[g_activeTab].url.rfind(L"http://",0)==0))
                ShellExecute(nullptr,L"open",g_tabs[g_activeTab].url.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
            break;
        case ID_BM_ADD:
            if(g_activeTab>=0&&g_tabs[g_activeTab].url!=L"safiwin://newtab"){
                g_bookmarks.push_back({g_tabs[g_activeTab].url,g_tabs[g_activeTab].title});
                if(g_sidebarVisible)InvalidateRect(hwnd,nullptr,FALSE);
            }break;
        }
        return 0;

    case WM_CTLCOLOREDIT:
        if((HWND)lp==g_addrBar){
            SetBkColor((HDC)wp,COL_ADDR_BG);
            SetTextColor((HDC)wp,COL_TEXT);
            return(LRESULT)g_brAddr;
        }
        SetBkColor((HDC)wp,COL_CHROME);
        SetTextColor((HDC)wp,COL_TEXT);
        return(LRESULT)g_brChrome;
    case WM_CTLCOLORBTN:
    case WM_CTLCOLORSTATIC:
        SetBkColor((HDC)wp,COL_CHROME);
        SetTextColor((HDC)wp,COL_TEXT);
        return(LRESULT)g_brChrome;

    case WM_DESTROY:
        for(auto&t:g_tabs){
            if(t.webview)t.webview->Release();
            if(t.controller){t.controller->Close();t.controller->Release();}
        }
        if(g_env)g_env->Release();
        DeleteObject(g_brChrome);DeleteObject(g_brAddr);DeleteObject(g_brSidebar);
        DeleteObject(g_font);DeleteObject(g_boldFont);
        PostQuitMessage(0);return 0;
    }
    return DefWindowProc(hwnd,msg,wp,lp);
}

// ── WinMain ───────────────────────────────────────────────────
int WINAPI WinMain(HINSTANCE hInst,HINSTANCE,LPSTR,int nShow){
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    InitCommonControls();
    Gdiplus::GdiplusStartupInput gdiInput;ULONG_PTR gdiToken=0;
    Gdiplus::GdiplusStartup(&gdiToken,&gdiInput,nullptr);
    WNDCLASSEX wc={sizeof(wc)};
    wc.lpfnWndProc=WndProc;wc.hInstance=hInst;
    wc.hCursor=LoadCursor(nullptr,IDC_ARROW);
    wc.hbrBackground=CreateSolidBrush(COL_CHROME);
    wc.lpszClassName=L"SafiWinBrowser";
    HICON appIcon=(HICON)LoadImageW(nullptr,(ExeDir()+L"assets\\safiwin.ico").c_str(),IMAGE_ICON,0,0,LR_LOADFROMFILE|LR_DEFAULTSIZE);
    if(!appIcon) appIcon=LoadIcon(nullptr,IDI_APPLICATION);
    wc.hIcon=appIcon;
    wc.hIconSm=appIcon;
    RegisterClassEx(&wc);
    HWND hwnd=CreateWindowEx(0,L"SafiWinBrowser",L"SafiWin",
        WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,1280,820,
        nullptr,nullptr,hInst,nullptr);
    if(appIcon) { SendMessage(hwnd,WM_SETICON,ICON_BIG,(LPARAM)appIcon); SendMessage(hwnd,WM_SETICON,ICON_SMALL,(LPARAM)appIcon); }
    ShowWindow(hwnd,nShow);UpdateWindow(hwnd);
    MSG msg;
    while(GetMessage(&msg,nullptr,0,0)){
        // Keyboard shortcuts while the toolbar or window has focus
        if(msg.message==WM_KEYDOWN&&(GetKeyState(VK_CONTROL)&0x8000)&&!(GetKeyState(VK_MENU)&0x8000)&&IsShortcut(msg.wParam)){
            SendMessage(hwnd,WM_SHORTCUT,msg.wParam,0);continue;
        }
        TranslateMessage(&msg);DispatchMessage(&msg);
    }
    if(appIcon && appIcon!=LoadIcon(nullptr,IDI_APPLICATION)) DestroyIcon(appIcon);
    Gdiplus::GdiplusShutdown(gdiToken);
    CoUninitialize();
    return(int)msg.wParam;
}
