#include "check.h"
#include "behavior.h"
#include "list_viewport.h"
#include "localization.h"
#include "osd.h"
#include "settings.h"
#include <algorithm>
#include <vector>
#include <winrt/base.h>

// The app editor in windows that are never shown, focused or activated: its words fit in every language, and what
// it saves is what the user entered.
using namespace reel;
namespace {
std::wstring TextOf(HWND window) {wchar_t text[256]{};GetWindowTextW(window,text,256);return text;}
// A child by its text, or by its class.
HWND Child(HWND root,std::wstring text,std::wstring type=L"") {
    struct Query {std::wstring text,type;HWND found;} query{std::move(text),std::move(type),nullptr};
    EnumChildWindows(root,[](HWND child,LPARAM data)->BOOL {
        auto& query=*reinterpret_cast<Query*>(data);
        wchar_t name[64]{};GetClassNameW(child,name,64);
        if(query.type.empty()?TextOf(child)!=query.text:query.type!=name)return TRUE;
        query.found=child;return FALSE;
    },reinterpret_cast<LPARAM>(&query));
    return query.found;
}
void Click(HWND sheet,const wchar_t* text) {
    const HWND button=Child(sheet,text);
    Check(button,"the sheet has the button "+winrt::to_string(text));
    SendMessageW(sheet,WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(button),BN_CLICKED),reinterpret_cast<LPARAM>(button));
}
// The sheet notes every word it has to cut off while it draws, so all of it is drawn once, into memory.
void WordsFit(HWND sheet,const std::string& page) {
    const HDC screen=GetDC(nullptr),dc=CreateCompatibleDC(screen);
    const HBITMAP bitmap=CreateCompatibleBitmap(screen,2000,2000);
    ReleaseDC(nullptr,screen);
    const auto old=SelectObject(dc,bitmap);
    SendMessageW(sheet,WM_PRINT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT|PRF_ERASEBKGND);
    EnumChildWindows(sheet,[](HWND child,LPARAM dc)->BOOL {
        if(GetWindowLongPtrW(child,GWL_STYLE)&WS_VISIBLE)SendMessageW(child,WM_PRINT,static_cast<WPARAM>(dc),PRF_NONCLIENT|PRF_CLIENT|PRF_ERASEBKGND);
        return TRUE;
    },reinterpret_cast<LPARAM>(dc));
    SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);
    std::string cut;
    for(const auto& word:TrimmedEditorText(sheet))cut+=" ["+winrt::to_string(word)+"]";
    Check(cut.empty(),page+": the words fit:"+cut);
}

void Sheets() {
    DataFolder data;
    std::wstring error;
    const std::wstring notepad=L"C:\\Windows\\System32\\notepad.exe";
    const AppTarget held{L"Notepad",TargetKind::Shell,notepad,L"",L""};
    std::vector<InstalledApp> start;
    for(int i=1;i<=8;++i) {
        const std::wstring name=L"App "+std::to_wstring(i),target=L"C:\\Apps\\app"+std::to_wstring(i)+L".exe";
        start.push_back({{name,TargetKind::Shell,target,L"",L""},target,false,L"file:"+target+L"|"});
    }
    start[2].key=LaunchKey(held);
    for(const auto language:{Language::English,Language::SimplifiedChinese,Language::Japanese}) {
        SetLanguage(language);
        const auto at=winrt::to_string(LocaleName(language));
        HWND sheet=CreateHiddenEditor(held,start);
        for(const auto page:{EditorPage::Editor,EditorPage::Advanced,EditorPage::Picker,EditorPage::Confirm}) {
            ShowEditorPage(sheet,page);
            WordsFit(sheet,at+" page "+std::to_string(static_cast<int>(page)));
        }
        Check(!IsWindowVisible(sheet) && GetActiveWindow()!=sheet,"the sheet is never shown");
        DestroyWindow(sheet);

        // Custom app opens on Start's apps, without those the reel already has. Choosing one adds it.
        sheet=CreateHiddenAddEditor(start,{held});
        WordsFit(sheet,at+" add");
        const HWND list=Child(sheet,L"",L"ListBox");
        Check(SendMessageW(list,LB_GETCOUNT,0,0)==7 && SendMessageW(list,LB_FINDSTRINGEXACT,static_cast<WPARAM>(-1),reinterpret_cast<LPARAM>(L"App 3"))==LB_ERR,"the list leaves out an app the reel has");
        Click(sheet,Tr(L"Add",L"添加",L"追加"));
        const auto added=LoadTargets(error);
        Check(!IsWindow(sheet) && added.size()==2 && added[0].target==notepad && added[1].name==L"App 1","Add saves the reel with it and closes");
        sheet=CreateHiddenAddEditor(start,{held});
        SendMessageW(sheet,WM_KEYDOWN,VK_ESCAPE,0);
        Check(!IsWindow(sheet),"Esc closes the list");
    }
    SetLanguage(Language::English);

    // The preference follows an app through an edit; an app that becomes a website lets go of it, because a short
    // tap never opens a web page.
    const AppTarget agent{L"Agent",TargetKind::Shell,L"C:\\Windows\\System32\\cmd.exe",L"/k agent",L""};
    const auto edit=[&](const wchar_t* target,int at) {
        const auto reel=at?std::vector<AppTarget>{held,agent}:std::vector<AppTarget>{agent,held};
        Check(SaveTargets(reel,error) && SavePreferredTarget(agent),"the app to edit is preferred");
        const HWND sheet=CreateHiddenAppEditor(reel,at);
        SetWindowTextW(Child(sheet,agent.target),target);
        Click(sheet,L"Save");
        auto saved=LoadTargets(error);
        Check(!IsWindow(sheet) && saved.size()==2 && saved[at].target==target && saved[at].arguments==agent.arguments,"Save replaces the app in place");
        saved.push_back(agent);  // the app as it was, added again, must not take the preference back
        return PreferredTargetIndex(saved);
    };
    for(const int at:{0,1})
        Check(edit(L"C:\\Windows\\System32\\conhost.exe",at)==at && edit(L"https://example.test/",at)==1-at,"an edited app stays preferred, a website hands it on");
}

