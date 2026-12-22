#include "check.h"
#include "agent_catalog.h"
#include "artwork.h"
#include "iconography.h"
#include "installed_apps.h"
#include "local_launch.h"
#include <algorithm>
#include <cwctype>
#include <shlobj.h>
#include <shobjidl.h>
#include <winrt/base.h>

// What may be launched, which entries are the same app, and how installed agents are recognized. Nothing is started.
using namespace reel;
namespace {
AppTarget Shell(const std::wstring& target,const wchar_t* arguments=L"") {return {L"App",TargetKind::Shell,target,arguments,L""};}
AppTarget Package(const wchar_t* aumid) {return {L"App",TargetKind::Aumid,aumid,L"",L""};}
std::wstring Link(const std::filesystem::path& path,const std::wstring& target,const wchar_t* arguments=L"") {
    winrt::com_ptr<IShellLinkW> link;
    winrt::check_hresult(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(link.put())));
    if(target.starts_with(L"https://")) {
        PIDLIST_ABSOLUTE item=nullptr;
        winrt::check_hresult(SHParseDisplayName(target.c_str(),nullptr,&item,0,nullptr));
        winrt::check_hresult(link->SetIDList(item));CoTaskMemFree(item);
    } else winrt::check_hresult(link->SetPath(target.c_str()));
    winrt::check_hresult(link->SetArguments(arguments));
    winrt::check_hresult(link.as<IPersistFile>()->Save(path.c_str(),TRUE));
    return path.wstring();
}

// A short tap opens local apps only, never a web page.
void Targets(const std::filesystem::path& folder,const std::wstring& notepad) {
    for(const auto& app:{Shell(L"notepad.exe"),Shell(L"C:\\Apps\\Agent.EXE"),Shell(L"C:\\Apps\\Agent.lnk"),Shell(L"ms-settings:colors"),
                         Shell(L"shell:AppsFolder\\Vendor.Agent_family!App"),Package(L"Vendor.Agent_family!App")})
        Check(IsLocalApplication(app),"programs, shortcuts, packages and Windows Settings are local apps");
    for(const auto& app:{Shell(L"https://chatgpt.com"),Shell(L"https://example.invalid/agent.exe"),Shell(L"agent://open"),Shell(L"agent:fake.exe"),
                         Shell(L"notepad.exe?query=1"),Shell(L"notepad.exe\n"),Package(L""),Package(L"Vendor.Agent_family"),Package(L"https://example.invalid/Agent!App")})
        Check(!IsLocalApplication(app),"websites, other protocols and malformed targets are not");

    const auto native=Link(folder/L"native.lnk",notepad),profiled=Link(folder/L"profiled.lnk",notepad,L"--profile=\"Work\"");
    const auto website=Link(folder/L"website.lnk",L"https://example.com/"),broken=Link(folder/L"broken.lnk",(folder/L"missing.exe").wstring());
    Check(IsVerifiedLocalApplication(Shell(notepad)) && IsVerifiedLocalApplication(Shell(native)) && IsVerifiedLocalApplication(Shell(L"absent-tool.exe")),
        "a program that exists, a shortcut to it and a bare name can be tried");
    for(const auto& target:{website,broken,(folder/L"missing.exe").wstring(),(folder/L"missing.lnk").wstring(),folder.wstring()})
        Check(!IsVerifiedLocalApplication(Shell(target)) && InstalledIdentity(Shell(target)).empty(),"a shortcut to a website, a missing program and a folder cannot");
    const auto identity=InstalledIdentity(Shell(notepad));
    Check(!identity.empty() && InstalledIdentity(Shell(native))==identity && InstalledIdentity(Shell(LaunchIdentity(notepad),L"--other"))==identity,"a program and its shortcuts are one app, whatever their case or arguments");
    Check(InstalledIdentity(Package(L"VENDOR.Agent_abc!APP"))==InstalledIdentity(Shell(L"shell:AppsFolder\\Vendor.Agent_abc!App")),"so are a package and its Start entry");
    Check(ShortcutArguments(profiled)==L"--profile=\"Work\"" && ShortcutArguments(native).empty() && LaunchIdentity(ShortcutTarget(native))==LaunchIdentity(notepad),"a shortcut's own program and arguments are read");
    Check(LaunchKey(Shell(profiled))==LaunchKey(Shell(notepad,L"--profile=\"Work\"")) && LaunchKey(Shell(notepad))!=LaunchKey(Shell(notepad,L"/A")) && LaunchKey(Shell(L"https://example.com")).empty(),
        "the app list tells two profiles of a program apart");

    // An offline server must not freeze the reel, so nothing on a share is looked up.
    const std::wstring share=L"\\\\copilot-reel-no-such-host\\share\\agent.exe";
    const auto remote=Link(folder/L"share.lnk",share);  // Windows itself looks the server up here
    const auto started=GetTickCount64();
    Check(IsVerifiedLocalApplication(Shell(share)) && IsVerifiedLocalApplication(Shell(remote)),"a program on a share counts as present");
    PrepareArtwork({Shell(share),Shell(remote)},96);
    Check(ArtworkIdentity(Shell(share),false)==L"generic" && GetTickCount64()-started<1000,"and gets the generic icon without a wait");
    Check(IsNetworkPath(L"\\\\?\\UNC\\server\\share\\a.exe") && IsNetworkPath(L"//server/share/a.exe") && !IsNetworkPath(L"\\\\?\\C:\\a.exe"),"with or without a device prefix");
}

