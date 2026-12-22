#pragma once
#include <windows.h>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

// What every test file shares. All of them are one program, unit_tests.exe, run by tools/build.ps1; docs/testing.md
// says what belongs here. The first check that fails names itself and ends the run.
inline unsigned checks=0;
inline void Check(bool okay,const std::string& what) {
    ++checks;
    if(!okay) {std::cerr<<"FAIL: "<<what<<'\n';std::exit(1);}
}

// A data folder of its own under %TEMP% while it exists, so no test ever reads or writes the user's files.
struct DataFolder {
    std::filesystem::path path;
    DataFolder() {
        static int count=0;
        path=std::filesystem::temp_directory_path()/
            (L"copilot-reel-test-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64())+L"-"+std::to_wstring(++count));
        std::filesystem::create_directories(path);
        SetEnvironmentVariableW(L"COPILOT_REEL_DATA_DIR",path.c_str());
    }
    ~DataFolder() {
        SetEnvironmentVariableW(L"COPILOT_REEL_DATA_DIR",nullptr);
        std::error_code ignored;std::filesystem::remove_all(path,ignored);
    }
    DataFolder(const DataFolder&)=delete;
    DataFolder& operator=(const DataFolder&)=delete;
};

// One per file, in the order tests/unit_tests.cpp runs them.
void InputTests();
void MenuTests();
void DataTests();
void LaunchTests();
void UpdateTests();
void LookTests();
void EditorTests();
