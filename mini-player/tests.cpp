// Tests for player.h and cover.h. Prints each failure; exits 1 if any.

#include "cover.h"
#include "player.h"

#include <cstdio>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace {

int g_failures = 0;

#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                               \
        }                                                               \
    } while (0)

using namespace mini_player;
using ombra::Json;
using Sessions = std::vector<Session>;

void ItGoesWhereSomethingPlays() {
    Follower f;
    CHECK(f.Look({}) == -1);
    CHECK(f.Look({{"a", false, false}, {"b", false, true}}) == 1);  // Windows' choice
    CHECK(f.Look({{"a", false, true}, {"b", false, false}}) == 1);  // not from one paused player to another
    CHECK(f.Look({{"a", true, false}, {"b", false, true}}) == 0);
    CHECK(f.Look({{"a", true, false}, {"b", true, true}}) == 0);  // still playing: it stays
    CHECK(f.Look({{"a", false, false}, {"b", true, false}}) == 1);
    CHECK(f.Look({{"a", false, false}}) == 0);
    CHECK(f.Look({}) == -1);
}

void WhatTheUserSwitchedToStays() {
    Follower       f;
    const Sessions both{{"a", true, true}, {"b", true, false}};
    CHECK(f.Look(both) == 0);
    CHECK(f.Switch(both) == 1);
    CHECK(f.Look(both) == 1);
    // Paused, with the other playing on all along.
    CHECK(f.Look({{"a", true, true}, {"b", false, false}}) == 1);
    // The other one pauses and starts again: now it is the one meant.
    CHECK(f.Look({{"a", false, true}, {"b", false, false}}) == 1);
    CHECK(f.Look({{"a", true, true}, {"b", false, false}}) == 0);
    // From here it follows by itself again.
    CHECK(f.Look({{"a", false, true}, {"b", true, false}}) == 1);
}

void SwitchingToAPausedOne() {
    Follower       f;
    const Sessions s{{"a", true, true}, {"b", false, false}, {"c", false, false}};
    CHECK(f.Look(s) == 0);
    CHECK(f.Switch(s) == 1);
    CHECK(f.Look(s) == 1);
    CHECK(f.Switch(s) == 2);
    CHECK(f.Switch(s) == 0);  // round
    CHECK(f.Switch(s) == 1);
    CHECK(f.Look({{"a", true, true}, {"c", false, false}}) == 0);                     // it closed
    CHECK(f.Look({{"a", true, true}, {"b", false, false}, {"c", false, false}}) == 0);  // back, and no longer chosen
    CHECK(f.Look({{"b", false, false}, {"a", true, true}}) == 1);                     // in another order
}

void SwitchingWithNobodyElse() {
    Follower f;
    CHECK(f.Switch({}) == -1);
    CHECK(f.Switch({{"a", false, false}}) == 0);
    CHECK(f.Look({{"a", false, false}, {"b", true, false}}) == 1);  // it wasn't a choice
}

Track Song() {
    Track t;
    t.title = "Song title", t.artist = "Artist", t.cover = "@cover";
    t.playing = t.can_toggle = t.can_next = t.can_previous = true;
    return t;
}

void TheRow() {
    Track t = Song();
    Json  l = Layout(t, false);
    CHECK(l["row"].Items().size() == 3);
    CHECK(l["row"].Items()[0]["picture"].String() == "@cover");
    CHECK(l["row"].Items()[0]["width"].Number() == kSmallCover);
    const auto& lines = l["row"].Items()[1]["column"].Items();
    CHECK(lines.size() == 2 && lines[0]["text"].String() == "Song title" && lines[1]["text"].String() == "Artist");
    CHECK(lines[0]["max_width"].Number() == kText && !lines[0].Has("min_width"));  // as wide as the words
    const auto& buttons = l["row"].Items()[2]["row"].Items();
    CHECK(buttons.size() == 3 && buttons[1]["icon"].String() == "pause" && !buttons[1].Has("enabled"));

    t.playing = false, t.can_previous = false, t.others = true;
    l                  = Layout(t, false);
    const auto& paused = l["row"].Items()[2]["row"].Items();
    CHECK(paused.size() == 4 && paused[1]["icon"].String() == "play" && paused[3]["button"].String() == "switch");
    CHECK(paused[0].Has("enabled") && !paused[0]["enabled"].Bool(true));
}

void TheLargeCover() {
    Track t = Song();
    Json  l = Layout(t, true);
    CHECK(l["column"].Items().size() == 3);
    CHECK(l["column"].Items()[0]["width"].Number() == kText);
    CHECK(l["column"].Items()[2]["row"].Items()[1]["primary"].Bool());
    t.others        = true;
    l               = Layout(t, true);
    const auto& row = l["column"].Items()[2]["row"].Items();
    CHECK(row.size() == 3 && row[1]["row"].Items().size() == 3 && row[2]["button"].String() == "switch");
}

