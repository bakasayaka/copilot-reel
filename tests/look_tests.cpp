#include "check.h"
#include "artwork.h"
#include "editor_layout.h"
#include "localization.h"
#include "radial_menu.h"
#include "tray_menu.h"
#include "typography.h"
#include <algorithm>
#include <dwrite_3.h>
#include <iterator>
#include <optional>
#include <winrt/base.h>

// The look, checked as numbers: what can be read, what fits, and which icon an app without one gets. A handful of
// pictures (tools/capture-seam.py) shows that the numbers still make a reel.
using namespace reel;
namespace {
using winrt::com_ptr;
Rgba ToRgba(const vi::Color& color) {return {color.r,color.g,color.b,color.a};}

void Contrast() {
    for(const auto* palette:{&vi::kLight,&vi::kDark}) {
        const auto plate=ToRgba(palette->plate),tile=editor::Over(ToRgba(palette->tile),plate);
        Check(editor::Contrast(ToRgba(palette->foreground),plate)>=7 && editor::Contrast(ToRgba(palette->foreground),tile)>=7,"names and glyphs stand out from the plate and the tiles");
        Check(editor::Contrast(ToRgba(palette->secondary),plate)>=4.5,"a disabled item's name stays readable");
        Check(editor::Contrast(ToRgba(palette->textOnCritical),ToRgba(palette->criticalFill))>=4.5,"and so does the trash");
        Check(editor::Contrast(ToRgba(palette->secondary),tile)>=vi::kEditorFieldStrokeContrast,"a text field shows where it is");
    }
}

// Every name the reel gives a tile, on every page and at every step of an update.
std::vector<std::wstring> ReelNames() {
    const std::vector<AppTarget> apps(2,AppTarget{L"App",TargetKind::Shell,L"C:\\app.exe",L"",L""}),presets(12,apps[0]);
    std::vector<std::vector<MenuEntry>> pages{BuildMenu(MenuPage::Main,apps,presets),BuildMenu(MenuPage::Manage,apps,presets),
        BuildMenu(MenuPage::Presets,apps,presets,5),BuildMenu(MenuPage::Settings,apps,presets),BuildMenu(MenuPage::Entry,apps,presets,0,0)};
    for(const auto stage:{UpdateStage::Idle,UpdateStage::Checking,UpdateStage::Current,UpdateStage::Available,UpdateStage::Installing,UpdateStage::Failed,UpdateStage::Unavailable})
        for(const bool certificate:{false,true})
            pages.push_back(BuildMenu(MenuPage::About,apps,presets,0,-1,0,AboutState{L"0.3.18",true,false,stage,stage==UpdateStage::Available?L"0.3.19":L"",certificate}));
    std::vector<std::wstring> names;
    for(const auto& page:pages)for(const auto& entry:page)if(entry.visual.target.starts_with(L"reel:"))names.push_back(entry.visual.name);
    std::sort(names.begin(),names.end());names.erase(std::unique(names.begin(),names.end()),names.end());
    return names;
}
// The center shows one line; a name wider than it would be cut off. The smallest reel is the tightest, because
// text stops shrinking at a size that can still be read.
void NamesFit() {
    for(const auto* file:{vi::kJapaneseFontFiles[0],vi::kJapaneseFontFiles[1],vi::kChineseFontFiles[0],vi::kChineseFontFiles[1]})
        Check(std::filesystem::exists(ExecutableFolder()/file),"the bundled Chinese and Japanese fonts are beside the program");
    com_ptr<IDWriteFactory5> factory;
    winrt::check_hresult(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory5),reinterpret_cast<IUnknown**>(factory.put())));
    com_ptr<IDWriteFontFallback> fallback;
    winrt::check_hresult(CreateCjkFallback(factory.get(),ExecutableFolder(),fallback.put()));
    const auto width=[&](const std::wstring& text,Language language,float dip,float dpi) {
        com_ptr<IDWriteTextFormat> format;
        winrt::check_hresult(factory->CreateTextFormat(TextFamilyForPx(dip*dpi/96),nullptr,static_cast<DWRITE_FONT_WEIGHT>(vi::kTextWeight),DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,dip,HasKana(text)?vi::kJapaneseLocale:LocaleName(language),format.put()));
        winrt::check_hresult(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP));
        winrt::check_hresult(format.as<IDWriteTextFormat1>()->SetFontFallback(fallback.get()));
        com_ptr<IDWriteTextLayout> layout;
        winrt::check_hresult(factory->CreateTextLayout(text.c_str(),static_cast<UINT32>(text.size()),format.get(),10000,100,layout.put()));
        DWRITE_TEXT_METRICS metrics{};
        winrt::check_hresult(layout->GetMetrics(&metrics));
        return metrics.widthIncludingTrailingWhitespace;
    };
    for(const float monitor:{96.f,144.f})for(const float step:vi::kReelSizeSteps) {
        const float dpi=std::round(monitor*vi::kReelScale*step),label=FloorDip(vi::kLabelSize,vi::kLabelMinimumPx,dpi);
        Check(label*dpi/96>=vi::kLabelMinimumPx-.001f && FloorDip(vi::kMonogramSize,vi::kMonogramMinimumPx,dpi)*dpi/96>=vi::kMonogramMinimumPx-.001f,"text never gets smaller than it can be read");
        for(const auto language:{Language::English,Language::SimplifiedChinese,Language::Japanese}) {
            SetLanguage(language);
            for(const auto& name:ReelNames())
                Check(width(name,language,label,dpi)<=vi::kLabelWidth,"\""+winrt::to_string(name)+"\" fits the center at "+std::to_string(std::lround(dpi))+" DPI");
        }
    }
    SetLanguage(Language::English);
}

