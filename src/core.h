#pragma once
#include "vi_tokens.h"
#include <cmath>
#include <algorithm>
#include <optional>
#include <string_view>
#include <cstdint>
#include <cstdlib>
#include <utility>

namespace reel {
constexpr double kPi = 3.14159265358979323846;

struct WorkArea { int left, top, right, bottom; };
struct WheelPlacement {
    int left = 0, top = 0, size = 0;
    double centerX = 0, centerY = 0;
    bool fits = false;
};

// Use the complete drawing footprint, including shadow padding. All positions
// are physical screen pixels; negative coordinates support secondary monitors.
// The pointer is the origin unless the complete footprint crosses a work-area
// boundary. In that case use only the minimum translation needed to contain it.
// Wherever the clamp leaves the pointer, on the plate or off it, selection goes by
// direction from the plate center as soon as the pointer moves; there is no center entry.
inline WheelPlacement PlaceWheel(int pointerX, int pointerY, WorkArea work, int size) {
    WheelPlacement result;
    if(size <= 0 || work.right-work.left < size || work.bottom-work.top < size) return result;
    result.left=std::clamp(pointerX-size/2,work.left,work.right-size);
    result.top=std::clamp(pointerY-size/2,work.top,work.bottom-size);
    result.size=size;
    result.centerX=result.left+size/2.0;
    result.centerY=result.top+size/2.0;
    result.fits=true;
    return result;
}

// URI activations can arrive out of process-creation order. An Up tombstone
// rejects a delayed Down from the same older physical gesture.
class HoldOrdering {
public:
    bool Start(uint64_t stamp) {
        if(stamp<=lastStop_ || stamp<=lastStart_) return false;
        lastStart_=stamp;return true;
    }
    bool Stop(uint64_t stamp) {
        lastStop_=std::max(lastStop_,stamp);
        return stamp>=lastStart_;
    }
private:
    uint64_t lastStart_=0,lastStop_=0;
};

// One meaning per Copilot event in every state. Closed: a tap opens the preferred agent
// and a hold opens the reel. The opening hold selects by direction and its release
// resolves once. A persistent menu (entered by drilling in, or a preview) confirms
// with a tap or with the release of a new hold; it never launches the preferred agent
// and never re-places the plate. Nothing reaches the reel behind an editor or picker.
enum class CopilotRoute { Ignore, LaunchPreferred, Open, Resume, Release, Confirm };
struct ReelContext { bool open=false, blocked=false; };
class ReelInput {
public:
    void Opened(bool persistent,uint64_t stamp) {persistent_=persistent;held_=!persistent;pageAt_=stamp;}
    // A page change always ends the hold, so its late release cannot also choose a child.
    void PageShown(uint64_t stamp) {persistent_=true;held_=false;pageAt_=std::max(pageAt_,stamp);}
    void Closed() {persistent_=held_=false;}
    void EndHold() {held_=false;}
    // The preferred agent was just opened by a tap.
    void Launched(uint64_t stamp) {launchedAt_=stamp;}
    // One press can arrive twice at a cold start: as the start itself, and as a second activation by the
    // Shell that another process passes on, stamped when that process began: before the launch or in the
    // moment after it. Only a recent launch counts, so a clock that was set back never silences a tap.
    bool SamePress(uint64_t stamp) const {
        return launchedAt_ && stamp<launchedAt_+kMoment && launchedAt_<stamp+kOnePress;
    }
    CopilotRoute Tap(uint64_t stamp,ReelContext reel) const {
        if(reel.blocked)return CopilotRoute::Ignore;
        if(!reel.open)return CopilotRoute::LaunchPreferred;
        // No physical tap happens during a hold, and a tap older than the page on screen is stale.
        if(held_ || !persistent_ || stamp<=pageAt_)return CopilotRoute::Ignore;
        return CopilotRoute::Confirm;
    }
    CopilotRoute HoldStart(uint64_t stamp,ReelContext reel) {
        if(reel.blocked || held_ || (reel.open && !persistent_) || !ordering_.Start(stamp))return CopilotRoute::Ignore;
        if(!reel.open)return CopilotRoute::Open;
        held_=true;return CopilotRoute::Resume;
    }
    CopilotRoute HoldStop(uint64_t stamp,ReelContext reel) {
        const bool ordered=ordering_.Stop(stamp);  // the tombstone is recorded in every state
        if(!held_ || !ordered || reel.blocked || !reel.open)return CopilotRoute::Ignore;
        held_=false;
        return persistent_?CopilotRoute::Confirm:CopilotRoute::Release;
    }
    bool Persistent() const {return persistent_;}
    bool Held() const {return held_;}
private:
    static constexpr uint64_t kOnePress=100'000'000,kMoment=2'500'000;  // 10 s and 250 ms in FILETIME units
    HoldOrdering ordering_;
    bool persistent_=false,held_=false;
    uint64_t pageAt_=0,launchedAt_=0;
};

// Whether the Copilot key has really been let go. The Shell also reports a release when another window takes the
// focus while the key is down, and a new hold 0.3 s later; so a release counts only once the key itself is up, and
// until then the reel samples the key. One reading can fall between two repeats of the key, so it takes a few.
class KeyWatch {
public:
    void Start() {up_=0;}
    bool Released(bool down) {up_=down?0:up_+1;return up_>=kSamples;}
private:
    static constexpr int kSamples=4;  // 60 ms at one sample every 15 ms
    int up_=0;
};

// When an open menu leaves by itself, as Windows' own flyouts do: after a click beside it, or once another
// app is in front. The opening hold is no menu yet: its release decides. The first moment belongs to
// opening the menu: the second click of a double click on the tray icon, or a tray flyout that hands the
// focus back as it closes. The window reports what happened, in GetTickCount64 milliseconds.
enum class FocusRoute { Stay, Wait, TakeBack, Dismiss };
class MenuDismissal {
public:
    // A moment lasts as long as the system's double click, but never less than 0.7 s.
    void DoubleClickTime(uint64_t milliseconds) {moment_=std::max(kMoment,milliseconds);}
    void Opened(uint64_t now) {openedAt_=now;}
    void Dismissed(uint64_t now) {dismissedAt_=now;}
    void CopilotEvent(uint64_t now) {copilotAt_=now;}
    // Reel size can shrink the plate away from under a pointer that is still clicking through its steps:
    // a press at that place, give or take `slop` pixels, is not one beside the menu.
    void Placed() {resized_=false;}
    void Resized(int x,int y) {resized_=true;resizedX_=x;resizedY_=y;}
    bool Settled(uint64_t now) const {return now-openedAt_>moment_;}
    // A mouse button went down beside the plate of an open menu.
    bool PressBeside(int x,int y,int slop,uint64_t now) const {
        return Settled(now) && !(resized_ && std::abs(x-resizedX_)<=slop && std::abs(y-resizedY_)<=slop);
    }
    // The Copilot key puts a window of the Shell in front while it is down, and what it does to the
    // foreground can arrive after its tap or release has.
    bool KeyInUse(bool keyDown,uint64_t now) const {return keyDown || now-copilotAt_<kKeyEcho;}
    void FocusLost(bool keyInUse) {keyTookFocus_=keyInUse;}
    // Decided a moment after the focus went. The Copilot key never closes the menu it is used in: the menu
    // takes the focus back once the key is done. With nothing in front the foreground is still changing hands.
    FocusRoute Focus(bool menuBehind,bool nothingInFront,bool keyInUse) {
        if(menuBehind && keyInUse) {keyTookFocus_=true;return FocusRoute::Wait;}
        if(menuBehind && nothingInFront)return FocusRoute::Wait;
        const bool key=std::exchange(keyTookFocus_,false);
        return !menuBehind?FocusRoute::Stay:key?FocusRoute::TakeBack:FocusRoute::Dismiss;
    }
    // The click on the tray icon that closed the menu does not open it again.
    bool JustDismissed(uint64_t now) const {return now-dismissedAt_<moment_;}
private:
    static constexpr uint64_t kMoment=700,kKeyEcho=1000;
    uint64_t moment_=kMoment,openedAt_=0,dismissedAt_=0,copilotAt_=0;
    bool keyTookFocus_=false,resized_=false;
    int resizedX_=0,resizedY_=0;
};

inline int HitTest(double dx, double dy, unsigned count, double deadZone = vi::kCenterZoneRadius) {
    if (count == 0 || count > 12 || !std::isfinite(dx) || !std::isfinite(dy) ||
        dx * dx + dy * dy <= deadZone * deadZone) return -1;
    double angle = std::atan2(dy, dx) + kPi / 2;
    if (angle < 0) angle += 2 * kPi;
    const double step = 2 * kPi / count;
    return static_cast<int>(std::floor((angle + step / 2) / step)) % count;
}

class GestureState {
public:
    bool Start() {
        if (active_) return false;
        active_ = true; selected_ = -1; ++generation_; return true;
    }
    bool Select(int index, unsigned count) {
        if (!active_) return false;
        const int valid = index >= 0 && static_cast<unsigned>(index) < count ? index : -1;
        if (valid == selected_) return false;
        selected_ = valid; return true;
    }
    bool ObservePointer(double dx,double dy,unsigned count,double deadZone=vi::kCenterZoneRadius) {
        if(!active_ || !std::isfinite(dx) || !std::isfinite(dy)) return false;
        return Select(HitTest(dx,dy,count,deadZone),count);
    }
    std::optional<int> Release() {
        if (!active_) return {};
        const int result = selected_;
        Cancel();
        return result < 0 ? std::optional<int>{} : std::optional<int>{result};
    }
    void Cancel() { active_ = false; selected_ = -1; ++generation_; }
    bool Active() const { return active_; }
    int Selected() const { return selected_; }
    unsigned Generation() const { return generation_; }
private:
    bool active_ = false;
    int selected_ = -1;
    unsigned generation_ = 0;
};

// KeyHold is a hold whose release no message reports (the Shell's argument-less activation
// while the key is down): the resident polls the key instead.
// The numbers travel between processes (CommandPacket), so a removed command leaves its number unused.
enum class Command : unsigned { Background, Settings, Preview, HoldStart, HoldStop, Cancel, Quit, Tap, Diagnostics, KeyHold=10,
    UpdateCheck, UpdateInstall, Invalid };

inline Command ParseUri(std::wstring_view uri) {
    // This private activation protocol intentionally accepts no launch targets. Behind a Shell
    // feature flag the Shell appends "&inputTimestamp=<ms>" to every state; nothing else is accepted.
    constexpr std::wstring_view prefix = L"copilot-reel://?state=", stamp = L"&inputTimestamp=";
    if (!uri.starts_with(prefix)) return Command::Invalid;
    uri.remove_prefix(prefix.size());
    if (const auto extra = uri.find(L'&'); extra != std::wstring_view::npos) {
        if (!uri.substr(extra).starts_with(stamp)) return Command::Invalid;
        const auto digits = uri.substr(extra + stamp.size());
        if (digits.empty() || digits.size() > 20 ||
            !std::all_of(digits.begin(), digits.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; }))
            return Command::Invalid;
        uri = uri.substr(0, extra);
    }
    if (uri == L"Down") return Command::HoldStart;
    if (uri == L"Up") return Command::HoldStop;
    if (uri == L"Tap") return Command::Tap;
    return Command::Invalid;
}
}
