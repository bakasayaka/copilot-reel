#include "check.h"
#include "core.h"
#include "display_names.h"
#include "local_launch.h"
#include "localization.h"
#include "radial_menu.h"
#include "settings.h"
#include <cmath>
#include <limits>
#include <vector>

// Where the reel opens, what the pointer selects, and what every page offers.
using namespace reel;
namespace {
// R16: hit testing uses the drawn geometry, so a token edit can never split the two.
static_assert(kCanvasDip==vi::kCanvas && kRadiusDip==vi::kPlateRadius && kDeadZoneDip==vi::kCenterZoneRadius,"hit testing aliases the VI geometry");

AppTarget Shell(std::wstring name,std::wstring target,std::wstring arguments=L"",std::wstring directory=L"") {
    return {std::move(name),TargetKind::Shell,std::move(target),std::move(arguments),std::move(directory)};
}
std::vector<AppTarget> Apps(size_t count) {
    std::vector<AppTarget> apps;
    for(size_t i=0;i<count;++i)apps.push_back(Shell(L"App "+std::to_wstring(i),L"C:\\Apps\\App"+std::to_wstring(i)+L".exe"));
    return apps;
}

void Geometry() {
    constexpr double nan=std::numeric_limits<double>::quiet_NaN();
    Check(HitTest(0,0,6)==-1 && HitTest(vi::kCenterZoneRadius-.01,0,6)==-1 && HitTest(vi::kCenterZoneRadius+.01,0,6)!=-1,"the center selects nothing");
    for(const unsigned count:{1u,2u,5u,9u})for(unsigned i=0;i<count;++i) {
        const double angle=-kPi/2+i*2*kPi/count,edge=angle+kPi/count;
        Check(HitTest(112*std::cos(angle),112*std::sin(angle),count)==static_cast<int>(i) &&
            HitTest(9000*std::cos(angle),9000*std::sin(angle),count)==static_cast<int>(i),"a tile and everything beyond it is its sector");
        Check(HitTest(112*std::cos(edge-1e-7),112*std::sin(edge-1e-7),count)==static_cast<int>(i) &&
            HitTest(112*std::cos(edge+1e-7),112*std::sin(edge+1e-7),count)==static_cast<int>((i+1)%count),"sectors meet halfway");
    }
    Check(HitTest(10,100,0)==-1 && HitTest(10,100,13)==-1 && HitTest(nan,100,6)==-1,"no apps, too many or no pointer select nothing");

    // A monitor left of and above the primary one: the reel opens around the pointer and moves only as far as it must.
    constexpr WorkArea work{-2560,-200,0,1240};
    const auto inside=PlaceWheel(-1000,500,work,768);
    Check(inside.fits && inside.centerX==-1000 && inside.centerY==500,"away from the edges the reel is centered on the pointer");
    const auto corner=PlaceWheel(work.right-1,work.top,work,768),side=PlaceWheel(work.left+380,500,work,768);
    Check(corner.left==work.right-768 && corner.top==work.top && corner.centerX==corner.left+384.,"at a corner it stays whole, inside the work area");
    Check(side.left==work.left && side.centerY==500,"at an edge it moves by the missing pixels, along one axis");
    const auto odd=PlaceWheel(-1000,500,work,767);
    Check(std::abs(odd.centerX+1000)<=.5 && std::abs(odd.centerY-500)<=.5,"an odd size is centered within half a pixel");
    Check(!PlaceWheel(0,0,{0,0,300,300},384).fits && !PlaceWheel(0,0,{0,0,1920,1080},0).fits,"a screen too small or no size fits nothing");
}

void Gesture() {
    GestureState g;
    Check(!g.Release() && g.Start() && !g.Start() && !g.Release(),"a release without a start or a selection launches nothing");
    g.Start();g.Select(2,6);
    Check(g.Release()==2 && !g.Release(),"a release launches the selection once");
    g.Start();g.Select(7,6);
    Check(!g.Release(),"a sector that does not exist launches nothing");
    g.Start();
    Check(g.ObservePointer(192,0,6) && g.Release()==HitTest(192,0,6),"a pointer the screen edge leaves off the plate selects by direction");
    g.Start();g.ObservePointer(112,0,6);g.ObservePointer(0,0,6);
    Check(!g.Release(),"back in the center nothing is selected");
    g.Start();g.Select(2,6);g.Cancel();
    Check(!g.Active() && !g.Release(),"a canceled gesture is over");
}

void Pages() {
    const auto presets=Apps(13);
    for(const size_t count:{size_t{1},size_t{3},kMaxApps}) {
        const auto apps=Apps(count);
        const bool room=count<kMaxApps;
        const auto main=BuildMenu(MenuPage::Main,apps,presets),hub=BuildMenu(MenuPage::Settings,apps,presets),manage=BuildMenu(MenuPage::Manage,apps,presets);
        Check(main.size()==count+1 && main[count].action==MenuAction::Settings && main[0].action==MenuAction::Launch &&
            main[count-1].index==static_cast<int>(count)-1 && main[count-1].visual.target==apps[count-1].target,"the reel is its apps and one +");
        Check(hub.size()==7 && hub[0].action==MenuAction::Language && hub[1].action==MenuAction::Appearance && hub[2].action==MenuAction::Size &&
            hub[3].action==MenuAction::TrayIcon && hub[4].action==MenuAction::Manage && hub[5].action==MenuAction::Presets && hub[6].action==MenuAction::About,
            "the hub's seven items keep their order");
        Check(hub[5].enabled==room && CanConfirm(hub,5)==room && CanConfirm(hub,6) && !CanConfirm(hub,7) && !CanConfirm(hub,-1),"a full reel disables Add, which then cannot be chosen");
        Check(manage.size()==count+1 && manage[0].action==MenuAction::Entry && manage[count].action==MenuAction::Presets && manage[count].enabled==room,"Manage lists the apps and Add");
        const auto entry=BuildMenu(MenuPage::Entry,apps,presets,0,static_cast<int>(count)-1);
        Check(entry.size()==(count>1?4u:3u) && entry[0].action==MenuAction::Done && entry[0].visual.target==apps[count-1].target &&
            entry[1].action==MenuAction::Edit && entry[2].action==MenuAction::SetPreferred && (count==1 || entry[3].action==MenuAction::Remove),
            "an app's page edits, prefers and removes it, but never the last one");
    }
    const auto first=BuildMenu(MenuPage::Presets,{},presets),last=BuildMenu(MenuPage::Presets,{},presets,10);
    Check(first.size()==7 && first[5].action==MenuAction::Custom && first[6].action==MenuAction::Next,"Add shows five entries, Custom app and Next");
    Check(last.size()==5 && last[0].index==10 && last[4].action==MenuAction::Previous,"its last page goes back and keeps the entries' places");
    Check(BuildMenu(MenuPage::Presets,{},{}).size()==1,"with nothing to offer Custom app remains");
    Check(AdjustFor(MenuPage::Settings).control && !AdjustFor(MenuPage::Entry).control,"only the hub has chevrons");

    SetTrayMonochrome(true);
    const auto monochrome=BuildMenu(MenuPage::Settings,{},{});
    SetTrayMonochrome(false);
    Check(monochrome[3].visual.target==L"reel:tray-icon:monochrome" && BuildMenu(MenuPage::Settings,{},{})[3].visual.target==L"reel:tray-icon:color","the Tray icon tile shows the choice");
    const auto english=BuildMenu(MenuPage::Settings,{},{});
    for(const auto language:{Language::SimplifiedChinese,Language::Japanese}) {
        SetLanguage(language);
        const auto other=BuildMenu(MenuPage::Settings,{},{});
        Check(other[0].visual.name!=english[0].visual.name && other[0].visual.target==english[0].visual.target,"a language changes the names, never what they do");
    }
    SetLanguage(Language::English);
}

void AboutPage() {
    AboutState about{L"0.3.18",true,false,UpdateStage::Idle,L""};
    const auto tile=[&] {return BuildMenu(MenuPage::About,{},{},0,-1,0,about)[4];};
    const auto page=BuildMenu(MenuPage::About,{},{},0,-1,0,about);
    Check(page.size()==5 && page[0].visual.name==L"0.3.18" && page[1].action==MenuAction::GitHub && page[2].visual.target==L"reel:auto-check:on" &&
        page[3].visual.target==L"reel:auto-install:off" && page[4].action==MenuAction::CheckUpdate,"About: the version, GitHub, the two switches and the update tile");
    about.stage=UpdateStage::Available;about.offered=L"0.3.19";
    Check(tile().action==MenuAction::InstallUpdate && tile().badge==TileBadge::Dot && tile().visual.name==L"Install 0.3.19","a found update is offered with the dot");
    Check(BuildMenu(MenuPage::Settings,{},{},0,-1,0,about)[6].badge==TileBadge::Dot,"which the hub shows too");
    about.needsCertificate=true;
    Check(tile().action==MenuAction::GetCertificate && tile().badge==TileBadge::Dot,"one whose certificate is missing leads to the certificate");
    about.needsCertificate=false;about.stage=UpdateStage::Failed;
    Check(tile().action==MenuAction::InstallUpdate,"a failed install can be tried again");
    about.offered.clear();
    Check(tile().action==MenuAction::CheckUpdate && tile().visual.target==L"reel:check-failed","a failed check shows it and offers another");
    about.stage=UpdateStage::Unavailable;
    Check(!tile().enabled,"a development build cannot update");
}

void Reorder() {
    const auto apps=Apps(4);
    for(int from=0;from<4;++from)for(int to=0;to<4;++to) {
        auto moved=apps;
        Check(MoveEntry(moved,from,to)==(from!=to) && moved[to].target==apps[from].target,"an app lands where it is moved");
        for(int i=0;i<4;++i)Check(moved[MovedIndex(i,from,to)].target==apps[i].target,"and the others keep their order");
    }
    auto same=apps;
    Check(!MoveEntry(same,-1,0) && !MoveEntry(same,0,4),"only existing places count");
    // Four apps and Add share the ring, so a tile drags to the app nearest the pointer and Add's own place goes to an end.
    const auto drop=[](double slot) {const double angle=-kPi/2+slot*2*kPi/5;return DropSlot(112*std::cos(angle),112*std::sin(angle),5,4);};
    Check(drop(0)==0 && drop(2)==2 && drop(3)==3 && drop(3.8)==3 && drop(4.2)==0,"a dragged tile lands in the nearest app's place");
    Check(DropSlot(1,1,0,0)==-1,"without apps nowhere");
}

// Add: parked apps with their own settings, then installed agents that are not in the reel, then the rest.
void AddList() {
    const auto identity=[](const AppTarget& app)->std::wstring {return app.target.empty()?L"":(app.kind==TargetKind::Aumid?L"aumid:":L"file:")+LaunchIdentity(app.target);};
    const std::vector<AppTarget> saved{{L"Work",TargetKind::Aumid,L"OpenAI.Codex_2p2nqsd0c76g0!APP",L"",L""},Shell(L"Science",L"C:\\Apps\\Science.exe")};
    const std::vector<AppTarget> catalog{{L"ChatGPT / Codex",TargetKind::Aumid,L"OpenAI.Codex_2p2nqsd0c76g0!App",L"",L""},
        Shell(L"Antigravity",L""),Shell(L"ZCode",L"C:\\Apps\\ZCode.exe"),Shell(L"Cursor",L"C:\\Apps\\Cursor.exe")};
    const auto names=[](const std::vector<AppTarget>& list) {std::wstring all;for(const auto& app:list)all+=app.name+L"|";return all;};
    size_t restorable=0,installed=0;
    Check(names(AddCatalog(saved,{},catalog,identity,&restorable,&installed))==L"ZCode|Cursor|Antigravity|" && installed==2,"installed agents come first, without those in the reel");
    const auto mine=Shell(L"My ZCode",L"C:\\Apps\\ZCode.exe",L"--profile work",L"D:\\Work"),site=Shell(L"Docs",L"https://example.com/docs");
    std::vector<AppTarget> parked;
    Park(parked,site);Park(parked,mine);Park(parked,saved[1]);Park(parked,mine);
    Check(names(parked)==L"My ZCode|Science|Docs|","an app parked again moves to the front");
    const auto add=AddCatalog(saved,parked,catalog,identity,&restorable,&installed);
    Check(names(add)==L"My ZCode|Docs|Cursor|Antigravity|" && restorable==2 && SameApp(add[0],mine),"parked apps lead with every field, and nothing is listed twice");
    const auto page=BuildMenu(MenuPage::Presets,saved,add,0,-1,restorable);
    Check(page[1].action==MenuAction::Restore && page[2].action==MenuAction::Preset,"a parked app is put back as it was, an agent is added");
    std::vector<AppTarget> many;
    for(const auto& app:Apps(20))Park(many,app);
    Check(many.size()==kMaxParked && many.front().name==L"App 19","the parked list keeps the latest");
}

void Names() {
    SetLanguage(Language::Japanese);
    Check(AppDisplayName(Shell(L"Notepad",L"notepad.exe"))==L"メモ帳" && AppDisplayName(Shell(L"Windows 设置",L"ms-settings:colors"))==L"Windows の設定","Windows' own apps are named in the interface's language");
    Check(AppDisplayName(Shell(L"研究笔记",L"notepad.exe"))==L"研究笔记" && AppDisplayName(Shell(L"设置",L"custom.exe"))==L"设置","a name the user chose is kept");
    SetLanguage(Language::English);
    Check(StepLanguage(Language::English,1)==Language::SimplifiedChinese && StepLanguage(Language::Japanese,1)==Language::English &&
        StepLanguage(Language::English,-1)==Language::Japanese,"the languages step both ways and wrap");
}
}

void MenuTests() {Geometry();Gesture();Pages();AboutPage();Reorder();AddList();Names();}
