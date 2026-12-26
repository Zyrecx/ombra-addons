// A song's cover as the small JPEG Ombra takes: whatever picture the player gives, cut to a square,
// scaled down and written again.
#pragma once

#include <windows.h>
#include <objidl.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <string>
#include <vector>

namespace mini_player {

inline constexpr UINT   kCoverPixels = 256;        // the large look on a display at 170%
inline constexpr size_t kCoverBytes  = 45 * 1024;  // a little under what Ombra takes at once

inline constexpr BYTE   kBehind      = 0x2a;       // the grey seen through a picture with holes

inline std::string WriteJpeg(IWICImagingFactory* factory, IWICBitmapSource* pixels, float quality) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IStream>               out;
    ComPtr<IWICBitmapEncoder>     encoder;
    ComPtr<IWICBitmapFrameEncode> page;
    ComPtr<IPropertyBag2>         options;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &out)) || FAILED(factory->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &encoder)) ||
        FAILED(encoder->Initialize(out.Get(), WICBitmapEncoderNoCache)) || FAILED(encoder->CreateNewFrame(&page, &options)))
        return {};
    wchar_t   name[] = L"ImageQuality";
    PROPBAG2  option{};
    VARIANT   value{};
    option.pstrName = name;
    value.vt        = VT_R4;
    value.fltVal    = quality;
    STATSTG written{};
    if (FAILED(options->Write(1, &option, &value)) || FAILED(page->Initialize(options.Get())) || FAILED(page->WriteSource(pixels, nullptr)) ||
        FAILED(page->Commit()) || FAILED(encoder->Commit()) || FAILED(out->Stat(&written, STATFLAG_NONAME)))
        return {};
    std::string jpeg(static_cast<size_t>(written.cbSize.QuadPart), '\0');
    ULONG       got = 0;
    if (FAILED(out->Seek({}, STREAM_SEEK_SET, nullptr)) || FAILED(out->Read(jpeg.data(), static_cast<ULONG>(jpeg.size()), &got)) || got != jpeg.size())
        return {};
    return jpeg;
}

// Empty when it isn't a picture Windows can read. Needs COM on this thread.
inline std::string SmallCover(IStream* in) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory>    factory;
    ComPtr<IWICBitmapDecoder>     decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    UINT                          w = 0, h = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateDecoderFromStream(in, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&w, &h)) || !w || !h)
        return {};

    // Its middle: a video's picture is wide.
    const UINT                  side = (std::min)(w, h);
    const WICRect               middle{static_cast<INT>((w - side) / 2), static_cast<INT>((h - side) / 2), static_cast<INT>(side), static_cast<INT>(side)};
    ComPtr<IWICBitmapClipper>   clipper;
    ComPtr<IWICBitmapScaler>    scaler;
    ComPtr<IWICFormatConverter> converted;
    ComPtr<IWICBitmap>          pixels;
    if (FAILED(factory->CreateBitmapClipper(&clipper)) || FAILED(clipper->Initialize(frame.Get(), &middle)) ||
        FAILED(factory->CreateFormatConverter(&converted)) ||
        FAILED(converted->Initialize(clipper.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(factory->CreateBitmapScaler(&scaler)) ||
        FAILED(scaler->Initialize(converted.Get(), kCoverPixels, kCoverPixels, WICBitmapInterpolationModeFant)))
        return {};
    std::vector<BYTE> bgra(size_t{kCoverPixels} * kCoverPixels * 4), bgr;
    if (FAILED(scaler->CopyPixels(nullptr, kCoverPixels * 4, static_cast<UINT>(bgra.size()), bgra.data()))) return {};
    for (size_t i = 0; i < bgra.size(); i += 4)  // a JPEG has no holes
        for (size_t c = 0; c < 3; ++c) bgr.push_back(static_cast<BYTE>((std::min)(255, bgra[i + c] + kBehind * (255 - bgra[i + 3]) / 255)));
    if (FAILED(factory->CreateBitmapFromMemory(kCoverPixels, kCoverPixels, GUID_WICPixelFormat24bppBGR, kCoverPixels * 3,
                                               static_cast<UINT>(bgr.size()), bgr.data(), &pixels)))
        return {};
    for (const float quality : {0.88f, 0.7f, 0.5f, 0.3f}) {
        std::string jpeg = WriteJpeg(factory.Get(), pixels.Get(), quality);
        if (jpeg.size() <= kCoverBytes) return jpeg;
    }
    return {};
}

}  // namespace mini_player
