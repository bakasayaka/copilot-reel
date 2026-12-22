#include "check.h"
#include "settings.h"
#include <appmodel.h>
#include <fstream>
#include <string_view>
#include <winrt/base.h>

// The rules of the reel, checked without its window. tools/build.ps1 builds and runs this program.
// unit_tests.exe --packaged <report> runs inside the installed package instead (tools/test.ps1): only there
// does Windows redirect %LOCALAPPDATA%, and the reel must open its real folder, or saving fails on a computer
// that keeps the package's data on another volume.
int Packaged(const wchar_t* report) {
    UINT32 length=0;GetCurrentPackageFamilyName(&length,nullptr);
    std::wstring family(length?length:1,L'\0');
    const bool inside=GetCurrentPackageFamilyName(&length,family.data())==ERROR_SUCCESS;
    family.resize(length?length-1:0);
    const auto path=reel::ConfigPath();
    const bool okay=inside && path.ends_with(L"\\Packages\\"+family+L"\\LocalCache\\Local\\CopilotReel\\apps.ini");
    // Renamed into place once it is complete, so the caller never reads half of it.
    const auto partial=std::wstring(report)+L".partial";
    std::ofstream(std::filesystem::path(partial))<<(okay?"Packaged settings check passed: ":"Packaged settings check failed: ")<<winrt::to_string(path)<<'\n';
    return MoveFileExW(partial.c_str(),report,MOVEFILE_REPLACE_EXISTING)?0:1;
}

int wmain(int argc,wchar_t** argv) {
    if(argc==3 && std::wstring_view(argv[1])==L"--packaged")return Packaged(argv[2]);
    const auto started=GetTickCount64();
    // Read once per process: the editor's tests draw in light, solid, at 100%.
    SetEnvironmentVariableW(L"COPILOT_REEL_VISUAL_OVERRIDE",L"theme=light;material=solid;contrast=off;dpi=96");
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    try {
        InputTests();MenuTests();DataTests();LaunchTests();UpdateTests();LookTests();EditorTests();
    } catch(const winrt::hresult_error& error) {
        std::wcerr<<L"FAIL: "<<error.message().c_str()<<L'\n';return 1;
    } catch(const std::exception& error) {
        std::cerr<<"FAIL: "<<error.what()<<'\n';return 1;
    }
    std::cout<<"Unit tests passed: "<<checks<<" checks in "<<GetTickCount64()-started<<" ms.\n";
}