// Start's All apps, from which Custom app offers what a short tap can open.
void StartEntries() {
    const auto package=StartEntryApp(L"Notepad",L"Microsoft.WindowsNotepad_8wekyb3d8bbwe!App",L"",L"");
    Check(package && package->target.kind==TargetKind::Aumid,"a package is offered by its identity");
    const auto edge=StartEntryApp(L"Edge",L"MSEdge",L"C:\\Edge\\msedge.exe",L"--from-start");
    Check(edge && edge->target.target==L"C:\\Edge\\msedge.exe" && edge->target.arguments==L"--from-start","a shortcut by its program and arguments");
    for(const auto* target:{L"https://gitforwindows.org/faq",L"steam://rungameid/236390",L"C:\\Git\\ReleaseNotes.html",L"C:\\Windows\\system32\\services.msc",L"C:\\Vendor\\unins000.exe",L"tool.exe"})
        Check(!StartEntryApp(L"Entry",L"Vendor.Entry",target,L""),"websites, documents, consoles and uninstallers are left out");
    Check(MatchesQuery(L"Microsoft Edge",L"soft  EDGE ") && !MatchesQuery(L"Microsoft Edge",L"edge chrome") && MatchesQuery(L"微信",L"微"),"a search finds every word, in any case and script");
}