// An edit is never lost without asking: closing brings the question, Cancel goes back to the form, Don't save leaves
// the reel as it was and Save keeps the edit.
void Leaving() {
    DataFolder data;
    std::wstring error;
    const AppTarget held{L"Notepad",TargetKind::Shell,L"C:\\Windows\\System32\\notepad.exe",L"",L""};
    for(const bool keep:{false,true}) {
        Check(SaveTargets({held},error),"the reel to edit is saved");
        const HWND sheet=CreateHiddenAppEditor({held},0);
        SetWindowTextW(Child(sheet,held.name),L"Renamed");
        SendMessageW(sheet,WM_CLOSE,0,0);
        Check(IsWindow(sheet) && !Child(sheet,L"Renamed"),"closing with an edit asks first");
        Click(sheet,L"Cancel");
        Check(Child(sheet,L"Renamed"),"Cancel goes back to the edit");
        SendMessageW(sheet,WM_KEYDOWN,VK_ESCAPE,0);
        Click(sheet,keep?L"Save":L"Don't save");
        Check(!IsWindow(sheet) && LoadTargets(error).at(0).name==(keep?L"Renamed":held.name),keep?"Save keeps the edit":"Don't save leaves the reel as it was");
    }
    const HWND untouched=CreateHiddenAppEditor({held},0);
    SendMessageW(untouched,WM_CLOSE,0,0);
    Check(!IsWindow(untouched),"without an edit it closes at once");
}

// The list scrolls by pixels, so its last row ends at the bottom and a touchpad's small steps add up.
void Scrolling() {
    constexpr int rows=400,row=34,view=5*row;
    const HWND host=CreateWindowExW(0,L"STATIC",L"",WS_OVERLAPPEDWINDOW,0,0,600,400,nullptr,nullptr,nullptr,nullptr);
    ListViewport list;
    list.viewport=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE|WS_VSCROLL,0,0,400,view,host,nullptr,nullptr,nullptr);
    list.list=CreateWindowExW(0,L"LISTBOX",L"",WS_CHILD|WS_VISIBLE|LBS_HASSTRINGS|LBS_OWNERDRAWFIXED|LBS_NOINTEGRALHEIGHT,0,0,400,view,list.viewport,nullptr,nullptr,nullptr);
    list.row=row;
    SendMessageW(list.list,LB_SETITEMHEIGHT,0,row);
    for(int i=0;i<rows;++i)SendMessageW(list.list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"app"));
    list.Layout();
    const auto top=[&](int index) {
        RECT item{},box{},frame{};
        SendMessageW(list.list,LB_GETITEMRECT,index,reinterpret_cast<LPARAM>(&item));
        GetWindowRect(list.list,&box);GetWindowRect(list.viewport,&frame);
        return static_cast<int>(item.top+box.top-frame.top);
    };
    list.ScrollTo(50);
    Check(top(1)==row-50 && top(5)==5*row-50,"the rows stand where the offset puts them");
    list.ScrollTo(1'000'000);
    Check(list.offset==rows*row-view && top(rows-1)==view-row,"the last row ends at the bottom");
    list.ScrollTo(-5);
    Check(list.offset==0,"and the first one stays at the top");
    for(const int index:{12,3}) {
        SendMessageW(list.list,LB_SETCURSEL,index,0);list.RevealSelection();
        Check(top(index)>=0 && top(index)+row<=view,"a selected row is brought into view, from either side");
    }
    list.ScrollTo(0);
    for(int i=0;i<8;++i)list.Wheel(-15);
    const int inSteps=list.offset;
    list.ScrollTo(0);list.wheel=0;list.Wheel(-120);
    Check(inSteps>0 && std::abs(inSteps-list.offset)<=1,"eight small touchpad steps move as far as one notch");
    DestroyWindow(host);
}
}

void EditorTests() {Sheets();Leaving();Scrolling();}
