#include "check.h"
#include "updates.h"
#include <algorithm>
#include <iterator>

// Which release a reel is offered, and which package it accepts. The download and the signature check run in the
// update flow of tests/run-reel-seam.py; tools/check-release.ps1 checks the packages before they are published.
using namespace reel;
namespace {
std::wstring Release(const wchar_t* tag,const wchar_t* asset,const wchar_t* url=L"https://github.com/o/r/a.msix",const wchar_t* more=L"") {
    return std::wstring(L"{\"tag_name\":\"")+tag+L"\","+more+L"\"assets\":[{\"name\":\""+asset+L"\",\"browser_download_url\":\""+url+
        L"\",\"size\":7,\"digest\":\"sha256:CCC06E1A2F4BE5FF373834F0ACF4BBCC7531DDA00009E30CDC009D23E93EAC6B\"}]}";
}
std::optional<UpdateOffer> Offer(const std::wstring& releases,PackageVersion running={0,3,17,0}) {return NewestUpdate(L"["+releases+L"]",running,L"x64");}
}

void UpdateTests() {
    Check(ParseVersion(L"v0.3.8-beta")==PackageVersion{0,3,8,0} && ParseVersion(L"r0.3.19")==PackageVersion{0,3,19,0} && ParseVersion(L"1.2.3.4")==PackageVersion{1,2,3,4},"tags read as versions");
    for(const auto* bad:{L"",L"v",L"rv1.2",L"nightly",L"1",L"1..2",L"1.2.3.4.5",L"1.70000",L"1.2."})Check(!ParseVersion(bad),"anything else does not");
    Check(PackageVersion{0,3,10,0}>PackageVersion{0,3,9,9},"versions compare part by part");

    const auto v18=Release(L"v0.3.18",L"CopilotReel_0.3.18.0_x64.msix"),r19=Release(L"r0.3.19",L"CopilotReel_0.3.19.0_x64.msix");
    const auto offer=Offer(v18+L","+r19);
    Check(offer && offer->tag==L"r0.3.19" && offer->size==7 && offer->sha256.starts_with(L"ccc06e1a"),"the newest release is offered with its size and hash");
    Check(!Offer(v18,{0,3,18,0}) && !NewestUpdate(L"["+v18+L"]",{0,3,17,0},L"arm64"),"nothing is offered twice, or for another processor");
    Check(!Offer(Release(L"v0.4.0",L"CopilotReel_0.4.0.0_x64.msix",L"https://a/b.msix",L"\"draft\":true,")),"a draft is not");
    for(const auto& bad:{Release(L"v0.4.0",L"CopilotReel_0.3.99.0_x64.msix"),Release(L"v0.4.0",L"CopilotReel_0.4.0.0_x64.msix",L"http://a/b.msix"),
                         Release(L"v0.4.0",L"CopilotReel_0.4.0-x/../evil_x64.msix"),Release(L"v0.4.0",L"CopilotReel_0.4.0_x64 .msix")})
        Check(!Offer(bad),"nor another version's package, plain HTTP, or a name that is a path");
    bool threw=false;
    try {Offer(L"{\"message\":\"rate limit");} catch(...) {threw=true;}
    Check(threw,"an answer that is not JSON fails the check");

    // v releases are signed with the first certificate, r releases with the last (updates.h).
    Check(Offer(v18)->signer==kTrustedSigners[0] && offer->signer==kTrustedSigners[1] && std::size(kTrustedSigners)==2,"the tag announces the certificate");
    for(const auto signer:kTrustedSigners)
        Check(signer.size()==40 && signer.find_first_not_of(L"0123456789ABCDEF")==signer.npos,"which is spelled as Windows spells a thumbprint");
    Check(!CertificateInstalled(L"0123456789ABCDEF0123456789ABCDEF01234567") && !CertificateInstalled(L"nonsense"),"an unknown certificate is not installed");

    const PackageIdentity running{L"CopilotReel.Desktop",L"CN=CopilotReel Development",L"x64",{0,3,17,0}};
    auto package=running;
    package.version={0,3,18,0};
    Check(IdentityMismatch(package,running,{0,3,18,0}).empty(),"a newer package of this reel is accepted");
    Check(!IdentityMismatch(running,running,{0,3,17,0}).empty() && !IdentityMismatch(package,running,{0,3,19,0}).empty(),"not an old one, or another than the release named");
    for(auto PackageIdentity::*field:{&PackageIdentity::name,&PackageIdentity::publisher,&PackageIdentity::architecture}) {
        auto other=package;other.*field=L"other";
        Check(!IdentityMismatch(other,running,{0,3,18,0}).empty(),"nor another name, publisher or processor");
    }
}