void WhatIsMissing() {
    CHECK(Layout({}, false).IsNull());
    CHECK(Layout({}, true).IsNull());
    Track t = Song();
    t.title.clear();
    const Json l = Layout(t, false);
    CHECK(l["row"].Items()[1]["column"].Items().size() == 1);
    CHECK(l["row"].Items()[1]["column"].Items()[0]["text"].String() == "Artist");
    // Without a cover its place is as large.
    t.cover.clear();
    for (const bool large : {false, true}) {
        const Json  no  = Layout(t, large);
        const Json& box = no[large ? "column" : "row"].Items()[0];
        CHECK(box["pad"].Number() * 2 + box["column"].Items()[0]["size"].Number() == (large ? kText : kSmallCover));
    }
}

void ATextIsCutBetweenCharacters() {
    CHECK(Cut("abc", 3) == "abc");
    CHECK(Cut("abcd", 3) == "abc");
    CHECK(Cut("a\xc3\xa9", 2) == "a");
    CHECK(Cut("\xf0\x9f\x8e\xb5", 3).empty());
    Track t = Song();
    t.title.clear();
    for (int i = 0; i < 200; ++i) t.title += "\xc3\xa9";
    CHECK(Layout(t, false)["row"].Items()[1]["column"].Items()[0]["text"].String().size() == 256);
}

void WordsAreOneLine() {
    CHECK(OneLine("Song\n(Live)") == "Song (Live)");
    CHECK(OneLine("\t a\xc2\x85" "b\xe2\x80\xa8" "c\x7f ") == "a b c");
    CHECK(OneLine("\r\n ").empty());
    CHECK(OneLine("caf\xc3\xa9 \xe2\x80\x9cx\xe2\x80\x9d \xc2\xa0") == "caf\xc3\xa9 \xe2\x80\x9cx\xe2\x80\x9d \xc2\xa0");
    CHECK(OneLine("\xe2\x80") == "\xe2\x80");
}

void ASessionKeepsItsId() {
    uint64_t           last = 0;
    std::vector<Known> a{{"app", "One", "x", ""}, {"app", "Two", "x", ""}, {"other", "One", "x", ""}};
    Name({}, a, last);
    CHECK(a[0].id == "1" && a[1].id == "2" && a[2].id == "3");
    std::vector<Known> b{{"app", "Two", "x", ""}};  // the first closed
    Name(a, b, last);
    CHECK(b[0].id == "2");
    std::vector<Known> c{{"app", "New", "x", ""}, {"app", "Two", "x", ""}};  // one opened, listed first
    Name(b, c, last);
    CHECK(c[0].id == "4" && c[1].id == "2");
    std::vector<Known> d{{"app", "Two", "x", ""}, {"app", "Next song", "x", ""}};  // the other is on to the next song
    Name(c, d, last);
    CHECK(d[0].id == "2" && d[1].id == "4");
    std::vector<Known> e{{"app", "p", "x", ""}, {"app", "q", "x", ""}};  // both are: no telling
    Name(d, e, last);
    CHECK(e[0].id == "5" && e[1].id == "6");
    std::vector<Known> f{{"app", "same", "", ""}, {"app", "same", "", ""}};
    Name({}, f, last);
    CHECK(f[0].id != f[1].id);
}

void AskingAgainTakesLonger() {
    Retry r;
    CHECK(!r.Due(1000000));
    r.Failed(1000);
    CHECK(!r.Due(2999) && r.Due(3000) && !r.Due(3001));
    r.Failed(3000);
    CHECK(!r.Due(6999) && r.Due(7000));
    for (int i = 0; i < 20; ++i) r.Failed(0);
    CHECK(!r.Due(59999) && r.Due(60000));
    r.Failed(0);
    r.Answered();
    CHECK(!r.Due(1000000));
    r.Failed(0);
    CHECK(r.Due(2000));
}

