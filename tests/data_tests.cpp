#include "check.h"
#include "behavior.h"
#include "localization.h"
#include "settings.h"
#include "updates.h"
#include "vi_tokens.h"
#include <fstream>
#include <iterator>
#include <utility>
#include <vector>

// The user's files: what is saved comes back, and nothing damaged, locked or refused ever costs them their list.
using namespace reel;
namespace {
std::string Bytes(const std::filesystem::path& path) {
    std::ifstream file(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(file),{}};
}
void WriteText(const std::filesystem::path& path,const std::wstring& text) {
    std::ofstream file(path,std::ios::binary);
    const wchar_t mark=0xFEFF;
    file.write(reinterpret_cast<const char*>(&mark),2);
    file.write(reinterpret_cast<const char*>(text.data()),static_cast<std::streamsize>(text.size()*2));
}
std::wstring ReadText(const std::filesystem::path& path) {
    const auto bytes=Bytes(path);
    return bytes.size()<2?L"":std::wstring(reinterpret_cast<const wchar_t*>(bytes.data())+1,bytes.size()/2-1);
}
std::vector<std::filesystem::path> Copies(const std::filesystem::path& list) {
    std::vector<std::filesystem::path> found;
    for(const auto& entry:std::filesystem::directory_iterator(list.parent_path()))
        if(entry.path().filename().wstring().starts_with(list.filename().wstring()+L".unreadable."))found.push_back(entry.path());
    return found;
}
bool Same(const AppTarget& a,const AppTarget& b) {
    return a.name==b.name && a.kind==b.kind && a.target==b.target && a.arguments==b.arguments && a.workingDirectory==b.workingDirectory;
}
const std::vector<AppTarget> kApps{
    {L"中文 Agent 工作台",TargetKind::Shell,L"C:\\Program Files\\中文应用\\agent.exe",L"--profile=\"工作 空间\"\t--mode=a=b",L"C:\\用户\\示例 文件夹"},
    {L"Web query",TargetKind::Shell,L"https://example.test/chat?q=a=b&agent=中文%20助手#main",L"",L""},
    {L"Store app",TargetKind::Aumid,L"Example.Agent_123456789abcd!App",L"conversation=123",L""}};

void AppList() {
    DataFolder data;
    std::wstring error;
    const std::filesystem::path path=ConfigPath();
    Check(path==data.path/L"apps.ini" && LoadTargets(error).size()==2 && error.empty(),"a new user starts with the two defaults");
    Check(SaveTargets(kApps,error),"a list saves");
    const auto read=LoadTargets(error);
    Check(error.empty() && read.size()==3 && Same(read[0],kApps[0]) && Same(read[1],kApps[1]) && Same(read[2],kApps[2]),"every field of every app comes back");
    const auto good=ReadText(path);
    const auto saved=Bytes(path);

    auto app=kApps[0];
    const auto refused=[&](std::vector<AppTarget> list,const char* why) {Check(!SaveTargets(list,error) && !error.empty() && Bytes(path)==saved,why);};
    refused({},"an empty reel is refused");
    refused(std::vector<AppTarget>(9,app),"so are nine apps");
    app.name=std::wstring(129,L'x');refused({app},"a name that is too long");
    app=kApps[0];app.target=std::wstring(8193,L'x');refused({app},"a target that is too long");
    for(const wchar_t c:{L'\0',L'\r',L'\n'}) {app=kApps[0];app.target+=std::wstring(1,c)+L"[App9]";refused({app},"and anything that could write lines of its own");}

    const auto damaged=[&](std::wstring_view before,std::wstring_view after,const char* what) {
        auto text=good;
        const auto at=text.find(before);
        Check(at!=text.npos,std::string("fixture: ")+what);
        text.replace(at,before.size(),after);WriteText(path,text);
        Check(LoadTargets(error).size()==2 && !error.empty() && ReadText(path)==text,std::string(what)+" is reported and left as it is");
    };
    damaged(L"Version=1",L"Version=2","another version");
    damaged(L"Count=3",L"Count=2","a wrong count");
    damaged(L"Count=3",L"Count=3\r\nCount=3","a key given twice");
    damaged(L"[App1]",L"[App7]","a gap in the list");
    damaged(L"Kind=aumid",L"Kind=unknown","an unknown kind");
    damaged(L"Arguments=conversation=123",L"Arguments=bad\\q","an unknown escape");
    damaged(L"Target=Example.Agent_123456789abcd!App",L"Target=","a missing target");
    damaged(good,L"","an empty file");
}

// A list that could not be read is kept beside the new one before it is first replaced; without that copy nothing is saved.
void UnreadableList() {
    DataFolder data;
    std::wstring error;
    const std::filesystem::path path=ConfigPath();
    Check(SaveTargets(kApps,error) && LoadTargets(error).size()==3 && SaveTargets(kApps,error) && Copies(path).empty(),"a healthy list is replaced without a copy");
    WriteText(path,L"damaged");
    const auto before=Bytes(path);
    Check(LoadTargets(error).size()==2 && !error.empty(),"a damaged list reads as the defaults");
    auto held=CreateFileW(path.c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,0,nullptr);
    bool okay=SaveTargets(kApps,error);
    CloseHandle(held);
    Check(!okay && Bytes(path)==before && Copies(path).empty(),"while it cannot be copied nothing replaces it");
    held=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    okay=SaveTargets(kApps,error);
    CloseHandle(held);
    Check(!okay && Bytes(path)==before && Copies(path).empty(),"a save that fails leaves the file alone and no copy behind");
    Check(SaveTargets(kApps,error) && LoadTargets(error).size()==3 && Copies(path).size()==1 && Bytes(Copies(path)[0])==before,"the next one succeeds and keeps the old file beside it");
    Check(SaveTargets(kApps,error) && Copies(path).size()==1,"once");

    const std::filesystem::path parked=ParkedPath();
    Check(LoadParked(error).empty() && error.empty(),"no parked apps is no error");
    Check(SaveParked(kApps,error) && LoadParked(error).size()==3 && SaveParked({},error) && LoadParked(error).empty() && error.empty(),"parked apps save, and so does none");
    std::filesystem::copy_file(path,parked,std::filesystem::copy_options::overwrite_existing);
    Check(LoadParked(error).empty() && !error.empty(),"apps.ini is not a parked list");
    Check(SaveParked({kApps[0]},error) && Copies(parked).size()==1,"and is kept before it is replaced");
}

void PreferredApp() {
    DataFolder data;
    const AppTarget first{L"First",TargetKind::Shell,L"https://example.test/first",L"",L""};
    const AppTarget agent{L"Agent",TargetKind::Shell,L"C:\\Agent\\agent.exe",L"--profile=work",L"C:\\Work"};
    auto renamed=agent,personal=agent;
    renamed.name=L"Renamed";personal.arguments=L"--profile=personal";
    Check(PreferredTargetIndex({})==-1 && PreferredTargetIndex({first,agent})==0,"without a choice the first app is preferred");
    Check(SavePreferredTarget(agent) && PreferredTargetIndex({first,agent})==1,"the choice is saved");
    Check(PreferredTargetIndex({first,renamed})==1 && PreferredTargetIndex({renamed,first})==0,"it follows the app through a new name and a new place");
    Check(PreferredTargetIndex({first,personal})==0 && PreferredTargetIndex({first})==0,"but goes to no other profile of the same program");
    const auto path=data.path/L"behavior.ini";
    const auto stored=Bytes(path);
    const auto held=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    const bool okay=SavePreferredTarget(first);
    CloseHandle(held);
    Check(!okay && Bytes(path)==stored,"a save that fails says so and keeps the old choice");
    std::ofstream(path,std::ios::binary)<<"bad";
    Check(PreferredTargetIndex({first,agent})==0 && SavePreferredTarget(agent) && PreferredTargetIndex({first,agent})==1,"a damaged file is replaced by the next choice");
}

// preferences.ini holds several settings; saving one keeps the others, and a value nobody wrote reads as the default.
void Preferences() {
    DataFolder data;
    const auto path=(data.path/L"preferences.ini").wstring();
    const auto defaults=LoadUpdatePreferences();
    Check(LoadReelSize()==vi::kReelSizeDefault && !LoadTrayMonochrome() && defaults.autoCheck && !defaults.autoInstall && !defaults.lastCheck,
        "at first the reel is full size, its icon in color, updates are looked for and not installed");
    Check(SaveReelSize(0) && SaveTrayMonochrome(true) && SaveUpdatePreferences({false,true,1761400000}),"the settings save");
    SetReelSize(0);SetTrayMonochrome(true);
    Check(SaveLanguage(Language::Japanese),"and the language");
    const auto updates=LoadUpdatePreferences();
    Check(LoadLanguage()==Language::Japanese && LoadReelSize()==0 && LoadTrayMonochrome() && !updates.autoCheck && updates.autoInstall && updates.lastCheck==1761400000,"all of them come back");
    for(const auto& [key,value]:{std::pair{L"Language",L"xx"},std::pair{L"ReelSize",L"93"},std::pair{L"TrayIcon",L"grey"}})WritePrivateProfileStringW(L"General",key,value,path.c_str());
    WritePrivateProfileStringW(L"Updates",L"LastCheck",L"-5",path.c_str());
    Check(LoadLanguage()==Language::English && LoadReelSize()==vi::kReelSizeDefault && !LoadTrayMonochrome() && !LoadUpdatePreferences().lastCheck,"stray values read as the defaults");
    SetReelSize(vi::kReelSizeDefault);SetTrayMonochrome(false);SetLanguage(Language::English);
}
}

void DataTests() {AppList();UnreadableList();PreferredApp();Preferences();}
