#include "Media/Media.h"

#include "Media/Audio.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/hwcontext.h>
#include <libavutil/pixdesc.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>

namespace Player {

namespace {

double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

std::string Failure(const char* what, int code) {
    char text[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(code, text, sizeof text);
    return std::string("Media: ") + what + ": " + text;
}

// How many pictures wait ahead of the clock, and how much sound, before the reading rests.
constexpr std::size_t kPicturesAhead = 6;
constexpr double kSoundAhead = 0.5;
// One stream far ahead of the other in the file: the reading goes on past the amounts above, up to these.
constexpr std::size_t kPicturesMost = 64;
constexpr double kSoundMost = 8.0;

class Film final : public Media {
public:
    ~Film() override {
        audio_.reset();   // its thread asks for sound no more
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stop_ = true;
        }
        room_.notify_all();
        if (thread_.joinable()) thread_.join();
        if (scratch_ != nullptr) av_frame_free(&scratch_);
        if (fetched_ != nullptr) av_frame_free(&fetched_);
        if (scale_ != nullptr) sws_freeContext(scale_);
        if (resample_ != nullptr) swr_free(&resample_);
        if (video_ != nullptr) avcodec_free_context(&video_);
        if (sound_ != nullptr) avcodec_free_context(&sound_);
        if (file_ != nullptr) avformat_close_input(&file_);
        if (card_ != nullptr) av_buffer_unref(&card_);
    }

    bool Start(const std::filesystem::path& path, std::string* error) {
        const std::u8string name = path.u8string();
        int code = avformat_open_input(&file_, reinterpret_cast<const char*>(name.c_str()), nullptr, nullptr);
        if (code < 0) return Fail(error, Failure("the file did not open", code));
        code = avformat_find_stream_info(file_, nullptr);
        if (code < 0) return Fail(error, Failure("the file's streams were not found", code));
        videoIndex_ = OpenStream(AVMEDIA_TYPE_VIDEO, &video_);
        soundIndex_ = OpenStream(AVMEDIA_TYPE_AUDIO, &sound_);
        if (videoIndex_ < 0 && soundIndex_ < 0) return Fail(error, "Media: the file has neither a picture nor a sound that can be decoded");
        if (videoIndex_ >= 0) {
            AVStream* stream = file_->streams[videoIndex_];
            const AVRational shape = av_guess_sample_aspect_ratio(file_, stream, nullptr);
            displayWidth_ = video_->width, displayHeight_ = video_->height;
            if (shape.num > 0 && shape.den > 0) displayWidth_ = static_cast<int>(std::lround(video_->width * av_q2d(shape)));
        }
        if (file_->start_time != AV_NOPTS_VALUE) start_ = static_cast<double>(file_->start_time) / AV_TIME_BASE;
        if (file_->duration != AV_NOPTS_VALUE) duration_ = static_cast<double>(file_->duration) / AV_TIME_BASE;
        clock_ = start_, clockAt_ = Now();
        if (soundIndex_ >= 0) {
            audio_ = Audio::Create([this](float* out, std::size_t frames) { return Pull(out, frames); }, &audioFailure_);
            if (!audio_) {
                // No way out: the sound is not decoded and the film goes by the steady clock.
                file_->streams[soundIndex_]->discard = AVDISCARD_ALL;
                avcodec_free_context(&sound_);
                soundIndex_ = -1;
                if (videoIndex_ < 0) return Fail(error, audioFailure_);
            }
        }
        thread_ = std::thread([this] { Read(); });
        return true;
    }

    bool HasVideo() const override { return videoIndex_ >= 0; }
    int DisplayWidth() const override { return displayWidth_; }
    int DisplayHeight() const override { return displayHeight_; }
    double Duration() const override { return duration_; }
    const std::string& AudioFailure() const override { return audioFailure_; }

    void SetPaused(bool paused) override {
        std::lock_guard<std::mutex> lock(mutex_);
        Clock();
        paused_ = paused;
        if (audio_) audio_->SetPaused(paused);
    }
    bool Paused() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return paused_;
    }
    bool Ended() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return done_ && pictures_.empty() && Sound() == 0;
    }
    double Position() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return std::max(0.0, const_cast<Film*>(this)->Clock() - start_);
    }

    std::shared_ptr<const VideoFrame> Frame() override {
        std::lock_guard<std::mutex> lock(mutex_);
        const double clock = Clock();
        while (pictures_.size() >= 2 && pictures_[1]->seconds <= clock) pictures_.pop_front();
        if (!pictures_.empty() && (pictures_.front()->seconds <= clock || !shown_)) {
            shown_ = pictures_.front();
            pictures_.pop_front();
        }
        room_.notify_all();
        return shown_;
    }

    std::optional<double> UntilNextPicture() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (paused_ || pictures_.empty()) return std::nullopt;
        if (!shown_) return 0.0;
        return std::max(0.0, pictures_.front()->seconds - const_cast<Film*>(this)->Clock());
    }