// A picture file in memory, of noise: the hardest to make small.
Microsoft::WRL::ComPtr<IStream> Noise(UINT w, UINT h) {
    using Microsoft::WRL::ComPtr;
    std::string pixels(static_cast<size_t>(w) * h * 3, '\0');
    unsigned    seed = 1;
    for (char& c : pixels) c = static_cast<char>((seed = seed * 1103515245 + 12345) >> 16);
    ComPtr<IWICImagingFactory>    factory;
    ComPtr<IWICBitmap>            bitmap;
    ComPtr<IStream>               out;
    ComPtr<IWICBitmapEncoder>     encoder;
    ComPtr<IWICBitmapFrameEncode> page;
    CHECK(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))));
    CHECK(SUCCEEDED(factory->CreateBitmapFromMemory(w, h, GUID_WICPixelFormat24bppBGR, w * 3, static_cast<UINT>(pixels.size()),
                                                    reinterpret_cast<BYTE*>(pixels.data()), &bitmap)));
    CHECK(SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &out)));
    CHECK(SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)));
    CHECK(SUCCEEDED(encoder->Initialize(out.Get(), WICBitmapEncoderNoCache)) && SUCCEEDED(encoder->CreateNewFrame(&page, nullptr)));
    CHECK(SUCCEEDED(page->Initialize(nullptr)) && SUCCEEDED(page->WriteSource(bitmap.Get(), nullptr)));
    CHECK(SUCCEEDED(page->Commit()) && SUCCEEDED(encoder->Commit()));
    CHECK(SUCCEEDED(out->Seek({}, STREAM_SEEK_SET, nullptr)));
    return out;
}

void AnyCoverFits() {
    for (const auto [w, h] : {std::pair<UINT, UINT>{1000, 600}, {64, 64}, {1, 300}}) {
        const std::string jpeg = SmallCover(Noise(w, h).Get());
        CHECK(!jpeg.empty() && jpeg.size() <= kCoverBytes);
        CHECK(jpeg.starts_with("\xff\xd8\xff"));
    }
    Microsoft::WRL::ComPtr<IStream> junk;
    CHECK(SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &junk)));
    CHECK(SUCCEEDED(junk->Write("not a picture", 13, nullptr)) && SUCCEEDED(junk->Seek({}, STREAM_SEEK_SET, nullptr)));
    CHECK(SmallCover(junk.Get()).empty());
}

// A picture that is all hole becomes the grey behind it, whatever colour the hole has.
void AHoleIsGrey() {
    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory>    factory;
    ComPtr<IWICBitmap>            bitmap;
    ComPtr<IStream>               file;
    ComPtr<IWICBitmapEncoder>     encoder;
    ComPtr<IWICBitmapFrameEncode> page;
    std::vector<BYTE>             clear;
    for (int i = 0; i < 32 * 32; ++i) clear.insert(clear.end(), {0, 0, 255, 0});
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    CHECK(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))));
    CHECK(SUCCEEDED(factory->CreateBitmapFromMemory(32, 32, format, 128, static_cast<UINT>(clear.size()), clear.data(), &bitmap)));
    CHECK(SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &file)));
    CHECK(SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)));
    CHECK(SUCCEEDED(encoder->Initialize(file.Get(), WICBitmapEncoderNoCache)) && SUCCEEDED(encoder->CreateNewFrame(&page, nullptr)));
    CHECK(SUCCEEDED(page->Initialize(nullptr)) && SUCCEEDED(page->SetSize(32, 32)) && SUCCEEDED(page->SetPixelFormat(&format)));
    CHECK(SUCCEEDED(page->WriteSource(bitmap.Get(), nullptr)) && SUCCEEDED(page->Commit()) && SUCCEEDED(encoder->Commit()));
    CHECK(SUCCEEDED(file->Seek({}, STREAM_SEEK_SET, nullptr)));
    const std::string jpeg = SmallCover(file.Get());

    ComPtr<IStream>               in;
    ComPtr<IWICBitmapDecoder>     decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    BYTE                          bgr[3]{};
    const WICRect                 middle{128, 128, 1, 1};
    CHECK(SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &in)) && SUCCEEDED(in->Write(jpeg.data(), static_cast<ULONG>(jpeg.size()), nullptr)) &&
          SUCCEEDED(in->Seek({}, STREAM_SEEK_SET, nullptr)));
    CHECK(SUCCEEDED(factory->CreateDecoderFromStream(in.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) &&
          SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(frame->CopyPixels(&middle, 3, 3, bgr)));
    for (const BYTE c : bgr) CHECK(c >= kBehind - 3 && c <= kBehind + 3);
}

}  // namespace

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 1;
    ItGoesWhereSomethingPlays();
    WhatTheUserSwitchedToStays();
    SwitchingToAPausedOne();
    SwitchingWithNobodyElse();
    TheRow();
    TheLargeCover();
    WhatIsMissing();
    ATextIsCutBetweenCharacters();
    WordsAreOneLine();
    ASessionKeepsItsId();
    AskingAgainTakesLonger();
    AnyCoverFits();
    AHoleIsGrey();
    if (g_failures) std::printf("%d failures\n", g_failures);
    return g_failures ? 1 : 0;
}
