#include "Video/VideoLayer.h"

#include <Glassier/Platform/GpuDevice.h>
#include <Glassier/Platform/GpuSurface.h>

#include <windows.h>

#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <utility>

// IID_PPV_ARGS and ComPtr::As expand to __uuidof, a Microsoft extension token that -Wpedantic flags.
#pragma clang diagnostic ignored "-Wlanguage-extension-token"

namespace Lumen {

namespace {

using namespace Glassier;
using Microsoft::WRL::ComPtr;

bool Fail(std::string* error, const char* call, HRESULT code) {
    if (error != nullptr) {
        char text[160];
        std::snprintf(text, sizeof text, "VideoLayer: %s failed: HRESULT 0x%08lX", call, static_cast<unsigned long>(code));
        *error = text;
    }
    return false;
}

// The picture's Y'CbCr as DXGI names it: the matrix and the range, gamma 2.2, chroma over the left luma sample.
DXGI_COLOR_SPACE_TYPE ColorSpaceOf(const VideoFrame& frame) {
    if (frame.matrix == 0) return frame.fullRange ? DXGI_COLOR_SPACE_YCBCR_FULL_G22_LEFT_P601 : DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P601;
    if (frame.matrix == 2) return frame.fullRange ? DXGI_COLOR_SPACE_YCBCR_FULL_G22_LEFT_P2020 : DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P2020;
    return frame.fullRange ? DXGI_COLOR_SPACE_YCBCR_FULL_G22_LEFT_P709 : DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P709;
}

} // namespace

// The card's video processor from the decoder's picture to BGRA at the size shown, and the surface Vulkan takes it from.
struct VideoLayer::Card {
    ComPtr<ID3D11VideoDevice> device;
    ComPtr<ID3D11VideoContext1> context;
    ComPtr<ID3D11VideoProcessorEnumerator> kinds;
    ComPtr<ID3D11VideoProcessor> processor;
    ComPtr<ID3D11Texture2D> converted;
    ComPtr<ID3D11VideoProcessorOutputView> output;
    // The decoder's pictures as the processor's inputs, by texture and place.
    std::map<std::pair<void*, int>, ComPtr<ID3D11VideoProcessorInputView>> inputs;
    std::unique_ptr<Platform::GpuSurface> surface;
    Render::Context* owner = nullptr;
    Render::Texture* texture = nullptr;
    int inWidth = 0, inHeight = 0, outWidth = 0, outHeight = 0;
    bool high = false;
    const VideoFrame* last = nullptr;
};

VideoLayer::VideoLayer() = default;
VideoLayer::~VideoLayer() = default;

CardDevice CardDeviceOf(Platform::WindowRenderer& renderer) {
    CardDevice device;
    ID3D11Device5* d3d = renderer.Gpu()->D3D11();
    ComPtr<ID3D11VideoDevice> video;
    // Without video decoding on the device the decoder keeps one of its own.
    if (d3d != nullptr && SUCCEEDED(d3d->QueryInterface(IID_PPV_ARGS(&video)))) device.d3d11 = static_cast<ID3D11Device*>(d3d);
    return device;
}

bool VideoLayer::ShowCard(Platform::WindowRenderer& renderer, const VideoFrame& frame, Size pixels, std::string* error) {
    if (!card_) card_ = std::make_unique<Card>();
    Card& card = *card_;
    // The picture at its own size halved while it stays at least as large as it is shown: a 4K film in a small window is not
    // converted, copied and sampled at 4K.
    int width = frame.width, height = frame.height;
    while (width / 2 >= pixels.width && height / 2 >= pixels.height && width >= 32 && height >= 32) width /= 2, height /= 2;
    if (&frame == card.last && width == card.outWidth && height == card.outHeight) return true;

    const std::shared_ptr<Platform::GpuDevice>& gpu = renderer.Gpu();
    ID3D11Device5* d3d = gpu->D3D11();
    if (!card.device) {
        HRESULT hr = d3d->QueryInterface(IID_PPV_ARGS(&card.device));
        if (FAILED(hr)) return Fail(error, "ID3D11Device::QueryInterface(ID3D11VideoDevice)", hr);
        hr = gpu->D3D11Context()->QueryInterface(IID_PPV_ARGS(&card.context));
        if (FAILED(hr)) return Fail(error, "ID3D11DeviceContext::QueryInterface(ID3D11VideoContext1)", hr);
    }
    if (!card.processor || card.inWidth != frame.width || card.inHeight != frame.height || card.outWidth != width || card.outHeight != height ||
        card.high != frame.light.High()) {
        // A high dynamic range film's code passes as it is, ten bits a channel, for the kernel that knows its light.
        const bool high = frame.light.High();
        card.processor.Reset(), card.kinds.Reset(), card.output.Reset(), card.converted.Reset(), card.inputs.clear();
        D3D11_VIDEO_PROCESSOR_CONTENT_DESC content{};
        content.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
        content.InputWidth = static_cast<UINT>(frame.width), content.InputHeight = static_cast<UINT>(frame.height);
        content.OutputWidth = static_cast<UINT>(width), content.OutputHeight = static_cast<UINT>(height);
        content.InputFrameRate = {60, 1}, content.OutputFrameRate = {60, 1};
        content.Usage = D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;
        HRESULT hr = card.device->CreateVideoProcessorEnumerator(&content, &card.kinds);
        if (FAILED(hr)) return Fail(error, "ID3D11VideoDevice::CreateVideoProcessorEnumerator", hr);
        hr = card.device->CreateVideoProcessor(card.kinds.Get(), 0, &card.processor);
        if (FAILED(hr)) return Fail(error, "ID3D11VideoDevice::CreateVideoProcessor", hr);
        D3D11_TEXTURE2D_DESC description{};
        description.Width = static_cast<UINT>(width), description.Height = static_cast<UINT>(height);
        description.MipLevels = 1, description.ArraySize = 1;
        description.Format = high ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM;
        description.SampleDesc = {1, 0};
        description.Usage = D3D11_USAGE_DEFAULT;
        description.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        hr = d3d->CreateTexture2D(&description, nullptr, &card.converted);
        if (FAILED(hr)) return Fail(error, "ID3D11Device::CreateTexture2D", hr);
        D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC view{};
        view.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
        hr = card.device->CreateVideoProcessorOutputView(card.converted.Get(), card.kinds.Get(), &view, &card.output);
        if (FAILED(hr)) return Fail(error, "ID3D11VideoDevice::CreateVideoProcessorOutputView", hr);
        card.surface = Platform::GpuSurface::Create(gpu, width, height, error, high ? Platform::GpuSurface::Kind::Deep : Platform::GpuSurface::Kind::Screen);
        if (!card.surface) return false;
        Render::Context& context = renderer.Context();
        if (card.texture != nullptr) card.owner->ReleaseTexture(card.texture);
        card.owner = &context;
        card.texture = context.CreateTexture({width, height, Render::PixelFormat::Bgra8Unorm, 1}, error);
        if (card.texture == nullptr) return false;
        card.inWidth = frame.width, card.inHeight = frame.height, card.outWidth = width, card.outHeight = height;
        card.high = high;
    }

    ID3D11Texture2D* decoded = static_cast<ID3D11Texture2D*>(frame.card->texture);
    ComPtr<ID3D11VideoProcessorInputView>& input = card.inputs[{frame.card->texture, frame.card->index}];
    frame.card->lock();
    HRESULT hr = S_OK;
    if (!input) {
        D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC view{};
        view.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
        view.Texture2D.ArraySlice = static_cast<UINT>(frame.card->index);
        hr = card.device->CreateVideoProcessorInputView(decoded, card.kinds.Get(), &view, &input);
    }
    if (SUCCEEDED(hr)) {
        ID3D11VideoProcessor* processor = card.processor.Get();
        // The decoder's texture is as large as the coded picture: the picture itself is a part of it.
        const int left = frame.card->left, top = frame.card->top;
        const RECT source{left, top, left + frame.width, top + frame.height}, whole{0, 0, width, height};
        card.context->VideoProcessorSetStreamFrameFormat(processor, 0, D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE);
        card.context->VideoProcessorSetStreamSourceRect(processor, 0, TRUE, &source);
        card.context->VideoProcessorSetStreamDestRect(processor, 0, TRUE, &whole);
        card.context->VideoProcessorSetOutputTargetRect(processor, TRUE, &whole);
        card.context->VideoProcessorSetStreamAutoProcessingMode(processor, 0, FALSE);   // the picture as the film has it, no "enhancement"
        card.context->VideoProcessorSetStreamColorSpace1(processor, 0, ColorSpaceOf(frame));
        card.context->VideoProcessorSetOutputColorSpace1(processor, card.high && frame.matrix == 2 ? DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P2020 : DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
        D3D11_VIDEO_PROCESSOR_STREAM stream{};
        stream.Enable = TRUE;
        stream.pInputSurface = input.Get();
        hr = card.context->VideoProcessorBlt(processor, card.output.Get(), 0, 1, &stream);
    }
    frame.card->unlock();
    if (FAILED(hr)) return Fail(error, "ID3D11VideoContext::VideoProcessorBlt", hr);
    if (!card.surface->CopyFrom(card.converted.Get(), 0, 0, error)) return false;
    if (!(card.high ? TakeToned(*card.owner, card.texture, *card.surface, frame, error) : card.owner->UpdateTextureFrom(card.texture, *card.surface, 1.0, error))) return false;
    layer_.SetContents(card.texture, width, height);
    card.last = &frame;
    return true;
}

void VideoLayer::ReleaseCard() {
    if (!card_) return;
    if (card_->texture != nullptr) card_->owner->ReleaseTexture(card_->texture);
    card_.reset();
}

} // namespace Lumen
