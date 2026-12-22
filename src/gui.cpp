// SPDX-License-Identifier: GPL-3.0-only
#include "platform.hpp"
#include "resource_ids.h"
#include "limit_session.hpp"
#include "presets.hpp"
#include <commdlg.h>
#include <windowsx.h>
#include <shlobj.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <commctrl.h>
#include "palettes.hpp"
#include "ui_geometry.hpp"
#include "windows_startup.hpp"
#include <iomanip>
#include <memory>
#include <functional>
#include <sstream>
#include <string_view>
#include <cwchar>
#include <iterator>
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace {
constexpr UINT done_msg=WM_APP+1,tray_msg=WM_APP+2,poll_state_msg=WM_APP+3,restore_instance_msg=WM_APP+4;
UINT taskbar_created{};
HICON app_icon(bool use_small_icon){
    const int x=GetSystemMetrics(use_small_icon?SM_CXSMICON:SM_CXICON);
    const int y=GetSystemMetrics(use_small_icon?SM_CYSMICON:SM_CYICON);
    auto h=static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDI_ZENCORE),
        IMAGE_ICON,x,y,LR_SHARED));
    return h?h:LoadIconW(nullptr,IDI_APPLICATION);
}
constexpr int id_apply=100,id_restore=101,id_save=103,
              id_top=105,id_lang=106,id_profile=108,id_page_limits=109,id_tune_apply=110,id_tune_restore=111,id_bulk=112,id_theme=113,id_interval=114,id_reset=115,id_tray=116,id_scale=117,id_snap=118,id_autostart=119,id_start_min=120,id_page_advanced=121,id_start_profile=122;
