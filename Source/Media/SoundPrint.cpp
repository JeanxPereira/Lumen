#include "Media/SoundPrint.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/mem.h>
#include <libavutil/tx.h>
#include <libswresample/swresample.h>
}

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <memory>
#include <numbers>
#include <string>
#include <utility>

namespace Lumen {

namespace {

constexpr std::size_t kBands = 33;
constexpr double kLowest = 300.0, kHighest = 2000.0;   // Hz: what every encoding keeps
constexpr float kSilence = 1e-4f;                      // of a window's mean square: some 40 dB under full

struct Closes {
    void operator()(AVFormatContext* format) const { avformat_close_input(&format); }
    void operator()(AVCodecContext* decoder) const { avcodec_free_context(&decoder); }
    void operator()(AVFrame* frame) const { av_frame_free(&frame); }
    void operator()(AVPacket* packet) const { av_packet_free(&packet); }
    void operator()(SwrContext* converter) const { swr_free(&converter); }
};

} // namespace

std::vector<std::uint32_t> PrintOf(std::span<const float> samples) {
    std::vector<std::uint32_t> print;
    if (samples.size() < kPrintWindow) return print;
    AVTXContext* transform = nullptr;
    av_tx_fn run = nullptr;
    const float scale = 1.0f;
    if (av_tx_init(&transform, &run, AV_TX_FLOAT_RDFT, 0, static_cast<int>(kPrintWindow), &scale, 0) < 0) return print;
    // The transform wants its own alignment.
    float* const in = static_cast<float*>(av_malloc(kPrintWindow * sizeof(float)));
    auto* const out = static_cast<AVComplexFloat*>(av_malloc((kPrintWindow / 2 + 1) * sizeof(AVComplexFloat)));
    std::vector<float> window(kPrintWindow);
    for (std::size_t i = 0; i < kPrintWindow; ++i) window[i] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * static_cast<double>(i) / kPrintWindow));
    std::array<std::size_t, kBands + 1> edges{};
    for (std::size_t i = 0; i <= kBands; ++i) edges[i] = static_cast<std::size_t>(std::lround(kLowest * std::pow(kHighest / kLowest, static_cast<double>(i) / kBands) * kPrintWindow / kPrintRate));
    std::array<float, kBands> last{};
    for (std::size_t at = 0; at + kPrintWindow <= samples.size(); at += kPrintStep) {
        float power = 0.0f;
        for (std::size_t i = 0; i < kPrintWindow; ++i) in[i] = samples[at + i] * window[i], power += samples[at + i] * samples[at + i];
        run(transform, out, in, sizeof(float));
        std::array<float, kBands> bands{};
        for (std::size_t band = 0; band < kBands; ++band)
            for (std::size_t bin = edges[band]; bin < std::max(edges[band + 1], edges[band] + 1); ++bin) bands[band] += out[bin].re * out[bin].re + out[bin].im * out[bin].im;
        std::uint32_t bits = 0;
        for (std::size_t band = 0; band + 1 < kBands; ++band)
            if (bands[band] - bands[band + 1] > last[band] - last[band + 1]) bits |= 1u << band;
        print.push_back(power / kPrintWindow < kSilence ? 0 : bits);
        last = bands;
    }
    av_free(in), av_free(out), av_tx_uninit(&transform);
    return print;
}