private:
    static bool Fail(std::string* error, std::string what) {
        if (error != nullptr) *error = std::move(what);
        return false;
    }

    // The best stream of a kind with its decoder open; -1 when there is none.
    int OpenStream(AVMediaType kind, AVCodecContext** context) {
        const AVCodec* codec = nullptr;
        const int index = av_find_best_stream(file_, kind, -1, -1, &codec, 0);
        if (index < 0 || codec == nullptr) return -1;
        AVCodecContext* made = avcodec_alloc_context3(codec);
        if (made == nullptr) return -1;
        AVStream* stream = file_->streams[index];
        if (avcodec_parameters_to_context(made, stream->codecpar) < 0) {
            avcodec_free_context(&made);
            return -1;
        }
        made->pkt_timebase = stream->time_base;
        made->thread_count = 0;   // as many as the machine has
        if (kind == AVMEDIA_TYPE_VIDEO) UseCard(codec, made);
        if (avcodec_open2(made, codec, nullptr) < 0) {
            avcodec_free_context(&made);
            return -1;
        }
        *context = made;
        return index;
    }

    // The graphics card decodes when it has this codec (Direct3D 11 on Windows, VA-API elsewhere); the decoder falls back to the CPU
    // by itself for a stream the card refuses.
    void UseCard(const AVCodec* codec, AVCodecContext* context) {
#ifdef _WIN32
        constexpr AVHWDeviceType kind = AV_HWDEVICE_TYPE_D3D11VA;
#else
        constexpr AVHWDeviceType kind = AV_HWDEVICE_TYPE_VAAPI;
#endif
        for (int i = 0;; ++i) {
            const AVCodecHWConfig* config = avcodec_get_hw_config(codec, i);
            if (config == nullptr) return;
            if ((config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX) == 0 || config->device_type != kind) continue;
            if (av_hwdevice_ctx_create(&card_, kind, nullptr, nullptr, 0) < 0) return;
            cardFormat_ = config->pix_fmt;
            context->hw_device_ctx = av_buffer_ref(card_);
            context->opaque = this;
            context->get_format = [](AVCodecContext* c, const AVPixelFormat* offered) {
                const AVPixelFormat wanted = static_cast<Film*>(c->opaque)->cardFormat_;
                for (const AVPixelFormat* f = offered; *f != AV_PIX_FMT_NONE; ++f)
                    if (*f == wanted) return wanted;
                return avcodec_default_get_format(c, offered);
            };
            return;
        }
    }

    // The frames of sound that wait. Under the mutex.
    std::size_t Sound() const { return (ring_.size() - ringRead_) / Audio::kChannels; }

    // Where the playing is, in the file's time. Under the mutex.
    double Clock() {
        const double now = Now();
        if (audio_) {
            // By the device's play head from the first sound's time; when the sound is over, the steady clock goes on from there.
            const bool over = done_ && Sound() == 0;
            if (!over) {
                if (soundStart_) clock_ = std::max(clock_, *soundStart_ + audio_->Heard());
                clockAt_ = now;
                return clock_;
            }
        } else if (!anchored_) {
            // Without sound the clock starts at the first picture, when there is one.
            if (!pictures_.empty()) clock_ = pictures_.front()->seconds, anchored_ = true;
            clockAt_ = now;
            return clock_;
        }
        if (!paused_) clock_ += now - clockAt_;
        clockAt_ = now;
        return clock_;
    }

    // Whether the reading rests. Under the mutex.
    bool Full() const {
        const double sound = static_cast<double>(Sound()) / Audio::kRate;
        const bool pictures = videoIndex_ < 0 || pictures_.size() >= kPicturesAhead;
        const bool sounds = soundIndex_ < 0 || sound >= kSoundAhead;
        return (pictures && sounds) || pictures_.size() >= kPicturesMost || sound >= kSoundMost;
    }

    // The audio thread's: what waits, up to `frames`.
    std::size_t Pull(float* out, std::size_t frames) {
        std::lock_guard<std::mutex> lock(mutex_);
        const std::size_t had = std::min(frames, Sound());
        std::memcpy(out, ring_.data() + ringRead_, had * Audio::kChannels * sizeof(float));
        ringRead_ += had * Audio::kChannels;
        if (ringRead_ >= (std::size_t {1} << 18)) {
            ring_.erase(ring_.begin(), ring_.begin() + static_cast<std::ptrdiff_t>(ringRead_));
            ringRead_ = 0;
        }
        room_.notify_all();
        return had;
    }

    // The decoding thread: packets read while there is room, each to its decoder.
    void Read() {
        AVPacket* packet = av_packet_alloc();
        AVFrame* frame = av_frame_alloc();
        for (;;) {
            {
                std::unique_lock<std::mutex> lock(mutex_);
                room_.wait_for(lock, std::chrono::milliseconds(10), [this] { return stop_ || !Full(); });
                if (stop_) break;
                if (Full()) continue;
            }
            if (av_read_frame(file_, packet) < 0) {
                if (video_ != nullptr) Decode(video_, nullptr, frame, true);
                if (sound_ != nullptr) Decode(sound_, nullptr, frame, false);
                break;
            }
            if (packet->stream_index == videoIndex_) Decode(video_, packet, frame, true);
            else if (packet->stream_index == soundIndex_) Decode(sound_, packet, frame, false);
            av_packet_unref(packet);
        }
        av_frame_free(&frame);
        av_packet_free(&packet);
        std::lock_guard<std::mutex> lock(mutex_);
        done_ = true;
    }

    void Decode(AVCodecContext* context, const AVPacket* packet, AVFrame* frame, bool picture) {
        if (avcodec_send_packet(context, packet) < 0 && packet != nullptr) return;
        while (avcodec_receive_frame(context, frame) >= 0) {
            if (picture) TakePicture(frame);
            else TakeSound(frame);
            av_frame_unref(frame);
        }
    }

    double SecondsOf(const AVFrame* frame, int stream, double fallback) const {
        if (frame->best_effort_timestamp == AV_NOPTS_VALUE) return fallback;
        return static_cast<double>(frame->best_effort_timestamp) * av_q2d(file_->streams[stream]->time_base);
    }

    // A picture in a layout the kernel does not take (more than 8 bits, 4:2:2, 4:4:4, RGB), made 8-bit 4:2:0 on the CPU.
    const AVFrame* Converted(const AVFrame* frame, bool rgb, bool full) {
        const AVPixelFormat format = static_cast<AVPixelFormat>(frame->format);
        scale_ = sws_getCachedContext(scale_, frame->width, frame->height, format, frame->width, frame->height, AV_PIX_FMT_YUV420P, SWS_BILINEAR,
                                      nullptr, nullptr, nullptr);
        if (scale_ == nullptr) return nullptr;
        // Y'CbCr stays in its own matrix and range; RGB becomes BT.601 in the narrow range.
        const int* table = sws_getCoefficients(SWS_CS_DEFAULT);
        const int range = rgb ? 0 : (full ? 1 : 0);
        sws_setColorspaceDetails(scale_, table, rgb ? 1 : range, table, range, 0, 1 << 16, 1 << 16);
        if (scratch_ == nullptr || scratch_->width != frame->width || scratch_->height != frame->height) {
            if (scratch_ != nullptr) av_frame_free(&scratch_);
            scratch_ = av_frame_alloc();
            scratch_->format = AV_PIX_FMT_YUV420P, scratch_->width = frame->width, scratch_->height = frame->height;
            if (av_frame_get_buffer(scratch_, 32) < 0) {
                av_frame_free(&scratch_);
                return nullptr;
            }
        }
        sws_scale(scale_, frame->data, frame->linesize, 0, frame->height, scratch_->data, scratch_->linesize);
        return scratch_;
    }

    void TakePicture(const AVFrame* decoded) {
        // A picture the card decoded is brought to memory in the card's own layout (NV12 for 8 bits): the planes go back up to the GPU
        // from there, a round trip a shared texture would spare.
        const AVFrame* frame = decoded;
        if (decoded->format == cardFormat_ && cardFormat_ != AV_PIX_FMT_NONE) {
            if (fetched_ == nullptr) fetched_ = av_frame_alloc();
            av_frame_unref(fetched_);
            if (av_hwframe_transfer_data(fetched_, decoded, 0) < 0 || av_frame_copy_props(fetched_, decoded) < 0) return;
            frame = fetched_;
        }
        const AVPixelFormat format = static_cast<AVPixelFormat>(frame->format);
        const AVPixFmtDescriptor* layout = av_pix_fmt_desc_get(format);
        if (layout == nullptr || frame->width <= 0 || frame->height <= 0) return;
        const bool rgb = (layout->flags & AV_PIX_FMT_FLAG_RGB) != 0;
        const bool full = frame->color_range == AVCOL_RANGE_JPEG || format == AV_PIX_FMT_YUVJ420P;
        const bool pairs = format == AV_PIX_FMT_NV12;
        const AVFrame* source = frame;
        if (format != AV_PIX_FMT_YUV420P && format != AV_PIX_FMT_YUVJ420P && !pairs) source = Converted(frame, rgb, full);
        if (source == nullptr) return;

        auto picture = std::make_shared<VideoFrame>();
        const int w = frame->width, h = frame->height, cw = (w + 1) / 2, ch = (h + 1) / 2;
        picture->width = w, picture->height = h, picture->chromaWidth = cw, picture->chromaHeight = ch;
        picture->interleaved = pairs;
        picture->fullRange = full && !rgb;
        if (rgb) picture->matrix = 0;
        else if (frame->colorspace == AVCOL_SPC_BT709) picture->matrix = 1;
        else if (frame->colorspace == AVCOL_SPC_BT470BG || frame->colorspace == AVCOL_SPC_SMPTE170M) picture->matrix = 0;
        else if (frame->colorspace == AVCOL_SPC_BT2020_NCL) picture->matrix = 2;
        else picture->matrix = (w >= 1280 || h > 576) ? 1 : 0;   // a file that does not say: high definition is BT.709
        const std::size_t luma = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
        const std::size_t chroma = static_cast<std::size_t>(cw) * static_cast<std::size_t>(ch);
        picture->planes.resize((luma + 2 * chroma + 3) / 4 * 4);
        std::byte* out = picture->planes.data();
        const auto rows = [&out](const std::uint8_t* from, int stride, int bytes, int count) {
            for (int row = 0; row < count; ++row, out += bytes) std::memcpy(out, from + static_cast<std::ptrdiff_t>(row) * stride, static_cast<std::size_t>(bytes));
        };
        rows(source->data[0], source->linesize[0], w, h);
        if (pairs) {
            rows(source->data[1], source->linesize[1], 2 * cw, ch);
        } else {
            rows(source->data[1], source->linesize[1], cw, ch);
            rows(source->data[2], source->linesize[2], cw, ch);
        }
        picture->seconds = lastPicture_ = SecondsOf(frame, videoIndex_, lastPicture_ + pictureStep_);
        if (frame->duration > 0) pictureStep_ = static_cast<double>(frame->duration) * av_q2d(file_->streams[videoIndex_]->time_base);

        std::lock_guard<std::mutex> lock(mutex_);
        pictures_.push_back(std::move(picture));
    }

    void TakeSound(const AVFrame* frame) {
        if (resample_ == nullptr) {
            const AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
            if (swr_alloc_set_opts2(&resample_, &stereo, AV_SAMPLE_FMT_FLT, Audio::kRate, &frame->ch_layout, static_cast<AVSampleFormat>(frame->format),
                                    frame->sample_rate, 0, nullptr) < 0 ||
                swr_init(resample_) < 0) {
                if (resample_ != nullptr) swr_free(&resample_);
                return;
            }
        }
        const int room = swr_get_out_samples(resample_, frame->nb_samples);
        if (room <= 0) return;
        mixed_.resize(static_cast<std::size_t>(room) * Audio::kChannels);
        std::uint8_t* out = reinterpret_cast<std::uint8_t*>(mixed_.data());
        const int made = swr_convert(resample_, &out, room, const_cast<const std::uint8_t**>(frame->extended_data), frame->nb_samples);
        if (made <= 0) return;
        std::lock_guard<std::mutex> lock(mutex_);
        if (!soundStart_) soundStart_ = SecondsOf(frame, soundIndex_, start_);
        ring_.insert(ring_.end(), mixed_.begin(), mixed_.begin() + static_cast<std::ptrdiff_t>(made) * Audio::kChannels);
    }

    AVFormatContext* file_ = nullptr;
    AVCodecContext* video_ = nullptr;
    AVCodecContext* sound_ = nullptr;
    SwsContext* scale_ = nullptr;
    SwrContext* resample_ = nullptr;
    AVFrame* scratch_ = nullptr;
    AVFrame* fetched_ = nullptr;
    AVBufferRef* card_ = nullptr;
    AVPixelFormat cardFormat_ = AV_PIX_FMT_NONE;
    int videoIndex_ = -1, soundIndex_ = -1;
    int displayWidth_ = 0, displayHeight_ = 0;
    double start_ = 0.0, duration_ = 0.0;
    double lastPicture_ = 0.0, pictureStep_ = 0.0;   // the decoding thread's
    std::vector<float> mixed_;                        // the decoding thread's
    std::unique_ptr<Audio> audio_;
    std::string audioFailure_;
    std::thread thread_;

    mutable std::mutex mutex_;
    std::condition_variable room_;
    std::deque<std::shared_ptr<const VideoFrame>> pictures_;
    std::shared_ptr<const VideoFrame> shown_;
    std::vector<float> ring_;
    std::size_t ringRead_ = 0;
    std::optional<double> soundStart_;
    double clock_ = 0.0, clockAt_ = 0.0;
    bool anchored_ = false, paused_ = false, done_ = false, stop_ = false;
};

} // namespace

std::unique_ptr<Media> Media::Open(const std::filesystem::path& file, std::string* error) {
    auto film = std::make_unique<Film>();
    if (!film->Start(file, error)) return nullptr;
    return film;
}

} // namespace Player
