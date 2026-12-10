// Motion blur: a clip action that blends each output frame from the source frames around it and
// writes the result at 60 fps beside the clip, through Ombra's frame pass. Runs confined: it
// sees the clip only as GPU textures Ombra hands over.

#include "ombra.h"

#include "blur_plan.h"
#include "blend_ps.h"
#include "blend_vs.h"

#include <wrl/client.h>

#include <cstring>
#include <string>

using Microsoft::WRL::ComPtr;
using motion_blur::Blend;

namespace {

constexpr int kOutFps = 60;

// The user's settings (addon.json "settings"); Ombra hands over each one, its default if unset.
struct Options {
    double                 amount    = 1.0;
    motion_blur::Weighting weighting = motion_blur::Weighting::kEqual;
    float                  gamma     = 1.0f;  // Blur's default: blend the stored values
};

Options ReadOptions(const ombra::Json& settings) {
    Options o;
    o.amount             = settings["amount"].Number(o.amount);
    o.gamma              = static_cast<float>(settings["gamma"].Number(o.gamma));
    const std::string& w = settings["weighting"].String();
    if (w == "pyramid") o.weighting = motion_blur::Weighting::kPyramid;
    if (w == "gaussian_sym") o.weighting = motion_blur::Weighting::kGaussianSym;
    return o;
}

// Matches blend.hlsl's cbuffer.
struct BlendConstants {
    float    weights[16];
    uint32_t slices[16];
    uint32_t count;
    float    gamma;
    uint32_t pad[2];
};
static_assert(sizeof(BlendConstants) % 16 == 0);

// The GPU side: the last `depth` source frames in a texture array, and one draw that blends a
// window of them into the output.
class Blender {
public:
    bool Init(ID3D11Device* device, int width, int height, int depth, float gamma) {
        depth_ = depth;
        gamma_ = gamma;
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width            = static_cast<UINT>(width);
        desc.Height           = static_cast<UINT>(height);
        desc.MipLevels        = 1;
        desc.ArraySize        = static_cast<UINT>(depth);
        desc.Format           = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage            = D3D11_USAGE_DEFAULT;
        desc.BindFlags        = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(device->CreateTexture2D(&desc, nullptr, &history_))) return false;
        if (FAILED(device->CreateShaderResourceView(history_.Get(), nullptr, &history_view_))) return false;
        if (FAILED(device->CreateVertexShader(kBlendVS, sizeof(kBlendVS), nullptr, &vs_))) return false;
        if (FAILED(device->CreatePixelShader(kBlendPS, sizeof(kBlendPS), nullptr, &ps_))) return false;
        D3D11_BUFFER_DESC cb{};
        cb.ByteWidth      = sizeof(BlendConstants);
        cb.Usage          = D3D11_USAGE_DYNAMIC;
        cb.BindFlags      = D3D11_BIND_CONSTANT_BUFFER;
        cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(device->CreateBuffer(&cb, nullptr, &constants_))) return false;
        viewport_ = {0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1};
        return true;
    }

    void Store(ID3D11DeviceContext* context, ID3D11Texture2D* frame, int64_t index) {
        const UINT slice = static_cast<UINT>(index % depth_);
        context->CopySubresourceRegion(history_.Get(), D3D11CalcSubresource(0, slice, 1), 0, 0, 0, frame, 0, nullptr);
    }

    bool Draw(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Texture2D* output, const Blend& blend,
              const std::vector<float>& weights) {
        if (!target_) {
            // The output texture is the same one for the whole pass, so one view serves it.
            if (FAILED(device->CreateRenderTargetView(output, nullptr, &target_))) return false;
            output_ = output;
        }
        if (output != output_) return false;

        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(constants_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return false;
        BlendConstants c{};
        c.count = static_cast<uint32_t>(blend.frames.size());
        for (size_t k = 0; k < blend.frames.size(); ++k) {
            c.weights[k] = weights[k];
            c.slices[k]  = static_cast<uint32_t>(blend.frames[k] % depth_);
        }
        c.gamma = gamma_;
        std::memcpy(mapped.pData, &c, sizeof(c));
        context->Unmap(constants_.Get(), 0);

        ID3D11RenderTargetView* targets[] = {target_.Get()};
        ID3D11ShaderResourceView* views[] = {history_view_.Get()};
        ID3D11Buffer* buffers[]           = {constants_.Get()};
        context->OMSetRenderTargets(1, targets, nullptr);
        context->RSSetViewports(1, &viewport_);
        context->IASetInputLayout(nullptr);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vs_.Get(), nullptr, 0);
        context->PSSetShader(ps_.Get(), nullptr, 0);
        context->PSSetShaderResources(0, 1, views);
        context->PSSetConstantBuffers(0, 1, buffers);
        context->Draw(3, 0);
        // Unbind the output: Ombra copies it out on its own device once it's handed back.
        ID3D11RenderTargetView* none[] = {nullptr};
        context->OMSetRenderTargets(1, none, nullptr);
        return true;
    }