struct SnapContext {HWND self;zen::ui::Rect proposed;zen::ui::Snap* snap;};
BOOL CALLBACK snap_candidate(HWND w,LPARAM data){
    auto& c=*reinterpret_cast<SnapContext*>(data);
    if(w==c.self||!IsWindowVisible(w)||IsIconic(w)||IsZoomed(w)||w==GetDesktopWindow()||
       w==GetShellWindow()||GetWindow(w,GW_OWNER)||
       (GetWindowLongPtrW(w,GWL_EXSTYLE)&WS_EX_TOOLWINDOW))return TRUE;
    DWORD cloaked=0;if(SUCCEEDED(DwmGetWindowAttribute(w,DWMWA_CLOAKED,&cloaked,sizeof(cloaked)))&&cloaked)return TRUE;
    RECT r{};if(FAILED(DwmGetWindowAttribute(w,DWMWA_EXTENDED_FRAME_BOUNDS,&r,sizeof(r)))&&!GetWindowRect(w,&r))return TRUE;
    if(r.right>r.left&&r.bottom>r.top)c.snap->window(c.proposed,{r.left,r.top,r.right,r.bottom});
    return TRUE;
}
void snap_window(HWND h,RECT& r){
    RECT outer{},visible{},inset{};
    if(GetWindowRect(h,&outer)&&SUCCEEDED(DwmGetWindowAttribute(h,DWMWA_EXTENDED_FRAME_BOUNDS,&visible,sizeof(visible))))
        inset={visible.left-outer.left,visible.top-outer.top,outer.right-visible.right,outer.bottom-visible.bottom};
    zen::ui::Rect proposed{r.left+inset.left,r.top+inset.top,r.right-inset.right,r.bottom-inset.bottom};
    zen::ui::Snap snap(MulDiv(12,int(GetDpiForWindow(h)),96));
    MONITORINFO mi{sizeof(mi)};
    auto monitor=MonitorFromRect(&r,MONITOR_DEFAULTTONEAREST);
    if(GetMonitorInfoW(monitor,&mi))snap.work(proposed,{mi.rcWork.left,mi.rcWork.top,mi.rcWork.right,mi.rcWork.bottom});
    SnapContext context{h,proposed,&snap};EnumWindows(snap_candidate,reinterpret_cast<LPARAM>(&context));
    OffsetRect(&r,snap.dx,snap.dy);
}
struct Snapshot {
    LimitValues active{};
    LimitRequest fused{};
    Value load,x3d,normal,tctl,ccd0,ccd1,watts,ppt,tdc,edc,boost,scalar,temp_limit,temp_fuse;
    std::array<Value,16> co{};
    bool good{},baseline_only{};
    int x3d_ccd=-1;
};
struct Engine {
    std::unique_ptr<Pawn> amd,smu;
    std::vector<L3> domains;
    std::unique_ptr<Loads> loads;
    Power power;
    LimitRequest fused{};
    Value boost,scalar,temp_fuse;
    std::array<Value,16> co{};
    void init() {
        auto cpu=identify();
        domains=cache_domains();
        if(!cpu.supported()||cpu.stepping!=0||GetActiveProcessorGroupCount()!=1||
           GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)!=32||domains.size()!=2||
           os_cores().size()!=16||domains[0].group||domains[1].group||
           std::popcount(domains[0].mask)!=16||std::popcount(domains[1].mask)!=16||
           (domains[0].mask&domains[1].mask)||
           !((domains[0].mib==96&&domains[1].mib==32)||(domains[0].mib==32&&domains[1].mib==96)))
            throw std::runtime_error("Unsupported CPU/topology");
        PciLock lock;
        auto a=std::make_unique<Pawn>(Pawn::Module::Amd);
        auto s=std::make_unique<Pawn>(Pawn::Module::Smu);
        if(s->code()!=17||!write_firmware(s->version(),s->resolve()))
            throw std::runtime_error("Expected SMU 625700 / PM 620205");
        power={};power.exp=unsigned((a->energy_unit()>>8)&31);
        loads=std::make_unique<Loads>(domains);
        fused=read_fused(*s);temp_fuse=read_temp_fuse(*s);
        try{boost=bounded(s->boost_limit(),1,10000);}catch(...){boost={};}
        try{scalar=zen::scalar(s->scalar_bits());}catch(...){scalar={};}
        for(unsigned i=0;i<16;++i)try{co[i]=curve(s->curve_offset(i));}catch(...){co[i]={};}
        amd=std::move(a);smu=std::move(s);
    }
    Snapshot sample(bool refresh=false) {
        if(!smu||!amd) init();
        Snapshot r;
        if(loads->collect()) {
            r.load=loads->total();
            for(auto& d:domains) (d.mib==96?r.x3d:r.normal)=loads->domain(d);
        }
        try {
            PciLock lock;
            auto p=decode_limits(0x620205,smu->snapshot(0x994));
            r.active=active_limits(p);r.ppt=p.ppt;r.tdc=p.tdc;r.edc=p.edc_alt;r.temp_limit=p.temp_limit;
            r.tctl=zen::tctl(amd->temperature_register(0));
            r.ccd0=ccd(amd->temperature_register(1));r.ccd1=ccd(amd->temperature_register(2));
            if(refresh) {
                fused=read_fused(*smu);temp_fuse=read_temp_fuse(*smu);
                try{boost=bounded(smu->boost_limit(),1,10000);}catch(...){boost={};}
                try{scalar=zen::scalar(smu->scalar_bits());}catch(...){scalar={};}
                for(unsigned i=0;i<16;++i)try{co[i]=curve(smu->curve_offset(i));}catch(...){co[i]={};}
            }
        } catch(...) {smu.reset();amd.reset();throw;}
        try{r.watts=power.read(*amd);}catch(...){power.seeded=false;}
        // domains[] jest posortowane wg masek: pierwsza domena L3 = CCD0.
        for(unsigned i=0;i<domains.size()&&i<2;++i)if(domains[i].mib==96)r.x3d_ccd=int(i);
        r.fused=fused;r.temp_fuse=temp_fuse;r.boost=boost;r.scalar=scalar;r.co=co;r.good=true;return r;
    }
};
std::wstring wide(std::string_view s){if(s.empty())return {};int n=MultiByteToWideChar(CP_UTF8,0,s.data(),int(s.size()),nullptr,0);if(!n)return L"Error";std::wstring w(n,L'\0');MultiByteToWideChar(CP_UTF8,0,s.data(),int(s.size()),w.data(),n);return w;}
std::wstring fmt(Value x,int digits=1){if(!x)return L"N/A";std::wostringstream s;s<<std::fixed<<std::setprecision(digits)<<*x;return s.str();}
std::wstring limits_text(const LimitValues& v){return L"PPT "+std::to_wstring(v[0])+L" W   TDC "+std::to_wstring(v[1])+L" A   EDC "+std::to_wstring(v[2])+L" A";}
std::filesystem::path user_folder() {
    PWSTR path=nullptr;
    auto hr=SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&path);
    if(FAILED(hr)||!path){if(path)CoTaskMemFree(path);throw std::runtime_error("LocalAppData unavailable");}
    std::filesystem::path result(path);CoTaskMemFree(path);result/=L"ZenCore-Test";
    return result; // Legacy INI migration only.
}
enum class Driver { ready, missing, stopped, denied };
// Tylko otwiera i zamyka urządzenie oraz pyta o usługę; niczego nie zmienia.
Driver driver_state(){
    Handle device(CreateFileW(L"\\\\?\\GLOBALROOT\\Device\\PawnIO",GENERIC_READ|GENERIC_WRITE,
        FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr));
    if(device.valid())return Driver::ready;
    const DWORD code=GetLastError();
    if(code==ERROR_ACCESS_DENIED)return Driver::denied;
    if(code!=ERROR_FILE_NOT_FOUND&&code!=ERROR_PATH_NOT_FOUND)return Driver::ready; // inny błąd pokaże Engine
    bool installed=false;
    if(auto manager=OpenSCManagerW(nullptr,nullptr,SC_MANAGER_CONNECT)){
        if(auto service=OpenServiceW(manager,L"PawnIO",SERVICE_QUERY_STATUS)){installed=true;CloseServiceHandle(service);}
        CloseServiceHandle(manager);
    }
    return installed?Driver::stopped:Driver::missing;
}
struct Item {HWND hwnd{};int x,y,w,h,page;};
struct App {
    HWND window{};HFONT font{};UINT dpi=96;
    std::vector<Item> items;
    HWND header{},fw{},g_limits{},g_live{},h_active{},h_new{},h_fused{},apply{},restore{},profile{},save{},top{},lang{},status{},autostart_check{},start_min_check{},startup_profile_box{},startup_profile_label{};
    std::array<HWND,4> live_rows{};
    std::array<HWND,2> x3d_labels{};
    std::array<HWND,3> active{},edits{},fuses{},limit_labels{};
    std::array<HWND,19> tune_active{},tune_edits{};
    HWND limits_tab{},advanced_tab{},tune_group{},co_group{},tune_restore{},tune_apply{},bulk{},bulk_edit{},theme_box{},scale_box{},snap_check{},interval_box{},reset{},tray_check{},tune_head_active{},tune_head_new{},fuse_temp_label{},range_note{};
    int page=0,adding_page=0;unsigned interval=1000;
    int theme_index=6,scale_percent=0;
    bool snap_enabled=true,tray_enabled=true,tray_added=false,tune_seeded=false,advanced_write=false;
    HBRUSH bg_brush{},edit_brush{};
    RangeStats temperature_stats,power_stats;
    bool pl=true,busy=false,modal=false,seeded=false,writing=false,closing=false;
    bool ui_ready=false,poll_timer=false,resume_poll=true,refresh_due=false;
    bool ini_writable=false,autostart=false,start_minimized=false,startup_query_ok=true;
    int startup_choice=0;
    bool startup_write=false;
    std::wstring startup_notice;
    ULONGLONG status_hold=0;
    int queued=0; // Zastosuj kliknięte w trakcie odczytu
    std::optional<WriteTarget> startup_requested;
    std::filesystem::path folder,ini,exe_path;
    std::wstring config_error;
    Engine engine;
    Snapshot current,pending;
    std::wstring error,last_write_error;
    std::optional<WriteTarget> write_target;
    ReadbackState last_readback=ReadbackState::waiting;
    bool worker_transaction_verified=false,verified_before_telemetry=false;
    std::thread worker;
    ~App(){if(worker.joinable())worker.join();if(bg_brush)DeleteObject(bg_brush);if(edit_brush)DeleteObject(edit_brush);}
    const wchar_t* tr(const wchar_t* pol,const wchar_t* en)const{return pl?pol:en;}
    int sc(int n)const{return zen::ui::pixels(n,scale_percent,int(dpi));}
    const zen::ui::Palette& pal()const{return zen::ui::palettes[theme_index];}
    COLORREF border()const{return zen::ui::palette_borders[theme_index];}
    void resize_window(const RECT* anchor=nullptr){
        RECT r{0,0,sc(zen::ui::window_width),sc(zen::ui::window_height)};
        AdjustWindowRectExForDpi(&r,DWORD(GetWindowLongPtrW(window,GWL_STYLE)),FALSE,DWORD(GetWindowLongPtrW(window,GWL_EXSTYLE)),dpi);
        RECT pos{};GetWindowRect(window,&pos);if(anchor)pos=*anchor;
        int w=r.right-r.left,h=r.bottom-r.top;
        MONITORINFO mi{sizeof(mi)};if(GetMonitorInfoW(MonitorFromRect(&pos,MONITOR_DEFAULTTONEAREST),&mi)){
            pos.left=std::max(mi.rcWork.left,std::min(pos.left,mi.rcWork.right-w));
            pos.top=std::max(mi.rcWork.top,std::min(pos.top,mi.rcWork.bottom-h));
        }
        SetWindowPos(window,nullptr,pos.left,pos.top,w,h,SWP_NOZORDER|SWP_NOACTIVATE);
    }
    // Ramki EDIT i COMBOBOX w kolorach motywu zamiast systemowych krawędzi 3D.
    void paint_edit_frame(HWND h)const{
        HDC dc=GetWindowDC(h);if(!dc)return;
        RECT r{};GetWindowRect(h,&r);OffsetRect(&r,-r.left,-r.top);
        auto b=CreateSolidBrush(GetFocus()==h?pal().accent:border());FrameRect(dc,&r,b);DeleteObject(b);
        InflateRect(&r,-1,-1);b=CreateSolidBrush(pal().field);FrameRect(dc,&r,b);DeleteObject(b);
        ReleaseDC(h,dc);
    }
    void paint_combo_frame(HWND h)const{
        COMBOBOXINFO info{sizeof(info)};if(!GetComboBoxInfo(h,&info))return;
        HDC dc=GetDC(h);if(!dc)return;
        RECT r{};GetClientRect(h,&r);
        RECT button=info.rcButton;
        auto b=CreateSolidBrush(pal().button);FillRect(dc,&button,b);DeleteObject(b);
        const int cx=(button.left+button.right)/2,cy=(button.top+button.bottom)/2,d=sc(4);
        const COLORREF arrow_color=IsWindowEnabled(h)?pal().fg:zen::ui::mix(pal().fg,pal().button,1,2);
        POINT arrow[]{{cx-d,cy-d/2},{cx+d,cy-d/2},{cx,cy+d/2}};
        auto brush=CreateSolidBrush(arrow_color);auto pen=CreatePen(PS_SOLID,1,arrow_color);
        auto old_brush=SelectObject(dc,brush);auto old_pen=SelectObject(dc,pen);
        Polygon(dc,arrow,3);
        SelectObject(dc,old_brush);SelectObject(dc,old_pen);DeleteObject(brush);DeleteObject(pen);
        b=CreateSolidBrush(GetFocus()==h?pal().accent:border());FrameRect(dc,&r,b);DeleteObject(b);
        InflateRect(&r,-1,-1);b=CreateSolidBrush(pal().field);FrameRect(dc,&r,b);DeleteObject(b);
        ReleaseDC(h,dc);
    }
    // Stałe kolory wielkości; osobny, ciemniejszy wariant dla motywu Light.
    enum class Ink { load, temp, ppt, tdc, edc };
    COLORREF ink(Ink k)const{
        constexpr COLORREF dark[]{RGB(126,211,130),RGB(255,128,112),RGB(255,190,80),RGB(80,205,220),RGB(188,160,255)};
        constexpr COLORREF light[]{RGB(30,125,50),RGB(190,45,35),RGB(165,95,0),RGB(0,115,135),RGB(105,70,180)};
        return (theme_index==6?light:dark)[static_cast<int>(k)];
    }
    COLORREF static_color(HWND h)const{
        for(int i=0;i<3;++i)if(h==limit_labels[i]||h==active[i])
            return ink(static_cast<Ink>(static_cast<int>(Ink::ppt)+i));
        return pal().fg;
    }
    // Wiersz telemetrii: etykiety w kolorze motywu, liczby w kolorze wielkości.
    void draw_telemetry(HDC dc,const RECT& r,const std::wstring& text)const{
        int x=r.left;COLORREF current_ink=pal().fg;
        for(size_t pos=0;pos<text.size();){
            size_t end=text.find(L' ',pos);
            if(end==std::wstring::npos)end=text.size();
            const std::wstring word=text.substr(pos,end-pos);
            while(end<text.size()&&text[end]==L' ')++end;
            if(word==L"CPU:"||word==L"X3D:"||word==L"32M:")current_ink=ink(Ink::load);
            else if(word==L"Tctl:"||word==L"Tctl"||word==L"CCD0:"||word==L"CCD1:")current_ink=ink(Ink::temp);
            else if(word==L"MSR"||word==L"MSR:"||word==L"PPT:")current_ink=ink(Ink::ppt);
            else if(word==L"TDC:")current_ink=ink(Ink::tdc);
            else if(word==L"EDC:")current_ink=ink(Ink::edc);
            const bool value=word.starts_with(L"N/A")||
                (word.find(L'.')!=std::wstring::npos&&word.find_first_of(L"0123456789")!=std::wstring::npos);
            SetTextColor(dc,value?current_ink:pal().fg);
            const std::wstring part=text.substr(pos,end-pos);
            SIZE size{};GetTextExtentPoint32W(dc,part.c_str(),int(part.size()),&size);
            TextOutW(dc,x,r.top,part.c_str(),int(part.size()));
            x+=size.cx;pos=end;
        }
    }
    static LRESULT CALLBACK themed_child(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR kind,DWORD_PTR ref){
        auto* a=reinterpret_cast<App*>(ref);
        if(msg==WM_NCDESTROY){RemoveWindowSubclass(h,themed_child,kind);return DefSubclassProc(h,msg,wp,lp);}
        if(!a->bg_brush)return DefSubclassProc(h,msg,wp,lp);
        if(kind==4){
            auto result=DefSubclassProc(h,msg,wp,lp);
            if(msg==WM_SETFOCUS||msg==WM_KILLFOCUS)RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_FRAME);
            if(msg==WM_NCPAINT)a->paint_edit_frame(h);
            return result;
        }
        if(kind==5){
            auto result=DefSubclassProc(h,msg,wp,lp);
            if(msg==WM_PAINT||msg==WM_SETFOCUS||msg==WM_KILLFOCUS||msg==WM_ENABLE||msg==CB_SETCURSEL||
                msg==CB_SHOWDROPDOWN||msg==WM_LBUTTONDOWN||msg==WM_LBUTTONUP||msg==WM_CAPTURECHANGED||
                msg==WM_KEYDOWN||(msg==WM_MOUSEMOVE&&(wp&MK_LBUTTON)))a->paint_combo_frame(h);
            return result;
        }
        if(msg==WM_ERASEBKGND)return 1;
        if(msg==WM_PAINT){
            PAINTSTRUCT ps{};HDC dc=BeginPaint(h,&ps);RECT r{};GetClientRect(h,&r);
            POINT pt{};MapWindowPoints(h,a->window,&pt,1);
            auto old=SelectObject(dc,a->font?reinterpret_cast<HGDIOBJ>(a->font):GetStockObject(DEFAULT_GUI_FONT));
            SetBkMode(dc,TRANSPARENT);SetTextColor(dc,IsWindowEnabled(h)?a->pal().fg:zen::ui::mix(a->pal().fg,a->pal().bg,1,2));
            wchar_t label[512]{};GetWindowTextW(h,label,512);
            if(kind==1){
                a->paint_background(dc,r,pt.y);
                auto style=GetWindowLongPtrW(h,GWL_STYLE);UINT flags=DT_SINGLELINE|DT_NOPREFIX;
                if((style&SS_TYPEMASK)==SS_CENTER)flags|=DT_CENTER;
                if(style&SS_ENDELLIPSIS)flags|=DT_END_ELLIPSIS;
                if(std::find(a->live_rows.begin(),a->live_rows.end(),h)!=a->live_rows.end())
                    a->draw_telemetry(dc,r,label);
                else{SetTextColor(dc,a->static_color(h));DrawTextW(dc,label,-1,&r,flags);}
            }else if(kind==2){
                // Group border/title only; the children are siblings, not owned
                // by the group box, and their backgrounds must not be erased.
                RECT box=r;box.top+=a->sc(8);auto b=CreateSolidBrush(a->border());FrameRect(dc,&box,b);DeleteObject(b);
                RECT title{r.left+a->sc(9),r.top,r.right,r.top+a->sc(20)};
                RECT measured=title;DrawTextW(dc,label,-1,&measured,DT_CALCRECT|DT_SINGLELINE|DT_NOPREFIX);
                RECT back{title.left-a->sc(3),title.top, std::min(r.right,measured.right+a->sc(3)),title.bottom};
                a->paint_background(dc,back,pt.y);
                if(h==a->g_limits||h==a->g_live)SetTextColor(dc,a->theme_index==6?a->pal().accent:zen::ui::mix(a->pal().value,RGB(255,255,255),1,3));
                DrawTextW(dc,label,-1,&title,DT_SINGLELINE|DT_NOPREFIX);
            }else{
                a->paint_background(dc,r,pt.y);
                int side=a->sc(14),y=(int(r.bottom)-side)/2;RECT box{0,y,side,y+side};
                bool checked=Button_GetCheck(h)==BST_CHECKED;
                auto b=CreateSolidBrush(checked?a->pal().accent:a->pal().field);FillRect(dc,&box,b);DeleteObject(b);
                b=CreateSolidBrush(a->border());FrameRect(dc,&box,b);DeleteObject(b);
                if(checked){auto pen=CreatePen(PS_SOLID,std::max(1,a->sc(2)),RGB(255,255,255));auto prev=SelectObject(dc,pen);
                    MoveToEx(dc,a->sc(3),y+a->sc(7),nullptr);LineTo(dc,a->sc(6),y+a->sc(10));LineTo(dc,a->sc(11),y+a->sc(4));SelectObject(dc,prev);DeleteObject(pen);}
                RECT text=r;text.left=side+a->sc(4);DrawTextW(dc,label,-1,&text,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
                if(GetFocus()==h){RECT focus=text;DrawFocusRect(dc,&focus);}
            }
            SelectObject(dc,old);EndPaint(h,&ps);return 0;
        }
        auto result=DefSubclassProc(h,msg,wp,lp);
        if(msg==WM_SETTEXT||msg==WM_ENABLE||msg==WM_SETFOCUS||msg==WM_KILLFOCUS||
            msg==BM_SETCHECK||msg==WM_LBUTTONUP||msg==WM_KEYUP||msg==WM_SETFONT)InvalidateRect(h,nullptr,FALSE);
        return result;
    }
    HWND add(const wchar_t* cls,const wchar_t* txt,DWORD style,int x,int y,int w,int h,int id=0,DWORD ex=0) {
        if(wcscmp(cls,L"BUTTON")==0&&(style&BS_TYPEMASK)!=BS_GROUPBOX&&(style&BS_TYPEMASK)!=BS_AUTOCHECKBOX)
            style=(style&~BS_TYPEMASK)|BS_OWNERDRAW;
        HWND c=CreateWindowExW(ex,cls,txt,WS_CHILD|WS_VISIBLE|style,sc(x),sc(y),sc(w),sc(h),window,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
        if(!c)winfail("Create GUI control");
        items.push_back({c,x,y,w,h,adding_page});
        UINT_PTR kind=wcscmp(cls,L"STATIC")==0?1:wcscmp(cls,L"BUTTON")==0&&(style&BS_TYPEMASK)==BS_GROUPBOX?2:wcscmp(cls,L"BUTTON")==0&&(style&BS_TYPEMASK)==BS_AUTOCHECKBOX?3:
            wcscmp(cls,L"EDIT")==0?4:wcscmp(cls,L"COMBOBOX")==0?5:0;
        if(kind)SetWindowSubclass(c,themed_child,kind,reinterpret_cast<DWORD_PTR>(this));
        return c;
    }
    void set(HWND c,const wchar_t* s){
        wchar_t old[512]{};GetWindowTextW(c,old,512);
        if(wcscmp(old,s)!=0)SetWindowTextW(c,s);
    }
    void set(HWND c,const std::wstring& s){set(c,s.c_str());}
    // Komunikat po akcji zostaje na pasku przez chwilę; passive() go nie nadpisze.
    bool status_held()const{return GetTickCount64()<status_hold;}
    void notify(const std::wstring& s,unsigned ms=6000){status_hold=GetTickCount64()+ms;set(status,s);}
    void passive(const std::wstring& s){if(!status_held())set(status,s);}
    void message(const std::wstring& s,UINT flags=MB_ICONINFORMATION){modal=true;MessageBoxW(window,s.c_str(),L"ZenCore-Test",MB_OK|flags);modal=false;PostMessageW(window,poll_state_msg,0,0);}
    void settings() {
        if(!ini_writable)return;
        if(!WritePrivateProfileStringW(L"UI",L"Language",pl?L"PL":L"EN",ini.c_str())||
           !WritePrivateProfileStringW(L"UI",L"Topmost",Button_GetCheck(top)==BST_CHECKED?L"1":L"0",ini.c_str())||
           !WritePrivateProfileStringW(L"UI",L"Theme",pal().name,ini.c_str())||
           !WritePrivateProfileStringW(L"UI",L"Scale",std::to_wstring(scale_percent).c_str(),ini.c_str())||
           !WritePrivateProfileStringW(L"UI",L"Snap",snap_enabled?L"1":L"0",ini.c_str())||
           !WritePrivateProfileStringW(L"UI",L"Tray",tray_enabled?L"1":L"0",ini.c_str())||
           !WritePrivateProfileStringW(L"UI",L"Interval",std::to_wstring(interval).c_str(),ini.c_str())||
           !WritePrivateProfileStringW(L"UI",L"StartMinimized",start_minimized?L"1":L"0",ini.c_str())||
           !WritePrivateProfileStringW(L"UI",L"StartWithWindows",autostart?L"1":L"0",ini.c_str()))
            {config_error=tr(L"Błąd zapisu INI",L"INI write failed");notify(config_error);}
    }
    const wchar_t* driver_text(Driver d)const{
        switch(d){
            case Driver::missing:return tr(L"Brak sterownika PawnIO",L"PawnIO driver not installed");
            case Driver::stopped:return tr(L"Sterownik PawnIO nie działa",L"PawnIO driver is not running");
            case Driver::denied:return tr(L"Brak dostępu do PawnIO – uruchom jako administrator",L"PawnIO access denied – run as administrator");
            default:return L"";
        }
    }
    bool check_driver(){
        const auto state=driver_state();
        if(state==Driver::ready)return true;
        std::wstring text=driver_text(state);
        text+=L".\n\n";
        if(state==Driver::missing)text+=tr(L"Program wymaga sterownika PawnIO do odczytu i zapisu.\nOtworzyć stronę pawnio.eu?",
            L"The program needs the PawnIO driver to read and write.\nOpen pawnio.eu?");
        else if(state==Driver::stopped)text+=tr(L"Uruchom ponownie komputer lub zainstaluj PawnIO ponownie.",L"Restart the computer or reinstall PawnIO.");
        else text+=tr(L"Zamknij program i uruchom go jako administrator.",L"Close the program and run it as administrator.");
        set(status,driver_text(state));
        modal=true;
        const int answer=MessageBoxW(window,text.c_str(),L"ZenCore-Test",
            (state==Driver::missing?MB_YESNO:MB_OK)|MB_ICONWARNING|MB_SETFOREGROUND);
        if(state==Driver::missing&&answer==IDYES)ShellExecuteW(window,L"open",L"https://pawnio.eu",nullptr,nullptr,SW_SHOWNORMAL);
        modal=false;PostMessageW(window,poll_state_msg,0,0);
        return false;
    }
    void create() {
        exe_path=zen::ui::executable_path();
        ini=exe_path.parent_path()/L"ZenCore-Test.ini";
        try{folder=user_folder();}catch(...){folder.clear();}
        bool new_ini=false;
        try{
            new_ini=zen::ui::prepare_portable_ini(ini,folder.empty()?std::filesystem::path{}:folder/L"ZenCore-Test.ini");
            ini_writable=true;
        }catch(const std::exception& e){config_error=wide(e.what());}
        try{autostart=zen::ui::startup_registered(exe_path);}catch(const std::exception& e){startup_query_ok=false;if(config_error.empty())config_error=wide(e.what());}
        try{
            start_minimized=GetPrivateProfileIntW(L"UI",L"StartMinimized",0,ini.c_str())==1;
            const auto saved_profile=GetPrivateProfileIntW(L"UI",L"StartupProfile",0,ini.c_str());
            if(saved_profile<=static_cast<unsigned>(startup_profile_count))
                startup_choice=static_cast<int>(saved_profile);
            wchar_t language[8]{};GetPrivateProfileStringW(L"UI",L"Language",L"PL",language,8,ini.c_str());pl=wcscmp(language,L"EN")!=0;
            theme_index=GetPrivateProfileIntW(L"UI",L"Dark",0,ini.c_str())==1?5:6;
            wchar_t name[64]{};GetPrivateProfileStringW(L"UI",L"Theme",L"",name,64,ini.c_str());
            for(int i=0;i<8;++i)if(wcscmp(name,zen::ui::palettes[i].name)==0)theme_index=i;
            scale_percent=zen::ui::scales[zen::ui::scale_index(int(GetPrivateProfileIntW(L"UI",L"Scale",0,ini.c_str())))];
            snap_enabled=GetPrivateProfileIntW(L"UI",L"Snap",1,ini.c_str())==1;
            tray_enabled=GetPrivateProfileIntW(L"UI",L"Tray",1,ini.c_str())==1;
            auto n=GetPrivateProfileIntW(L"UI",L"Interval",1000,ini.c_str());
            if(n==500||n==1000||n==2000||n==5000)interval=n;
        }catch(...){}
        header=add(L"STATIC",L"AMD Ryzen 9 9950X3D",0,12,6,492,20);
        fw=add(L"STATIC",L"SMU / PM: ...",0,12,27,492,20);
        limits_tab=add(L"BUTTON",L"",WS_TABSTOP,12,49,243,25,id_page_limits);
        advanced_tab=add(L"BUTTON",L"",WS_TABSTOP,261,49,243,25,id_page_advanced);
        adding_page=1;
        g_limits=add(L"BUTTON",L"",BS_GROUPBOX,8,79,500,140);
        h_active=add(L"STATIC",L"",SS_CENTER,122,96,96,18);
        h_new=add(L"STATIC",L"",SS_CENTER,240,96,104,18);
        h_fused=add(L"STATIC",L"",SS_CENTER,370,96,112,18);
        const wchar_t* labels[]={L"PPT [W]",L"TDC [A]",L"EDC [A]"};
        for(int i=0;i<3;++i){
            int y=115+i*23;
            limit_labels[i]=add(L"STATIC",labels[i],0,18,y+2,90,20);
            active[i]=add(L"STATIC",L"—",SS_CENTER,122,y+2,96,20);
            edits[i]=add(L"EDIT",L"",WS_TABSTOP|ES_NUMBER|ES_CENTER|ES_AUTOHSCROLL,250,y,84,21,200+i,WS_EX_CLIENTEDGE);
            SendMessageW(edits[i],EM_SETLIMITTEXT,4,0);
            fuses[i]=add(L"STATIC",L"—",SS_CENTER,370,y+2,112,20);
        }
        restore=add(L"BUTTON",L"",WS_TABSTOP,18,187,234,25,id_restore);
        apply=add(L"BUTTON",L"",WS_TABSTOP,258,187,240,25,id_apply);
        g_live=add(L"BUTTON",L"",BS_GROUPBOX,8,224,500,122);
        for(int i=0;i<4;++i)
            live_rows[i]=add(L"STATIC",L"",SS_LEFT|SS_NOPREFIX,18,246+i*22,i==3?366:480,19);
        reset=add(L"BUTTON",L"",WS_TABSTOP,397,312,101,19,id_reset);
        adding_page=2;
        tune_group=add(L"BUTTON",L"",BS_GROUPBOX,8,79,500,110);
        tune_head_active=add(L"STATIC",L"",SS_CENTER,164,98,100,18);
        tune_head_new=add(L"STATIC",L"",SS_CENTER,288,98,100,18);
        const wchar_t* tlabels[]={L"Tctl [°C]",L"Boost [MHz]",L"Scalar [x]"};
        for(unsigned i=0;i<3;++i){
            int y=117+22*int(i);
            add(L"STATIC",tlabels[i],0,18,y+2,140,20);
            tune_active[i]=add(L"STATIC",L"N/A",SS_CENTER,164,y+2,100,20);
            tune_edits[i]=add(L"EDIT",L"",WS_TABSTOP|ES_NUMBER|ES_CENTER,296,y,84,21,400+i,WS_EX_CLIENTEDGE);
            SendMessageW(tune_edits[i],EM_SETLIMITTEXT,5,0);
        }
        fuse_temp_label=add(L"STATIC",L"",0,390,119,106,20);
        co_group=add(L"BUTTON",L"",BS_GROUPBOX,8,190,500,130);
        for(int i=0;i<2;++i){
            add(L"STATIC",i?L"CCD1":L"CCD0",0,18,216+i*42,47,18);
            x3d_labels[i]=add(L"STATIC",L"",0,18,234+i*42,47,18);
        }
        for(unsigned i=0;i<16;++i){
            const auto cell=zen::ui::co_cell(i);
            tune_active[3+i]=add(L"STATIC",L"",SS_CENTER,cell.x,cell.y,cell.w,18);
            tune_edits[3+i]=add(L"EDIT",L"",WS_TABSTOP|ES_CENTER|ES_AUTOHSCROLL,cell.x+2,cell.y+18,cell.w-4,21,403+i,WS_EX_CLIENTEDGE);
            SendMessageW(tune_edits[3+i],EM_SETLIMITTEXT,4,0);
        }
        bulk_edit=add(L"EDIT",L"",WS_TABSTOP|ES_CENTER,18,294,48,21,450,WS_EX_CLIENTEDGE);
        SendMessageW(bulk_edit,EM_SETLIMITTEXT,4,0);
        bulk=add(L"BUTTON",L"",WS_TABSTOP,72,294,120,21,id_bulk);
        range_note=add(L"STATIC",L"CO: -30..0 | Scalar: 1..2x | Tctl: 60..95",0,200,296,298,19);
        tune_restore=add(L"BUTTON",L"",WS_TABSTOP,18,324,234,25,id_tune_restore);
        tune_apply=add(L"BUTTON",L"",WS_TABSTOP,258,324,240,25,id_tune_apply);
        adding_page=0;
        profile=add(L"COMBOBOX",L"",WS_TABSTOP|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_VSCROLL,12,352,328,240,id_profile);
        save=add(L"BUTTON",L"",WS_TABSTOP,346,352,158,25,id_save);
        top=add(L"BUTTON",L"",WS_TABSTOP|BS_AUTOCHECKBOX,12,382,148,23,id_top);
        tray_check=add(L"BUTTON",L"",WS_TABSTOP|BS_AUTOCHECKBOX,164,382,139,23,id_tray);
        lang=add(L"BUTTON",L"",WS_TABSTOP,307,382,91,23,id_lang);
        snap_check=add(L"BUTTON",L"",WS_TABSTOP|BS_AUTOCHECKBOX,404,382,100,23,id_snap);
        interval_box=add(L"COMBOBOX",L"",WS_TABSTOP|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS,12,410,94,125,id_interval);
        const wchar_t* rates[]={L"500 ms",L"1000 ms",L"2000 ms",L"5000 ms"};
        for(auto r:rates)SendMessageW(interval_box,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(r));
        SendMessageW(interval_box,CB_SETCURSEL,interval==500?0:interval==2000?2:interval==5000?3:1,0);
        theme_box=add(L"COMBOBOX",L"",WS_TABSTOP|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_VSCROLL,112,410,298,240,id_theme);
        for(auto& p:zen::ui::palettes)SendMessageW(theme_box,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(p.name));
        SendMessageW(theme_box,CB_SETCURSEL,theme_index,0);
        scale_box=add(L"COMBOBOX",L"",WS_TABSTOP|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_VSCROLL,416,410,88,280,id_scale);
        for(auto n:zen::ui::scales){auto t=n?std::to_wstring(n)+L"%":std::wstring(L"Auto");SendMessageW(scale_box,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(t.c_str()));}
        SendMessageW(scale_box,CB_SETCURSEL,zen::ui::scale_index(scale_percent),0);
        Button_SetCheck(snap_check,snap_enabled?BST_CHECKED:BST_UNCHECKED);
        autostart_check=add(L"BUTTON",L"",WS_TABSTOP|BS_AUTOCHECKBOX,12,438,238,23,id_autostart);
        start_min_check=add(L"BUTTON",L"",WS_TABSTOP|BS_AUTOCHECKBOX,258,438,246,23,id_start_min);
        Button_SetCheck(autostart_check,autostart?BST_CHECKED:BST_UNCHECKED);
        Button_SetCheck(start_min_check,start_minimized?BST_CHECKED:BST_UNCHECKED);
        startup_profile_label=add(L"STATIC",L"",0,12,469,220,20);
        startup_profile_box=add(L"COMBOBOX",L"",WS_TABSTOP|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_VSCROLL,237,465,267,200,id_start_profile);
        status=add(L"STATIC",L"",SS_ENDELLIPSIS,12,496,492,19);
        Button_SetCheck(tray_check,tray_enabled?BST_CHECKED:BST_UNCHECKED);
        if(!ini.empty()&&GetPrivateProfileIntW(L"UI",L"Topmost",0,ini.c_str())==1){
            Button_SetCheck(top,BST_CHECKED);SetWindowPos(window,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE);
        }
        translate();layout();resize_window();theme();show_page();enable();ui_ready=true;
        if(new_ini)settings();
        if(!config_error.empty())set(status,config_error);
        PostMessageW(window,poll_state_msg,0,0);
    }
    void layout(){
        auto f=CreateFontW(-sc(14),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,theme_index==6?CLEARTYPE_QUALITY:ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        for(auto& i:items){if(f)SendMessageW(i.hwnd,WM_SETFONT,reinterpret_cast<WPARAM>(f),TRUE);MoveWindow(i.hwnd,sc(i.x),sc(i.y),sc(i.w),sc(i.h),TRUE);
            if(i.hwnd==profile||i.hwnd==interval_box||i.hwnd==theme_box||i.hwnd==scale_box||i.hwnd==startup_profile_box){
                SendMessageW(i.hwnd,CB_SETITEMHEIGHT,0,sc(23));SendMessageW(i.hwnd,CB_SETITEMHEIGHT,WPARAM(-1),sc(20));
            }}
        if(f){if(font)DeleteObject(font);font=f;RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);}
    }
    void translate() {
        set(g_limits,tr(L"Limity PBO",L"PBO limits"));set(h_active,tr(L"Aktywny",L"Active"));set(h_new,tr(L"Nowy",L"Target"));set(h_fused,L"Limit");
        set(restore,tr(L"Przywróć domyślne",L"Restore defaults"));set(apply,tr(L"Zastosuj…",L"Apply…"));
        set(save,tr(L"Zapisz profil",L"Save profile"));set(g_live,tr(L"Telemetria",L"Telemetry"));
        set(tune_group,tr(L"Zaawansowane – eksperymentalne",L"Advanced – experimental"));
        set(co_group,tr(L"Curve Optimizer – slot SMU: aktywny / nowy",L"Curve Optimizer – SMU slot: active / target"));
        set(tune_head_active,tr(L"Aktywny",L"Active"));set(tune_head_new,tr(L"Nowy",L"Target"));
        set(bulk,tr(L"Wypełnij CO",L"Fill all CO"));set(tune_restore,tr(L"Przywróć domyślne",L"Restore defaults"));set(tune_apply,tr(L"Zastosuj…",L"Apply…"));
        set(limits_tab,tr(L"Limity i monitoring",L"Limits & monitor"));set(advanced_tab,tr(L"Zaawansowane",L"Advanced"));
        set(snap_check,tr(L"Przyciągaj",L"Snap"));set(tray_check,tr(L"Minimalizuj do tray",L"Minimize to tray"));
        set(autostart_check,tr(L"Uruchom z systemem",L"Start with Windows"));
        set(start_min_check,tr(L"Start zminimalizowany",L"Start minimized"));
        set(reset,tr(L"Reset min/max",L"Reset min/max"));
        set(top,tr(L"Zawsze na wierzchu",L"Always on top"));set(lang,pl?L"English":L"Polski");
        int n=int(SendMessageW(profile,CB_GETCURSEL,0,0));SendMessageW(profile,CB_RESETCONTENT,0,0);
        SendMessageW(profile,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(tr(L"Wybierz profil…",L"Select profile…")));
        for(int i=1;i<=custom_profile_count;++i){auto s=std::wstring(tr(L"Profil ",L"Profile "))+std::to_wstring(i);SendMessageW(profile,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(s.c_str()));}
        for(const auto& preset:presets)SendMessageW(profile,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(preset.use_fused?tr(L"Domyślny",L"Default"):preset.name));
        SendMessageW(profile,CB_SETCURSEL,n<0?0:n,0);
        set(startup_profile_label,tr(L"Zastosuj profil przy starcie",L"Apply profile at startup"));
        SendMessageW(startup_profile_box,CB_RESETCONTENT,0,0);
        SendMessageW(startup_profile_box,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(tr(L"Wyłączony",L"Off")));
        for(int i=1;i<=custom_profile_count;++i){
            auto label=std::wstring(tr(L"Profil ",L"Profile "))+std::to_wstring(i);
            SendMessageW(startup_profile_box,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
        }
        for(int i=0;i<2;++i)SendMessageW(startup_profile_box,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(presets[static_cast<std::size_t>(i)].name));
        SendMessageW(startup_profile_box,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(tr(L"Domyślny",L"Default")));
        SendMessageW(startup_profile_box,CB_SETCURSEL,startup_choice,0);
    }
    int profile_index()const{return profile_from_combo(int(SendMessageW(profile,CB_GETCURSEL,0,0)));}
    void enable(){
        EnableWindow(apply,!writing&&current.good);
        const int index=profile_index();
        EnableWindow(save,!writing&&ini_writable&&custom_profile(index));
        EnableWindow(autostart_check,startup_query_ok);
        EnableWindow(start_min_check,ini_writable);
        EnableWindow(startup_profile_box,ini_writable&&!writing);
        EnableWindow(profile,!writing);
        for(auto e:edits)EnableWindow(e,!writing);
        EnableWindow(tune_apply,!writing&&current.good&&tune_ready());
        for(auto e:tune_edits)EnableWindow(e,!writing);
        EnableWindow(bulk,!writing);EnableWindow(bulk_edit,!writing);
        enable_restore();
    }
    static bool differs(HWND edit,int value){
        wchar_t text[32]{};GetWindowTextW(edit,text,32);
        return std::to_wstring(value)!=text;
    }
    bool limits_changed()const{
        if(!current.good)return false;
        for(unsigned i=0;i<3;++i)if(differs(edits[i],int(current.active[i])))return true;
        return false;
    }
    bool tune_changed()const{
        if(!current.good)return false;
        const auto values=snapshot_tune();
        if(!values)return false;
        for(unsigned i=0;i<19;++i)if(differs(tune_edits[i],(*values)[i]))return true;
        return false;
    }
    // Zależy od `writing`, nie `busy`, żeby przycisk nie migał przy każdym odczycie.
    void enable_restore(){
        EnableWindow(restore,!writing&&limits_changed());
        EnableWindow(tune_restore,!writing&&tune_changed());
    }
    void fill(const LimitValues& v){for(unsigned i=0;i<3;++i)set(edits[i],std::to_wstring(v[i]));}
    LimitValues inputs(){
        LimitValues v{};
        for(unsigned i=0;i<3;++i){wchar_t text[16]{};GetWindowTextW(edits[i],text,16);
            std::wstring s(text);if(s.empty()||s.find_first_not_of(L"0123456789")!=std::wstring::npos)throw std::runtime_error("Enter three integer limits");
            v[i]=static_cast<unsigned>(std::stoul(s));
            if(v[i]<1||v[i]>1000)throw std::runtime_error("Limit must be 1..1000");
        }return v; // zakres zmienianych pól sprawdza gui_limit_plan
    }
    std::optional<TuneValues> snapshot_tune() const {
        try{TuneValues v{};v[0]=integral_value(current.temp_limit);v[1]=integral_value(current.boost);v[2]=integral_value(current.scalar);
            for(unsigned i=0;i<16;++i)v[i+3]=integral_value(current.co[i]);return v;}catch(...){return {};}
    }
    bool tune_ready()const{return current.good&&snapshot_tune().has_value();}
    void fill_tune(const TuneValues& v){for(unsigned i=0;i<19;++i)set(tune_edits[i],std::to_wstring(v[i]));tune_seeded=true;}
    int signed_input(HWND h){
        wchar_t b[32]{};GetWindowTextW(h,b,32);std::wstring t(b);size_t start=!t.empty()&&t[0]==L'-'?1:0;
        if(t.size()<=start||t.find_first_not_of(L"0123456789",start)!=std::wstring::npos)throw std::runtime_error("Enter an integer");
        return std::stoi(t);
    }
    TuneValues tune_inputs(){
        TuneValues v{};for(unsigned i=0;i<19;++i){v[i]=signed_input(tune_edits[i]);}return v; // zakres: validate_tune_change
    }
    void show_page(){
        for(auto& i:items)ShowWindow(i.hwnd,i.page==0||i.page==page+1?SW_SHOW:SW_HIDE);
        RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
    }
    void theme(){
        auto new_bg=CreateSolidBrush(pal().bg),new_field=CreateSolidBrush(pal().field);
        if(new_bg){if(bg_brush)DeleteObject(bg_brush);bg_brush=new_bg;}
        if(new_field){if(edit_brush)DeleteObject(edit_brush);edit_brush=new_field;}
        BOOL dark=theme_index!=6;auto edge=border();auto bg=pal().bg;auto fg=pal().fg;
        DwmSetWindowAttribute(window,20,&dark,sizeof(dark));
        DwmSetWindowAttribute(window,34,&edge,sizeof(edge));
        DwmSetWindowAttribute(window,35,&bg,sizeof(bg));
        DwmSetWindowAttribute(window,36,&fg,sizeof(fg));
        for(auto& i:items)SetWindowTheme(i.hwnd,L"",L"");
        RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_FRAME);
    }
    HBRUSH colors(HDC dc,UINT msg){
        bool field=msg==WM_CTLCOLOREDIT||msg==WM_CTLCOLORLISTBOX;
        SetTextColor(dc,field?pal().value:pal().fg);
        SetBkColor(dc,field?pal().field:pal().bg);
        return field?edit_brush:bg_brush;
    }
    void paint_background(HDC dc,RECT r,int offset=0){
        if(pal().bg==pal().bottom){FillRect(dc,&r,bg_brush);return;}
        RECT parent{};GetClientRect(window,&parent);int total=std::max(1,int(parent.bottom));
        for(int y=r.top;y<r.bottom;){
            int at=std::clamp(offset+y,0,total);int count=std::min(int(r.bottom)-y,4-at%4);
            RECT band{r.left,y,r.right,y+count};
            auto b=CreateSolidBrush(zen::ui::mix(pal().bg,pal().bottom,(at/4)*4,total));FillRect(dc,&band,b);DeleteObject(b);y+=count;
        }
    }
    void draw(const DRAWITEMSTRUCT& d){
        RECT r=d.rcItem;auto dc=d.hDC;int saved=SaveDC(dc);if(font)SelectObject(dc,font);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,pal().fg);
        if(d.CtlType==ODT_COMBOBOX){
            auto b=CreateSolidBrush((d.itemState&ODS_SELECTED)?pal().button:pal().field);FillRect(dc,&r,b);DeleteObject(b);
            SetTextColor(dc,pal().value);
            if(d.itemID!=UINT(-1)){wchar_t text[128]{};SendMessageW(d.hwndItem,CB_GETLBTEXT,d.itemID,reinterpret_cast<LPARAM>(text));r.left+=sc(4);DrawTextW(dc,text,-1,&r,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);}
            if(saved)RestoreDC(dc,saved);return;
        }
        bool disabled=(d.itemState&ODS_DISABLED)!=0,pressed=(d.itemState&ODS_SELECTED)!=0;
        bool primary=!disabled&&(d.hwndItem==apply||d.hwndItem==tune_apply||
            (d.hwndItem==limits_tab&&page==0)||(d.hwndItem==advanced_tab&&page==1));
        auto fill=primary?pal().accent:pal().button;if(pressed)fill=zen::ui::mix(fill,pal().fg,1,5);
        auto b=CreateSolidBrush(fill);FillRect(dc,&r,b);DeleteObject(b);
        b=CreateSolidBrush(border());FrameRect(dc,&r,b);DeleteObject(b);
        SetTextColor(dc,disabled?zen::ui::mix(pal().fg,fill,1,2):primary?RGB(255,255,255):pal().fg);
        wchar_t label[160]{};GetWindowTextW(d.hwndItem,label,160);DrawTextW(dc,label,-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
        if(d.itemState&ODS_FOCUS){InflateRect(&r,-2,-2);DrawFocusRect(dc,&r);}
        if(saved)RestoreDC(dc,saved);
    }
    bool add_tray(){
        if(tray_added)return true;
        NOTIFYICONDATAW n{};n.cbSize=sizeof(n);n.hWnd=window;n.uID=1;n.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP;n.uCallbackMessage=tray_msg;n.hIcon=app_icon(true);
        wcscpy_s(n.szTip,L"ZenCore-Test 0.8.3");tray_added=Shell_NotifyIconW(NIM_ADD,&n)!=FALSE;return tray_added;
    }
    void remove_tray(){if(tray_added){NOTIFYICONDATAW n{};n.cbSize=sizeof(n);n.hWnd=window;n.uID=1;Shell_NotifyIconW(NIM_DELETE,&n);tray_added=false;}}
    void restore_tray(){ShowWindow(window,SW_RESTORE);SetForegroundWindow(window);remove_tray();PostMessageW(window,poll_state_msg,0,0);}
    void tray_event(LPARAM event){
        if(event==WM_LBUTTONDBLCLK){restore_tray();return;}
        if(event==WM_RBUTTONUP){HMENU menu=CreatePopupMenu();AppendMenuW(menu,MF_STRING,1,tr(L"Otwórz",L"Open"));AppendMenuW(menu,MF_STRING,2,tr(L"Zakończ",L"Exit"));
            POINT p{};GetCursorPos(&p);SetForegroundWindow(window);auto cmd=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,0,window,nullptr);DestroyMenu(menu);
            if(cmd==1)restore_tray();if(cmd==2){restore_tray();PostMessageW(window,WM_CLOSE,0,0);}
        }
    }
    void render() {
        if(!current.good){
            for(unsigned i=0;i<3;++i){set(active[i],L"N/A");set(fuses[i],L"N/A");}
            set(fw,L"SMU / PM: N/A");for(auto h:live_rows)set(h,L"N/A");for(auto h:x3d_labels)set(h,L"");set(fuse_temp_label,L"Limit: N/A");
            for(unsigned i=0;i<3;++i)set(tune_active[i],L"N/A");
            for(unsigned i=0;i<16;++i)set(tune_active[i+3],std::to_wstring(i)+L": N/A");
            return;
        }
        set(fw,L"SMU 98.87.0  |  PM 0x620205  |  "+std::wstring(tr(L"Boost ",L"Boost "))+fmt(current.boost,0)+L" MHz  |  Scalar "+fmt(current.scalar,1)+L"x");
        for(unsigned i=0;i<3;++i){
            set(active[i],std::to_wstring(current.active[i]));
            set(fuses[i],current.fused[i]?fmt(double(*current.fused[i])/1000,0):L"N/A");
        }
        set(live_rows[0],L"CPU: "+fmt(current.load)+L" %    X3D: "+fmt(current.x3d)+L" %    L3 32M: "+fmt(current.normal)+L" %");
        set(live_rows[1],L"Tctl: "+fmt(current.tctl)+L" °C     CCD0: "+fmt(current.ccd0)+L" °C     CCD1: "+fmt(current.ccd1)+L" °C");
        set(live_rows[2],std::wstring(tr(L"Moc MSR: ",L"MSR power: "))+fmt(current.watts)+L" W   PPT: "+fmt(current.ppt)+L" W   TDC: "+fmt(current.tdc)+L" A   EDC: "+fmt(current.edc)+L" A");
        set(live_rows[3],L"Min/Max: Tctl "+fmt(temperature_stats.min)+L"/"+fmt(temperature_stats.max)+L" °C   |   MSR "+fmt(power_stats.min)+L"/"+fmt(power_stats.max)+L" W");
        for(int i=0;i<2;++i)set(x3d_labels[i],current.x3d_ccd==i?L"X3D":L"");
        set(tune_active[0],fmt(current.temp_limit,0));set(tune_active[1],fmt(current.boost,0));set(tune_active[2],fmt(current.scalar,0));
        set(fuse_temp_label,L"Limit: "+fmt(current.temp_fuse,0));
        for(unsigned i=0;i<16;++i)set(tune_active[i+3],std::to_wstring(i)+L": "+fmt(current.co[i],0));
        
    }
    void show_write_error(){
        if(last_write_error.empty())return;
        if(last_readback==ReadbackState::matched){
            set(status,tr(L"Ustawienia potwierdzone ponownym odczytem",L"Settings match target on fresh readback"));
        }else if(last_readback==ReadbackState::mismatch){
            set(status,tr(L"Odczyt niezgodny z celem – sprawdź aktywne",L"Readback differs from target – check active values"));
        }else if(verified_before_telemetry){
            set(status,tr(L"Zapis zweryfikowany – odczyt telemetrii niedostępny",L"Write verified – telemetry read unavailable"));
        }else{
            set(status,std::wstring(tr(L"Brak potwierdzenia zapisu: ",L"Write confirmation unavailable: "))+last_write_error);
        }
    }
    void start(std::function<void()> job,bool write=false){
        if(busy)return;busy=true;writing=write;error.clear();
        if(write){
            if(!startup_write)startup_notice.clear();
            last_write_error.clear();last_readback=ReadbackState::waiting;
            worker_transaction_verified=false;verified_before_telemetry=false;
        }
        enable();
        if(write||(!current.good&&last_write_error.empty()))set(status,write?tr(L"Zapis i weryfikacja…",L"Writing and verifying…"):tr(L"Odczyt SMU…",L"Reading SMU…"));
        try{worker=std::thread([this,write,job=std::move(job)]{
            try{job();}catch(const std::exception& e){pending={};if(write){engine.smu.reset();engine.amd.reset();}error=wide(e.what());}catch(...){pending={};if(write){engine.smu.reset();engine.amd.reset();}error=L"Unknown error";}
            PostMessageW(window,done_msg,0,0);
        });}catch(...){busy=false;writing=false;enable();throw;}
    }
    bool poll_allowed()const{
        return zen::ui::poll_allowed(ui_ready,IsWindowVisible(window)!=FALSE,
            IsIconic(window)!=FALSE,GetForegroundWindow()==window,modal,closing);
    }
    void suspend_polling(){
        if(poll_timer){KillTimer(window,1);poll_timer=false;}
        // Nową bazę pomiaru robimy tylko po tray, nie po oknie dialogowym.
        if(!IsWindowVisible(window))resume_poll=true;
        if(ui_ready&&!busy&&!closing){
            if(last_write_error.empty()){
                if(!IsWindowVisible(window))set(status,tr(L"Wstrzymano – program w tray",L"Paused – app in tray"));
            }
            else show_write_error();
        }
    }
    void start_poll(bool refresh_settings=false){
        if(!poll_allowed()){suspend_polling();return;}
        if(busy)return;
        const bool resumed=resume_poll;resume_poll=false;
        refresh_settings=refresh_settings||refresh_due;refresh_due=false;
        const bool verify_advanced=!last_write_error.empty()&&write_target&&write_target->tune&&
            last_readback!=ReadbackState::matched;
        // A new baseline after a pause prevents a stale long-interval average.
        // Only the worker touches the hardware engine.
        start([this,refresh_settings,resumed,verify_advanced]{
            if(resumed){
                engine.power.seeded=false;
                if(engine.loads)engine.loads->ready=false;
            }
            pending=engine.sample(refresh_settings||resumed||verify_advanced);
            pending.baseline_only=resumed;
        });
    }
    void sync_polling(){
        if(!ui_ready)return;
        if(!poll_allowed()){suspend_polling();return;}
        if(!poll_timer){
            poll_timer=SetTimer(window,1,interval,nullptr)!=0;
            if(!poll_timer){set(status,tr(L"Błąd timera odświeżania",L"Refresh timer failed"));return;}
        }
        if((resume_poll||refresh_due)&&!busy)start_poll(true);
    }
    void completed(){
        if(worker.joinable())worker.join();busy=false;
        bool was_write=writing;writing=false;current=pending;
        const bool was_startup=startup_write;
        startup_write=false;
        if(was_startup){
            write_target=startup_requested;
            if(startup_requested){
                fill(startup_requested->limits);seeded=true;
                if(startup_requested->tune)fill_tune(*startup_requested->tune);
            }
            startup_notice=error.empty()?tr(L"Profil startowy zastosowany",L"Startup profile applied"):
                std::wstring(tr(L"Profil startowy: ",L"Startup profile: "))+error;
        }
        if(was_write&&!was_startup&&tray_added)restore_tray();
        if(current.good){temperature_stats.add(current.tctl);power_stats.add(current.watts);}
        if(current.good&&!seeded){fill(current.active);seeded=true;}
        if(!tune_seeded&&tune_ready())fill_tune(*snapshot_tune());
        render();enable();
        if(was_startup){
            // No modal notification, no foreground activation. The single
            // startup transaction is never automatically repeated.
            if(!error.empty()){
                last_write_error=error;
                verified_before_telemetry=worker_transaction_verified;
                if(worker_transaction_verified)
                    startup_notice=tr(L"Zapis startowy zweryfikowany; brak telemetrii",L"Startup write verified; telemetry unavailable");
            }
            notify(startup_notice,10000);startup_notice.clear();
        }else if(!error.empty()){
            // Preserve a failed write as a non-modal status. The next
            // automatic read may recover, but it does not confirm the write.
            if(was_write){
                last_write_error=error;
                verified_before_telemetry=worker_transaction_verified;
            }
            const auto driver=driver_state();
            if(last_write_error.empty())set(status,driver==Driver::ready?error:std::wstring(driver_text(driver)));
            else show_write_error();
        } else if(was_write){
            notify(tr(L"Zapis potwierdzony odczytem",L"Write verified by readback"));
            message(std::wstring(tr(L"Zapis potwierdzony:\n",L"Write verified:\n"))+(advanced_write?std::wstring(tr(L"Zaawansowane ustawienia zgodne z celem.",L"Advanced settings match target.")):limits_text(current.active)));
        }else if(!last_write_error.empty()){
            // Match against the immutable confirmed request, never edited UI fields.
            if(current.good&&write_target&&last_readback!=ReadbackState::matched)
                last_readback=write_target->compare(current.active,snapshot_tune());
            if(!status_held()){
                show_write_error();
                if(last_readback==ReadbackState::matched){status_hold=GetTickCount64()+6000;last_write_error.clear();}
            }
        }
        else if(!config_error.empty())passive(config_error);
        else if(current.baseline_only)passive(tr(L"Oczekiwanie na kolejny pomiar…",L"Waiting for next sample…"));
        else passive(tr(L"Gotowy – tryb odczytu",L"Ready – read-only"));
        if(queued){const int id=queued;queued=0;if(!closing&&!was_write)command(id);}
        sync_polling();
    }
    void apply_click(){
        if(busy){if(!writing)queued=id_apply;return;}
        if(!current.good)return;
        auto before=current.active;auto v=inputs();
        auto target=v;
        if(target==before){message(tr(L"Brak zmian.",L"No changes."));return;}
        const auto plan=gui_limit_plan(before,target,current.fused);
        std::wstring confirm=tr(L"Zastosować limity PBO?\n\n",L"Apply PBO limits?\n\n");
        const wchar_t* labels[]={L"PPT",L"TDC",L"EDC"};
        for(unsigned i=0;i<3;++i){
            confirm+=std::wstring(labels[i])+L": "+std::to_wstring(before[i])+L" → "+
                std::to_wstring(target[i])+(i==0?L" W\n":L" A\n");
        }
        confirm+=tr(L"\nZamknij inne tunery. Ryzyko niestabilności.",
                    L"\nClose other tuners. Risk of instability.");
        if(plan.experimental){
            confirm+=L"\n\nLimit: ";
            for(unsigned i=0;i<3;++i){
                if(i)confirm+=L" / ";
                confirm+=fmt(current.fused[i]?Value(double(*current.fused[i])/1000):Value{},0);
                confirm+=i==0?L" W":L" A";
            }
            confirm+=tr(L"\nProfil eksperymentalny poza zwykłym zakresem. Ryzyko przegrzania, uszkodzenia i utraty gwarancji. Limity płyty niezweryfikowane; SMU może odmówić.",
                L"\nExperimental profile beyond normal range. Risk of overheating, damage and loss of warranty. Board limits unverified; SMU may reject.");
        }
        if(plan.recovery)confirm+=tr(L"\nPowrót do poprzednich limitów nie jest gwarantowany.",
            L"\nRestoring previous limits is not guaranteed.");
        modal=true;auto answer=MessageBoxW(window,confirm.c_str(),L"ZenCore-Test",MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING);modal=false;PostMessageW(window,poll_state_msg,0,0);
        if(answer!=IDYES)return;
        advanced_write=false;
        write_target=WriteTarget{target,std::nullopt};
        start([this,before,target,plan]{
            if(!engine.smu)throw std::runtime_error("SMU unavailable");
            apply_verified(*engine.smu,before,target,plan);
            worker_transaction_verified=true;
            pending=engine.sample();
            if(pending.active!=target){worker_transaction_verified=false;throw std::runtime_error("Final PM readback changed");}
        },true);
    }
    void tune_click(){
        if(busy){if(!writing)queued=id_tune_apply;return;}
        if(!tune_ready())return;
        auto before=*snapshot_tune(),target=tune_inputs();auto limits=current.active;
        validate_tune_change(before,target,current.temp_fuse);
        if(before==target){message(tr(L"Brak zmian.",L"No changes."));return;}
        std::wstring text=tr(L"Zastosować ustawienia zaawansowane?\n\n",L"Apply advanced settings?\n\n");
        for(unsigned i=0;i<19;++i)if(before[i]!=target[i]){
            text+=(i==0?L"Tctl":i==1?L"Boost":i==2?L"Scalar":L"CO "+std::to_wstring(i-3));
            text+=L": "+std::to_wstring(before[i])+L" → "+std::to_wstring(target[i])+L"\n";
        }
        text+=tr(L"\nKomendy eksperymentalne. Zamknij inne tunery. Ryzyko niestabilności.",L"\nExperimental commands. Close other tuners. Risk of instability.");
        modal=true;auto answer=MessageBoxW(window,text.c_str(),L"ZenCore-Test",MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING);modal=false;PostMessageW(window,poll_state_msg,0,0);
        if(answer!=IDYES)return;advanced_write=true;
        write_target=WriteTarget{limits,target};
        start([this,before,target,limits]{
            if(!engine.smu)throw std::runtime_error("SMU unavailable");
            apply_tune(*engine.smu,limits,before,target);
            worker_transaction_verified=true;
            pending=engine.sample(true);
            if(pending.active!=limits||integral_value(pending.temp_limit)!=target[0]||
                integral_value(pending.boost)!=target[1]||integral_value(pending.scalar)!=target[2]){worker_transaction_verified=false;throw std::runtime_error("Final advanced readback mismatch");}
            for(unsigned i=0;i<16;++i)if(integral_value(pending.co[i])!=target[i+3]){worker_transaction_verified=false;throw std::runtime_error("Final CO readback mismatch");}
        },true);
    }
    void load_data(FullProfile p){
        fill(p.limits);seeded=true;if(p.tune)fill_tune(*p.tune);
        else if(tune_ready())fill_tune(*snapshot_tune());else{for(auto e:tune_edits)set(e,L"");tune_seeded=false;}
    }
    std::wstring profile_key(){
        const int index=profile_index();
        if(!custom_profile(index))throw std::runtime_error("Built-in profiles are read-only");
        return L"Slot"+std::to_wstring(index+1);
    }
    void load_preset(const LimitPreset& preset){
        const auto values=preset_limits(preset,current.fused);
        validate_gui_values(values);
        fill(values);seeded=true;
        if(preset.use_fused)return; // PPT/TDC/EDC only; leave advanced fields unchanged.
        // Advanced fields are separate; an unavailable getter must not stop
        // selecting a PBO preset. Do not initialize unknown CO slots.
        if(tune_ready()){
            if(!tune_seeded)fill_tune(*snapshot_tune());
            for(unsigned i=0;i<3;++i)set(tune_edits[i],std::to_wstring(preset.advanced[i]));
        }
        // No hardware access on selection; Apply always validates the live state.
    }
    void save_profile(){
        auto v=inputs();auto key=profile_key();
        bool has_tune=false;for(auto e:tune_edits)if(GetWindowTextLengthW(e)>0)has_tune=true;
        const std::string record=has_tune?full_text(v,tune_inputs()):backup_text(v);
        wchar_t old[512]{};GetPrivateProfileStringW(L"Profiles",key.c_str(),L"",old,512,ini.c_str());
        if(*old){modal=true;int answer=MessageBoxW(window,tr(L"Nadpisać profil?",L"Overwrite profile?"),L"ZenCore-Test",MB_YESNO|MB_DEFBUTTON2);modal=false;PostMessageW(window,poll_state_msg,0,0);if(answer!=IDYES)return;}
        auto data=wide(record);if(!data.empty()&&data.back()==L'\n')data.pop_back();
        if(!WritePrivateProfileStringW(L"Profiles",key.c_str(),data.c_str(),ini.c_str()))throw std::runtime_error("INI write failed");
        message(tr(L"Profil zapisany. Bez zmian SMU.",L"Profile saved. No SMU changes."));
    }
    void load_profile(){
        const int index=profile_index();
        if(const auto* preset=selected_preset(index)){
            if(preset->use_fused){
                try{load_preset(*preset);}catch(const std::exception&){
                    SendMessageW(profile,CB_SETCURSEL,0,0);
                    notify(tr(L"Brak poprawnych wartości Limit",L"Valid Limit values unavailable"));
                    return;
                }
            }else load_preset(*preset);
            notify(tr(L"Profil wczytany do pól – SMU bez zmian",L"Profile loaded into targets – SMU unchanged"));
            return;
        }
        if(!custom_profile(index))return; // placeholder: no changes
        if(ini.empty()){
            notify(tr(L"Brak pliku konfiguracji",L"Configuration file unavailable"));
            return;
        }
        wchar_t data[512]{};
        const DWORD length=GetPrivateProfileStringW(L"Profiles",profile_key().c_str(),L"",data,DWORD(std::size(data)),ini.c_str());
        if(length>=std::size(data)-1)throw std::runtime_error("Profile record too long");
        if(length==0){
            notify(tr(L"Pusty profil – możesz zapisać aktualne pola",L"Empty profile – save current targets"));
            return;
        }
        load_data(parse_full_ini(std::wstring_view(data,length)));
        notify(tr(L"Profil wczytany do pól – SMU bez zmian",L"Profile loaded into targets – SMU unchanged"));
    }
    StartupProfile read_startup_selection(int choice){
        if(!startup_profile_selectable(choice))throw std::runtime_error("Invalid startup profile");
        const int index=profile_from_combo(startup_manual_combo(choice));
        if(const auto* preset=selected_preset(index))return startup_preset(*preset);
        wchar_t data[512]{};
        const auto key=L"Slot"+std::to_wstring(index+1);
        const DWORD length=GetPrivateProfileStringW(L"Profiles",key.c_str(),L"",data,DWORD(std::size(data)),ini.c_str());
        if(!length||length>=std::size(data)-1)throw std::runtime_error("Startup profile missing or too long");
        StartupProfile result{parse_full_ini(std::wstring_view(data,length)),std::nullopt};
        validate_startup_record(result);
        return result;
    }
    void change_startup_profile(){
        const int next=int(SendMessageW(startup_profile_box,CB_GETCURSEL,0,0));
        try{
            if(next!=0)(void)read_startup_selection(next);
            if(!ini_writable||!WritePrivateProfileStringW(L"UI",L"StartupProfile",
                    std::to_wstring(next).c_str(),ini.c_str()))
                throw std::runtime_error("Startup profile INI write failed");
            startup_choice=next;
            startup_notice.clear();
            notify(next?tr(L"Profil zostanie zastosowany przy następnym starcie",L"Profile will apply at next launch"):
                tr(L"Automatyczny profil wyłączony",L"Automatic profile disabled"));
        }catch(const std::exception& e){
            SendMessageW(startup_profile_box,CB_SETCURSEL,startup_choice,0);
            notify(wide(e.what()));
        }
    }
    void run_startup_profile(){
        if(!startup_profile_selectable(startup_choice)||busy)return;
        try{
            const auto selection=read_startup_selection(startup_choice);
            SendMessageW(profile,CB_SETCURSEL,startup_manual_combo(startup_choice),0);
            startup_write=true;
            startup_requested.reset();
            start([this,selection]{
                if(!engine.smu||!engine.amd)engine.init();
                apply_startup_profile(*engine.smu,selection,startup_requested);
                worker_transaction_verified=true;
                pending=engine.sample(true);
                if(!startup_requested||pending.active!=startup_requested->limits){
                    worker_transaction_verified=false;
                    throw std::runtime_error("Final startup limit readback mismatch");
                }
                if(startup_requested->tune){
                    worker_transaction_verified=false;
                    const auto& expected=*startup_requested->tune;
                    if(integral_value(pending.temp_limit)!=expected[0]||
                       integral_value(pending.boost)!=expected[1]||integral_value(pending.scalar)!=expected[2])
                        throw std::runtime_error("Final startup advanced readback mismatch");
                    for(unsigned i=0;i<16;++i)if(integral_value(pending.co[i])!=expected[i+3])
                        throw std::runtime_error("Final startup CO readback mismatch");
                    worker_transaction_verified=true;
                }
            },true);
        }catch(const std::exception& e){
            startup_write=false;
            startup_notice=std::wstring(tr(L"Profil startowy: ",L"Startup profile: "))+wide(e.what());
            notify(startup_notice,10000);startup_notice.clear();
        }
    }
    void restore_limits(){
        if(!current.good||writing)return;
        fill(current.active);seeded=true;
        // Wbudowany profil przestaje odpowiadać polom.
        if(selected_preset(profile_index()))SendMessageW(profile,CB_SETCURSEL,0,0);
        enable();
    }
    void command(int id){
        switch(id){
            case id_apply:apply_click();break;
            case id_restore:restore_limits();break;
            case id_save:save_profile();break;
            case id_profile:enable();if(!writing)load_profile();break;
            case id_start_profile:if(!writing)change_startup_profile();break;
            case id_top:SetWindowPos(window,Button_GetCheck(top)==BST_CHECKED?HWND_TOPMOST:HWND_NOTOPMOST,0,0,0,0,SWP_NOSIZE|SWP_NOMOVE);settings();break;
            case id_lang:pl=!pl;translate();render();enable();if(!last_write_error.empty()&&!writing)show_write_error();settings();break;
            case id_page_limits:page=0;show_page();break;
            case id_page_advanced:page=1;show_page();break;
            case id_tune_apply:tune_click();break;
            case id_tune_restore:if(!writing&&tune_ready()){fill_tune(*snapshot_tune());enable();}break;
            case id_bulk:{auto n=signed_input(bulk_edit);validate_tune(3,n);for(unsigned i=3;i<19;++i)set(tune_edits[i],std::to_wstring(n));break;}
            case id_theme:{int n=int(SendMessageW(theme_box,CB_GETCURSEL,0,0));if(n>=0&&n<8){theme_index=n;layout();theme();settings();}break;}
            case id_scale:{int n=int(SendMessageW(scale_box,CB_GETCURSEL,0,0));if(n>=0&&n<int(zen::ui::scales.size())){scale_percent=zen::ui::scales[n];layout();resize_window();settings();}break;}
            case id_snap:snap_enabled=Button_GetCheck(snap_check)==BST_CHECKED;settings();break;
            case id_tray:tray_enabled=Button_GetCheck(tray_check)==BST_CHECKED;settings();break;
            case id_autostart:{
                const bool requested=Button_GetCheck(autostart_check)==BST_CHECKED;
                try{
                    zen::ui::set_startup_registration(exe_path,requested);
                    autostart=requested;settings();
                }catch(...){Button_SetCheck(autostart_check,autostart?BST_CHECKED:BST_UNCHECKED);throw;}
                break;
            }
            case id_start_min:start_minimized=Button_GetCheck(start_min_check)==BST_CHECKED;settings();break;
            case id_reset:temperature_stats={};power_stats={};render();break;
            case id_interval:{int n=int(SendMessageW(interval_box,CB_GETCURSEL,0,0));const unsigned rates[]={500,1000,2000,5000};if(n>=0&&n<4){interval=rates[n];if(poll_timer){KillTimer(window,1);poll_timer=false;}sync_polling();settings();}break;}
        }
    }
};
LRESULT CALLBACK wndproc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    auto* a=reinterpret_cast<App*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if(msg==WM_NCCREATE){a=static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(a));a->window=h;}
    if(!a)return DefWindowProcW(h,msg,wp,lp);
    try{
        if(msg==taskbar_created&&taskbar_created){if(a->tray_added){a->tray_added=false;if(!a->add_tray())ShowWindow(h,SW_RESTORE);}return 0;}
        switch(msg){
            case WM_CREATE:a->dpi=GetDpiForWindow(h);a->create();return 0;
            case WM_COMMAND:if(HIWORD(wp)==EN_CHANGE){if(a->ui_ready)a->enable_restore();return 0;}if(HIWORD(wp)==BN_CLICKED||((LOWORD(wp)==id_interval||LOWORD(wp)==id_theme||LOWORD(wp)==id_scale||LOWORD(wp)==id_profile||LOWORD(wp)==id_start_profile)&&HIWORD(wp)==CBN_SELCHANGE))a->command(LOWORD(wp));return 0;
            case WM_TIMER:if(wp==1&&a->poll_timer)a->start_poll();return 0;
            case poll_state_msg:a->sync_polling();return 0;
            case WM_ACTIVATE:
                // Powrót do okna wymusza pełny odczyt (Limit, CO, Boost, Scalar).
                if(LOWORD(wp)!=WA_INACTIVE){a->refresh_due=true;PostMessageW(h,poll_state_msg,0,0);}
                return DefWindowProcW(h,msg,wp,lp);
            case WM_ACTIVATEAPP:
                PostMessageW(h,poll_state_msg,0,0);
                return DefWindowProcW(h,msg,wp,lp);
            case WM_SHOWWINDOW:
                if(!wp)a->suspend_polling();else PostMessageW(h,poll_state_msg,0,0);
                return DefWindowProcW(h,msg,wp,lp);
            case WM_MOVING:if(a->snap_enabled&&!(GetKeyState(VK_SHIFT)&0x8000)&&lp){snap_window(h,*reinterpret_cast<RECT*>(lp));return TRUE;}break;
            case WM_MEASUREITEM:{auto* m=reinterpret_cast<MEASUREITEMSTRUCT*>(lp);if(m->CtlType==ODT_COMBOBOX){m->itemHeight=a->sc(23);return TRUE;}break;}
            case WM_DRAWITEM:a->draw(*reinterpret_cast<DRAWITEMSTRUCT*>(lp));return TRUE;
            case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:case WM_CTLCOLORBTN:if(a->bg_brush)return reinterpret_cast<LRESULT>(a->colors(reinterpret_cast<HDC>(wp),msg));break;
            case WM_ERASEBKGND:{RECT r{};GetClientRect(h,&r);if(a->bg_brush){a->paint_background(reinterpret_cast<HDC>(wp),r);return 1;}break;}
            case WM_SIZE:
                if(wp==SIZE_MINIMIZED&&!a->modal&&a->tray_enabled&&a->add_tray())ShowWindow(h,SW_HIDE);
                if(a->ui_ready)PostMessageW(h,poll_state_msg,0,0);
                return 0;
            case tray_msg:a->tray_event(lp);return 0;
            case restore_instance_msg:a->restore_tray();return 0;
            case done_msg:a->completed();if(a->closing)DestroyWindow(h);return 0;
            case WM_DPICHANGED:{a->dpi=HIWORD(wp);a->layout();a->resize_window(reinterpret_cast<RECT*>(lp));return 0;}
            case WM_CLOSE:if(a->modal)return 0;if(a->busy){if(a->writing){a->notify(a->tr(L"Poczekaj na zakończenie zapisu.",L"Wait for the write to finish."));}else{a->closing=true;a->suspend_polling();}return 0;}DestroyWindow(h);return 0;
            case WM_DESTROY:a->remove_tray();KillTimer(h,1);if(a->worker.joinable())a->worker.join();if(a->font)DeleteObject(a->font);PostQuitMessage(0);return 0;
        }
    }catch(const std::exception& e){if(msg==WM_CREATE){MessageBoxW(h,wide(e.what()).c_str(),L"ZenCore-Test",MB_OK|MB_ICONERROR);return -1;}a->message(wide(e.what()),MB_ICONERROR);}
    return DefWindowProcW(h,msg,wp,lp);
}
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int show){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_STANDARD_CLASSES};InitCommonControlsEx(&cc);
    taskbar_created=RegisterWindowMessageW(L"TaskbarCreated");
    const bool from_startup=zen::ui::launched_at_logon();
    // Per-session instance lock. Manual launch restores an existing tray window.
    SetLastError(ERROR_SUCCESS);
    HANDLE singleton_raw=CreateMutexW(nullptr,FALSE,L"Local\\ZenCoreTest-GUI-SingleInstance");
    const DWORD singleton_error=GetLastError();
    Handle singleton(singleton_raw);
    if(singleton_error==ERROR_ALREADY_EXISTS||(!singleton.valid()&&singleton_error==ERROR_ACCESS_DENIED)){
        if(!from_startup){
            for(unsigned attempt=0;attempt<20;++attempt){
                if(auto existing=FindWindowW(L"ZenCoreTestGUI",nullptr)){
                    PostMessageW(existing,restore_instance_msg,0,0);break;
                }
                Sleep(50);
            }
        }
        return 0;
    }
    if(!singleton.valid()){MessageBoxW(nullptr,L"Cannot create ZenCore instance lock.",L"ZenCore-Test",MB_OK|MB_ICONERROR);return 1;}
    App app;
    WNDCLASSEXW wc{};wc.cbSize=sizeof(wc);wc.lpfnWndProc=wndproc;wc.hInstance=instance;wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=app_icon(false);wc.hIconSm=app_icon(true);wc.hbrBackground=reinterpret_cast<HBRUSH>(COLOR_BTNFACE+1);wc.lpszClassName=L"ZenCoreTestGUI";
    if(!RegisterClassExW(&wc))return 1;
    DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
    UINT dpi=GetDpiForSystem();RECT r{0,0,MulDiv(zen::ui::window_width,int(dpi),96),MulDiv(zen::ui::window_height,int(dpi),96)};
    AdjustWindowRectExForDpi(&r,style,FALSE,0,dpi);
    HWND h=CreateWindowExW(0,wc.lpszClassName,L"ZenCore-Test 0.8.3",style,CW_USEDEFAULT,CW_USEDEFAULT,r.right-r.left,r.bottom-r.top,nullptr,nullptr,instance,&app);
    if(!h)return 1;
    // The only allowed cross-integrity custom message restores the existing
    // window; it never invokes a hardware setter or changes configuration.
    ChangeWindowMessageFilterEx(h,restore_instance_msg,MSGFLT_ALLOW,nullptr);
    const auto presentation=zen::ui::startup_presentation(app.start_minimized,app.tray_enabled);
    if(presentation==zen::ui::StartupPresentation::tray_icon&&app.add_tray()){
        // Never show or activate the window before a tray startup (manual or logon).
    }else if(presentation!=zen::ui::StartupPresentation::normal_window){
        ShowWindow(h,SW_SHOWMINNOACTIVE);
        // STARTUPINFO can override the first ShowWindow call. Reassert the
        // saved preference if the window did not actually minimize; do not
        // show it again if WM_SIZE already moved it to the tray.
        if(!app.tray_added&&(!IsIconic(h)||!IsWindowVisible(h)))
            ShowWindow(h,SW_SHOWMINNOACTIVE);
    }else ShowWindow(h,from_startup?SW_SHOWNORMAL:show);
    UpdateWindow(h);if(app.check_driver())app.run_startup_profile();PostMessageW(h,poll_state_msg,0,0);
    MSG msg{};BOOL result;while((result=GetMessageW(&msg,nullptr,0,0))>0){if(!IsDialogMessageW(h,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}}
    return result<0?1:int(msg.wParam);
}