void Agents() {
    using namespace catalog;
    const auto is=[](const wchar_t* path,Agent agent) {const auto* rule=MatchRule(path);return rule && rule->agent==agent;};
    Check(is(L"C:\\Users\\x\\AppData\\Local\\Programs\\CURSOR\\cursor.EXE",Agent::Cursor) && is(L"D:/Apps/cursor/Cursor.exe",Agent::Cursor),"an agent is its program in its own folder, anywhere");
    Check(!MatchRule(L"C:\\Tools\\Cursor.exe") && !MatchRule(L"C:\\P\\cursor\\Code.exe") && !MatchRule(L"C:\\Program Files\\Microsoft VS Code Insiders\\Code.exe"),"neither alone is enough");
    Check(is(L"C:\\Program Files\\JetBrains\\PyCharm 2025.2\\bin\\pycharm64.exe",Agent::JetBrains) && !MatchRule(L"C:\\Games\\Riders Republic\\bin\\RidersRepublic.exe"),"a JetBrains IDE by its bin folder");
    Check(!MatchRule(L"C:\\Users\\x\\AppData\\Local\\Microsoft\\WinGet\\Packages\\Anthropic.ClaudeCode_x\\claude.exe") && is(L"C:\\Users\\x\\AppData\\Local\\AnthropicClaude\\claude.exe",Agent::Claude),"the Claude Code command is not Claude");
    const std::wstring cursor=L"C:\\P\\cursor\\Cursor.exe";
    Check(MatchCandidate(cursor,kGuiSubsystem) && !MatchCandidate(cursor,3),"a program with windows is offered, a console one is not");
    for(const auto* path:{L"C:\\P\\cursor\\_\\Cursor.exe",L"C:\\P\\AnthropicClaude\\app-0.9.3\\claude.exe",L"C:\\P\\cursor\\unins000.exe",L"C:\\P\\AnthropicClaude\\Update.exe"})
        Check(!MatchCandidate(path,kGuiSubsystem),"nor are an updater's copies and uninstallers");
    Check(ExeFromDisplayIcon(L" \"C:\\P\\cursor\\Cursor.exe\",0 ")==L"C:\\P\\cursor\\Cursor.exe" && ExeFromDisplayIcon(L"C:\\Vendor, Inc\\app.exe")==L"C:\\Vendor, Inc\\app.exe" && ExeFromDisplayIcon(L"C:\\P\\app.ico,0").empty(),
        "a registry entry's icon leads to its program");
    for(const auto& rule:kRules)if(!rule.ide)
        Check(MatchRule(L"C:\\Root\\"+std::wstring(rule.folder)+L"\\"+std::wstring(rule.exe))==&rule,"every rule finds its own layout and no other's");

    // The icon follows the program, never a name the user can type or a folder in the profile.
    Check(IdentifyBrand(Package(L"OpenAI.Codex_2p2nqsd0c76g0!App"))==L"chatgpt" && IdentifyBrand(Shell(L"https://gemini.google.com/app"))==L"gemini" &&
        IdentifyBrand(Shell(L"C:\\Program Files\\Microsoft VS Code\\Code.exe"))==L"vscode","a vendor's app has the vendor's icon");
    Check(IdentifyBrand(Shell(L"https://gemini.google.com.evil.example/")).empty() && IdentifyBrand(Shell(L"C:\\Users\\Claude\\tool.exe")).empty() &&
        IdentifyBrand({L"Gemini",TargetKind::Shell,L"custom.exe",L"",L""}).empty(),"nothing that only looks like one does");
    Check(IdentifySystemIcon(Shell(L"MS-SETTINGS:colors"))==SystemIconKind::Settings && IdentifySystemIcon(Shell(L"notepad.exe"))==SystemIconKind::Notepad &&
        IdentifySystemIcon({L"Notepad",TargetKind::Shell,L"my-notepad.exe",L"",L""})==SystemIconKind::None,"Windows' own apps are known by their target");
}

std::wstring Variable(const wchar_t* name) {
    std::wstring value(32768,L'\0');
    value.resize(GetEnvironmentVariableW(name,value.data(),static_cast<DWORD>(value.size())));
    return value;
}
// Programs started from the reel see what Explorer would give them: the session's variables, and a PATH changed since.
void Environment() {
    RefreshEnvironment();
    const auto path=Variable(L"PATH");
    SetEnvironmentVariableW(L"PATH",L"C:\\stale");SetEnvironmentVariableW(L"COPILOT_REEL_UNIT_TEST",L"kept");
    const auto changed=RefreshEnvironment();
    Check(Variable(L"PATH")==path && changed.size()==1 && Variable(L"COPILOT_REEL_UNIT_TEST")==L"kept","a changed PATH is taken over, and nothing else is touched");
    SetEnvironmentVariableW(L"COPILOT_REEL_UNIT_TEST",nullptr);
    const auto session=Variable(L"SESSIONNAME");
    SetEnvironmentVariableW(L"SESSIONNAME",L"Kept");
    InheritSessionEnvironment();
    Check(Variable(L"SESSIONNAME")==L"Kept","a session variable already set stays");
    SetEnvironmentVariableW(L"SESSIONNAME",session.empty()?nullptr:session.c_str());
}
}

void LaunchTests() {
    DataFolder data;
    wchar_t system[MAX_PATH]{};GetSystemDirectoryW(system,MAX_PATH);
    Targets(data.path,std::wstring(system)+L"\\notepad.exe");
    StartEntries();Agents();Environment();
}