private:
    int                              depth_ = 0;
    float                            gamma_ = 1.0f;
    ComPtr<ID3D11Texture2D>          history_;
    ComPtr<ID3D11ShaderResourceView> history_view_;
    ComPtr<ID3D11VertexShader>       vs_;
    ComPtr<ID3D11PixelShader>        ps_;
    ComPtr<ID3D11Buffer>             constants_;
    ComPtr<ID3D11RenderTargetView>   target_;
    ID3D11Texture2D*                 output_ = nullptr;
    D3D11_VIEWPORT                   viewport_{};
};

// Exit codes: 0 made the clip; 1 failed (the log says why); 2 the clip is too slow to blur.
int RunMotionBlur(ombra::Connection& ombra) {
    const Options   options = ReadOptions(ombra.Settings());
    ombra::ClipInfo clip;
    if (!ombra.ReadClip(clip)) {
        ombra.Log("couldn't read the clip: " + ombra.ErrorMessage());
        return 1;
    }
    CloseHandle(clip.file);  // the frame pass decodes it; only its rate is needed here

    motion_blur::Plan plan;
    std::string       why;
    if (!motion_blur::MakePlan(clip.fps, kOutFps, options.amount, options.weighting, plan, why)) {
        ombra.Log(why);
        ombra.Fail(why);  // the failure toast shows it
        return 2;
    }

    ombra::FramePass pass;
    if (!pass.Start(ombra, {"Motion blur", kOutFps})) {
        ombra.Log("the frame pass didn't start: " + pass.ErrorMessage());
        return 1;
    }
    // The pass's own rate is the one its frames come at.
    if (!motion_blur::MakePlan(pass.SourceFps(), static_cast<int>(pass.Fps()), options.amount, options.weighting, plan,
                               why)) {
        ombra.Log(why);
        ombra.Fail(why);
        return 2;
    }
    ombra.Log("blending " + std::to_string(plan.window) + " frames per output frame, " +
              std::to_string(static_cast<int>(std::lround(plan.source_fps))) + " -> " + std::to_string(plan.out_fps) +
              " fps, " + std::to_string(pass.Width()) + "x" + std::to_string(pass.Height()));

    motion_blur::Scheduler scheduler(plan);
    Blender                blender;
    if (!blender.Init(pass.Device(), pass.Width(), pass.Height(), scheduler.Depth(), options.gamma)) {
        ombra.Log("couldn't create the blend's GPU resources");
        return 1;
    }

    const int64_t total      = pass.FrameCount();
    const int     every      = std::max(1, static_cast<int>(plan.source_fps / 2));  // two progress reports a second of clip
    int64_t       handed     = 0;
    bool          draw_error = false;
    using ombra::FrameAnswer;

    const auto hand_back = [&](ID3D11Texture2D* output, const std::optional<Blend>& blend) {
        if (!blend) return FrameAnswer::kSkip;
        if (!blender.Draw(pass.Device(), pass.Context(), output, *blend, plan.weights)) {
            draw_error = true;
            return FrameAnswer::kStop;
        }
        ++handed;
        return FrameAnswer::kHandBack;
    };
    std::string path;
    const bool  ok = pass.Run(
        [&](const ombra::Frame& f) {
            if (total > 0 && f.index % every == 0) ombra.Progress(std::min(1.0, double(f.index) / double(total)), "Blurring");
            blender.Store(pass.Context(), f.input, f.index);
            return hand_back(f.output, scheduler.OnFrame(f.index));
        },
        [&](ID3D11Texture2D* output) { return hand_back(output, scheduler.OnFlush()); }, &path);
    if (!ok) {
        ombra.Log(draw_error ? "drawing a blended frame failed" : "the frame pass failed: " + pass.ErrorMessage());
        return 1;
    }
    ombra.Log("wrote " + std::to_string(handed) + " frames to " + path);
    return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    ombra::Connection ombra;
    ombra::Run        run;
    if (!ombra.Open() || !ombra.Hello(&run)) return 1;
    return RunMotionBlur(ombra);
}
