#include "check.h"
#include "core.h"
#include "radial_menu.h"
#include "test_input.h"

// What a press, a release, a key or a lost focus means in every state of the reel.
using namespace reel;
namespace {
constexpr ReelContext closed{},open{true,false},blocked{false,true},openBlocked{true,true};

void CopilotKey() {
    {
        ReelInput input;
        Check(input.Tap(10,closed)==CopilotRoute::LaunchPreferred,"a tap with the reel closed opens the preferred agent");
        Check(input.HoldStop(20,closed)==CopilotRoute::Ignore,"an orphan release does nothing");
        Check(input.HoldStart(19,closed)==CopilotRoute::Ignore,"its tombstone rejects an older hold that arrives late");
        Check(input.HoldStart(100,closed)==CopilotRoute::Open,"a hold opens the reel");
        input.Opened(false,100);
        Check(input.Held() && !input.Persistent(),"the opening hold is held, not persistent");
        Check(input.HoldStart(100,open)==CopilotRoute::Ignore && input.HoldStart(150,open)==CopilotRoute::Ignore,"a duplicate hold changes nothing");
        Check(input.Tap(150,open)==CopilotRoute::Ignore,"a tap during a hold is ignored");
        Check(input.HoldStop(101,open)==CopilotRoute::Release,"the release of the opening hold resolves it");
        Check(input.HoldStop(101,open)==CopilotRoute::Ignore,"a duplicate release never launches twice");
        input.PageShown(102);
        Check(input.Persistent() && !input.Held(),"drilling in leaves a persistent menu");
        Check(input.HoldStop(101,open)==CopilotRoute::Ignore,"a late release never also chooses a child");
        Check(input.Tap(102,open)==CopilotRoute::Ignore,"a tap from before the page is stale");
        Check(input.Tap(103,open)==CopilotRoute::Confirm,"a tap in a persistent menu confirms");
        Check(input.HoldStart(104,open)==CopilotRoute::Resume && input.Tap(104,open)==CopilotRoute::Ignore,"a new hold resumes selecting; a tap during it is ignored");
        Check(input.HoldStop(105,open)==CopilotRoute::Confirm,"its release confirms");
        Check(input.HoldStart(104,open)==CopilotRoute::Ignore,"a delayed packet of that hold does nothing");
        Check(input.HoldStart(106,open)==CopilotRoute::Resume,"the next hold resumes again");
        input.EndHold();
        Check(input.HoldStop(107,open)==CopilotRoute::Ignore,"a click or key consumes the hold");
        Check(input.HoldStart(108,open)==CopilotRoute::Resume,"and the next one resumes");
        input.PageShown(109);
        Check(input.HoldStop(110,open)==CopilotRoute::Ignore,"a page change consumes the hold");
        Check(input.Tap(111,openBlocked)==CopilotRoute::Ignore && input.HoldStart(112,openBlocked)==CopilotRoute::Ignore &&
            input.HoldStop(113,openBlocked)==CopilotRoute::Ignore,"nothing reaches an open reel behind an editor or a message box");
        input.Closed();
        Check(input.Tap(120,blocked)==CopilotRoute::Ignore && input.HoldStart(121,blocked)==CopilotRoute::Ignore,"an editor blocks the closed reel too");
        Check(input.Tap(122,closed)==CopilotRoute::LaunchPreferred && input.HoldStart(123,closed)==CopilotRoute::Open,"closed, a tap and a hold have their first meaning again");
    }
    {
        ReelInput preview;
        preview.Opened(true,200);
        Check(preview.HoldStop(201,open)==CopilotRoute::Ignore && preview.Tap(200,open)==CopilotRoute::Ignore &&
            preview.Tap(201,open)==CopilotRoute::Confirm,"a preview has no hold to release and confirms with a tap");
    }
    {
        // A cold start by the key: the start launches, then the Shell's second activation arrives from another
        // process, which began before that launch or in the moment after it.
        constexpr uint64_t second=10'000'000;
        ReelInput input;
        Check(!input.SamePress(1),"without a launch nothing is the same press");
        input.Launched(101*second);
        Check(input.SamePress(100*second+1) && input.SamePress(101*second+second/10),"a second activation of one press is recognized");
        Check(!input.SamePress(102*second) && !input.SamePress(41*second),"a later one is new, and a clock set back silences nothing");
    }
}

void KeyRelease() {
    KeyWatch key;
    key.Start();
    Check(!key.Released(true) && !key.Released(true),"a key that is down keeps the hold, whatever the Shell reports");
    Check(!key.Released(false) && !key.Released(false) && !key.Released(true) && !key.Released(false),"a gap between two repeats of the key is no release");
    Check(!key.Released(false) && !key.Released(false) && key.Released(false),"a key that stays up is");
}

void Protocol() {
    Check(ParseUri(L"copilot-reel://?state=Down")==Command::HoldStart && ParseUri(L"copilot-reel://?state=Up")==Command::HoldStop &&
        ParseUri(L"copilot-reel://?state=Tap")==Command::Tap,"the provider's three states");
    Check(ParseUri(L"copilot-reel://?state=Tap&inputTimestamp=123456789")==Command::Tap,"the Shell's input timestamp is accepted");
    for(const auto* uri:{L"copilot-reel://?state=Up&target=evil.exe",L"copilot-reel://?state=Tap&inputTimestamp=1&target=evil.exe",
                         L"copilot-reel://?state=Tap&inputTimestamp=",L"copilot-reel://?state=Tapx",L"https://example.com/?state=Down"})
        Check(ParseUri(uri)==Command::Invalid,"nothing else is, least of all a target");
}

void LeavingAMenu() {
    constexpr uint64_t opened=10'000,settled=opened+701;
    MenuDismissal menu;
    menu.Opened(opened);
    Check(!menu.PressBeside(5,5,4,opened+700) && menu.PressBeside(5,5,4,settled),"a click beside the menu closes it, but not in its first moment");
    menu.DoubleClickTime(900);
    Check(!menu.Settled(opened+900) && menu.Settled(opened+901),"a longer double-click time lengthens the moment");
    menu.DoubleClickTime(200);
    Check(!menu.Settled(opened+700) && menu.Settled(settled),"a shorter one does not shorten it");
    menu.Resized(100,100);
    Check(!menu.PressBeside(104,96,4,settled) && menu.PressBeside(105,100,4,settled),"clicking on where Reel size was is no click beside the menu");
    menu.Placed();
    Check(menu.PressBeside(100,100,4,settled),"in a menu opened anew it is");

    menu.FocusLost(false);
    Check(menu.Focus(true,true,false)==FocusRoute::Wait,"while nothing is in front the foreground is changing hands");
    Check(menu.Focus(true,false,false)==FocusRoute::Dismiss,"another app in front closes the menu");
    Check(menu.Focus(false,false,false)==FocusRoute::Stay,"a focus that came back changes nothing");
    menu.FocusLost(true);
    Check(menu.Focus(true,false,true)==FocusRoute::Wait && menu.Focus(true,false,false)==FocusRoute::TakeBack,"after the Copilot key the menu takes the focus back");
    Check(menu.Focus(true,false,false)==FocusRoute::Dismiss,"only once: the next loss is the user's");
    menu.CopilotEvent(20'000);
    Check(menu.KeyInUse(false,20'999) && !menu.KeyInUse(false,21'000) && menu.KeyInUse(true,99'999),"the key counts while it is down and for a second after");
    menu.Dismissed(30'000);
    Check(menu.JustDismissed(30'699) && !menu.JustDismissed(30'700),"the tray click that closed the menu does not open it again");
}

void Keys() {
    const auto hub=[](UINT key,int selected,bool shift=false) {return RouteKey(key,shift,true,selected);};
    Check(hub('A',3)==KeyRoute::Adjust && hub('D',-1)==KeyRoute::Adjust && hub(VK_LEFT,0)==KeyRoute::Adjust && hub(VK_RIGHT,0)==KeyRoute::Adjust,
        "A, D and the arrows on it adjust the hub's language");
    Check(hub(VK_LEFT,2)==KeyRoute::Previous && hub(VK_RIGHT,-1)==KeyRoute::Next && hub(VK_TAB,0)==KeyRoute::Next && hub(VK_TAB,0,true)==KeyRoute::Previous,
        "elsewhere the arrows and Tab move around the ring");
    for(const bool adjustable:{false,true})
        Check(RouteKey(VK_ESCAPE,false,adjustable,1)==KeyRoute::Back && RouteKey(VK_BACK,false,adjustable,-1)==KeyRoute::Back &&
            RouteKey(VK_RETURN,false,adjustable,1)==KeyRoute::Confirm && RouteKey(VK_SPACE,false,adjustable,-1)==KeyRoute::Confirm,
            "Esc and Backspace go back, Enter and Space confirm, on every page");
    Check(RouteKey('A',false,false,0)==KeyRoute::None && RouteKey(VK_DELETE,false,false,0)==KeyRoute::None,"A and Delete do nothing on other pages");
    Check(RouteKey('A',false,false,2,true)==KeyRoute::Adjust && RouteKey(VK_DELETE,false,false,2,true)==KeyRoute::Remove &&
        RouteKey(VK_LEFT,false,false,0,true)==KeyRoute::Previous,"on Manage A and D move the app and Delete takes it out");
    Check(AdjustDirection('A')==-1 && AdjustDirection(VK_LEFT)==-1 && AdjustDirection('D')==1 && AdjustDirection(VK_RIGHT)==1,"A and Left go earlier, D and Right later");
}

// The channel tests drive the reel through must stay shut in the installed app and refuse anything malformed.
void TestChannel() {
    constexpr std::wstring_view id=L"run-0123456789",folder=L"C:\\QA\\seam";
    Check(!ParseTestInputGate(L"",L"10,20",folder,false).present,"without a run id there is no test instance");
    const auto packaged=ParseTestInputGate(id,L"10,20",folder,true);
    Check(packaged.present && !packaged.active && packaged.reason==L"packaged","the installed app never becomes one");
    const auto gate=ParseTestInputGate(id,L"-1920,200",folder,false);
    Check(gate.active && gate.runId==id && gate.pointer.x==-1920 && gate.pointer.y==200,"an unpackaged process with a run id, a folder and a pointer does");
    for(const auto* bad:{L"short",L"bad id 12345",L"run_0123456789"})Check(!ParseTestInputGate(bad,L"",folder,false).active,"a malformed run id is refused");
    for(const auto* bad:{L"",L"relative\\dir",L"C:relative",L"\\\\?\\C:\\QA"})Check(!ParseTestInputGate(id,L"",bad,false).active,"so is a folder that is not absolute");
    for(const auto* bad:{L"1",L"1,",L"1, 2",L"2147483648,0"})Check(!ParseTestInputGate(id,bad,folder,false).active,"and a malformed pointer");
    TestPacket packet;packet.action=TestAction::Key;packet.sequence=7;packet.vk=VK_ESCAPE;
    const auto decoded=DecodeTestPacket(kTestIpcMagic,sizeof(packet),&packet,true);
    Check(decoded && decoded->action==TestAction::Key && decoded->sequence==7 && decoded->vk==VK_ESCAPE,"a complete packet is read");
    Check(!DecodeTestPacket(kTestIpcMagic,sizeof(packet),&packet,false),"but never outside a test instance");
    Check(!DecodeTestPacket(0,sizeof(packet),&packet,true) && !DecodeTestPacket(kTestIpcMagic,sizeof(packet)-1,&packet,true),"nor with another tag or size");
    packet.version=2;
    Check(!DecodeTestPacket(kTestIpcMagic,sizeof(packet),&packet,true),"nor from another version");
}
}

void InputTests() {CopilotKey();KeyRelease();Protocol();LeavingAMenu();Keys();TestChannel();}