void Icons() {
    // This program has no icon of its own to show, so Windows would answer with its stock one.
    wchar_t self[MAX_PATH]{};GetModuleFileNameW(nullptr,self,MAX_PATH);
    const auto probe=(std::filesystem::path(self).parent_path()/L"launch_probe.exe").wstring();
    const AppTarget plain{L"Tool",TargetKind::Shell,probe,L"",L""},command{L"Prompt",TargetKind::Shell,L"C:\\Windows\\System32\\cmd.exe",L"",L""};
    const AppTarget claude{L"Claude",TargetKind::Aumid,L"Claude_pzs8sxrjxfjjc!Claude",L"",L""},add{L"",TargetKind::Shell,L"reel:add",L"",L""};
    std::vector<AppTarget> pending;
    for(const auto* name:{L"Antigravity",L"JetBrains IDE",L"Junie"})pending.push_back({name,TargetKind::Shell,L"",L"",L""});
    std::vector<AppTarget> all{plain,command,claude};
    all.insert(all.end(),pending.begin(),pending.end());
    PrepareArtwork(all,96);
    Check(ArtworkIdentity(plain,false)==L"generic","a program without an icon gets the generic one");
    Check(ClassifyArtwork(command)!=ArtworkClass::Generic && ClassifyArtwork(claude)==ArtworkClass::Plated && ClassifyArtwork(add)==ArtworkClass::Command,"others keep their own");
    Check(ArtworkIdentity(pending[0],false)==L"source|antigravity" && ArtworkIdentity(pending[1],false)==L"source|jetbrains" && ArtworkIdentity(pending[2],false)==L"source|junie",
        "agents that still need a program do not share an icon");
    ReleaseArtwork(nullptr);
    const auto tray=[](bool light,std::optional<COLORREF> contrast) {return TrayIconStyleFor(true,144,light,contrast);};
    Check(tray(false,{}).size==24 && tray(false,{}).color==RGB(255,255,255) && tray(true,{}).color==RGB(0,0,0) && tray(false,RGB(255,255,0)).color==RGB(255,255,0),
        "the single-color tray icon follows the taskbar and a contrast theme");
}

void EditorSheet() {
    Check(editor::EnterTarget(L"Button",104,7)==104 && editor::EnterTarget(L"Edit",103,7)==7 && editor::EnterTarget(nullptr,0,7)==7,"Enter presses the focused button, or else the main one");
    for(const UINT dpi:{96u,120u,168u}) {
        Check(editor::ViewportHeight(vi::kEditorListRows,vi::kEditorRow,dpi)==vi::kEditorListRows*editor::Px(vi::kEditorRow,dpi),"the app list shows whole rows");
        const float stroke=editor::StrokeDip(vi::kEditorStroke,dpi)*dpi/96;
        Check(stroke>=1 && std::abs(stroke-std::round(stroke))<.001f,"lines cover whole pixels");
    }
}
}

void LookTests() {Contrast();NamesFit();Icons();EditorSheet();}