SoundPrint ReadPrint(const std::filesystem::path& file, FilmPart part, double seconds, std::stop_token stop) {
    AVFormatContext* opened = avformat_alloc_context();
    opened->interrupt_callback = {[](void* token) { return static_cast<std::stop_token*>(token)->stop_requested() ? 1 : 0; }, &stop};
    const std::u8string name = file.u8string();
    if (avformat_open_input(&opened, reinterpret_cast<const char*>(name.c_str()), nullptr, nullptr) < 0) return {};
    const std::unique_ptr<AVFormatContext, Closes> format(opened);
    if (avformat_find_stream_info(opened, nullptr) < 0) return {};
    const AVCodec* codec = nullptr;
    const int index = av_find_best_stream(opened, AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
    if (index < 0 || codec == nullptr) return {};
    for (unsigned i = 0; i < opened->nb_streams; ++i)
        if (static_cast<int>(i) != index) opened->streams[i]->discard = AVDISCARD_ALL;
    const AVStream& stream = *opened->streams[index];
    const std::unique_ptr<AVCodecContext, Closes> decoder(avcodec_alloc_context3(codec));
    if (avcodec_parameters_to_context(decoder.get(), stream.codecpar) < 0) return {};
    decoder->thread_count = 1;
    if (avcodec_open2(decoder.get(), codec, nullptr) < 0) return {};
    const std::unique_ptr<AVFrame, Closes> frame(av_frame_alloc());
    const std::unique_ptr<AVPacket, Closes> packet(av_packet_alloc());
    std::unique_ptr<SwrContext, Closes> converter;
    const double start = opened->start_time != AV_NOPTS_VALUE ? static_cast<double>(opened->start_time) / AV_TIME_BASE : 0.0;
    // The credits' music is one the episodes have in common too.
    if (opened->duration > 0) seconds = std::min(seconds, static_cast<double>(opened->duration) / AV_TIME_BASE * 0.5);
    double from = 0.0;
    if (part == FilmPart::Ending) {
        if (opened->duration <= 0) return {};
        from = static_cast<double>(opened->duration) / AV_TIME_BASE - seconds;
        // By the pictures: some files have an index of those alone.
        const int pictures = av_find_best_stream(opened, AVMEDIA_TYPE_VIDEO, -1, index, nullptr, 0), by = pictures >= 0 ? pictures : index;
        if (av_seek_frame(opened, by, static_cast<std::int64_t>((from + start) / av_q2d(opened->streams[by]->time_base)), AVSEEK_FLAG_BACKWARD) < 0) return {};
    }
    const auto most = static_cast<std::size_t>(seconds * kPrintRate);
    std::vector<float> samples;
    samples.reserve(most + kPrintRate);
    // The sound may begin after the film, or have a hole: each piece goes where its time says.
    const auto take = [&] {
        if (!converter) {
            constexpr AVChannelLayout kMono = AV_CHANNEL_LAYOUT_MONO;
            SwrContext* made = nullptr;
            if (swr_alloc_set_opts2(&made, &kMono, AV_SAMPLE_FMT_FLT, kPrintRate, &frame->ch_layout, static_cast<AVSampleFormat>(frame->format), frame->sample_rate, 0, nullptr) < 0) return false;
            converter.reset(made);
            if (swr_init(made) < 0) return false;
        }
        if (frame->best_effort_timestamp != AV_NOPTS_VALUE) {
            const double at = static_cast<double>(frame->best_effort_timestamp) * av_q2d(stream.time_base) - start - from;
            if (samples.empty() && at < 0.0 && from > 0.0) return true;   // between the picture sought and the part
            const auto place = static_cast<std::size_t>(std::clamp(at, 0.0, seconds) * kPrintRate);
            if (place > samples.size() + kPrintRate / 4) samples.resize(place);
        }
        const int room = swr_get_out_samples(converter.get(), frame->nb_samples);
        const std::size_t had = samples.size();
        samples.resize(had + static_cast<std::size_t>(std::max(room, 0)));
        auto* to = reinterpret_cast<std::uint8_t*>(samples.data() + had);
        const int came = swr_convert(converter.get(), &to, room, const_cast<const std::uint8_t**>(frame->extended_data), frame->nb_samples);
        samples.resize(had + static_cast<std::size_t>(std::max(came, 0)));
        return came >= 0;
    };
    while (samples.size() < most && !stop.stop_requested() && av_read_frame(opened, packet.get()) >= 0) {
        const bool its = packet->stream_index == index && avcodec_send_packet(decoder.get(), packet.get()) >= 0;
        av_packet_unref(packet.get());
        while (its && avcodec_receive_frame(decoder.get(), frame.get()) >= 0)
            if (!take()) return {};
    }
    if (stop.stop_requested()) return {};
    samples.resize(std::min(samples.size(), most));
    return {from, PrintOf(samples)};
}

std::optional<Common> CommonSound(std::span<const std::uint32_t> one, std::span<const std::uint32_t> other, double least, double most) {
    constexpr int kAlike = 9;   // of 32 signs that differ; two sounds that have nothing in common differ in 16
    const auto gap = static_cast<std::ptrdiff_t>(2.0 / kPrintSeconds);   // a run goes on over what a voice covers
    const auto first = static_cast<std::ptrdiff_t>(one.size()), second = static_cast<std::ptrdiff_t>(other.size());
    const auto alike = [&](std::ptrdiff_t i, std::ptrdiff_t lag) {
        const std::uint32_t a = one[static_cast<std::size_t>(i)], b = other[static_cast<std::size_t>(i - lag)];
        return a != 0 && b != 0 && std::popcount(a ^ b) <= kAlike;
    };
    std::ptrdiff_t best = 0, from = 0, lagged = 0;
    // Each place of one over the other, and the runs of moments that are alike.
    for (std::ptrdiff_t lag = 1 - second; lag < first; ++lag) {
        std::ptrdiff_t began = -1, last = -1, count = 0;
        const auto end = [&] {
            const std::ptrdiff_t length = last - began + 1;
            // Most of it is alike: moments that only happen to be are few.
            if (began >= 0 && count * 2 >= length && length > best && static_cast<double>(length) * kPrintSeconds <= most) best = length, from = began, lagged = lag;
            began = -1, count = 0;
        };
        for (std::ptrdiff_t i = std::max<std::ptrdiff_t>(lag, 0); i < std::min(first, second + lag); ++i) {
            if (!alike(i, lag)) continue;
            if (began >= 0 && i - last > gap) end();
            if (began < 0) began = i;
            last = i, ++count;
        }
        end();
    }
    // A moment alike by chance within the gap is no edge: the run begins and ends with a second a third of which is alike.
    const auto moments = static_cast<std::ptrdiff_t>(1.0 / kPrintSeconds);
    const auto dense = [&](std::ptrdiff_t at) {
        std::ptrdiff_t count = 0;
        for (std::ptrdiff_t i = at; i < at + moments; ++i) count += alike(i, lagged) ? 1 : 0;
        return count * 3 > moments;
    };
    while (best > moments && !(alike(from, lagged) && dense(from))) ++from, --best;
    while (best > moments && !(alike(from + best - 1, lagged) && dense(from + best - moments))) --best;
    if (static_cast<double>(best) * kPrintSeconds < least) return std::nullopt;
    // A moment's window reaches past its step.
    return Common{static_cast<double>(from) * kPrintSeconds, static_cast<double>(from + best - 1) * kPrintSeconds + static_cast<double>(kPrintWindow) / kPrintRate * 0.5,
                  static_cast<double>(from - lagged) * kPrintSeconds};
}

} // namespace Lumen
