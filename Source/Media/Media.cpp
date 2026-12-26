#include "Media/Media.h"

#include "Media/Audio.h"
#include "Media/Card.h"
#include "Media/FrameLight.h"
#include "Media/SubtitleStream.h"
#include "Photon/FilmAhead.h"
#include "Photon/FindStreams.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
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
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace Lumen {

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
// Pictures that stay on the card come from the decoder's own pool: so many more than it needs are asked of it, and never more wait.
constexpr int kCardPictures = 16;
constexpr std::size_t kCardPicturesMost = 12;
// The cues of a track of pictures that stay in memory, about the playing's place.
constexpr std::size_t kSubtitlePictures = 24;
// What has to have come of a film from the network before it plays, at its start and after it stood still.
constexpr double kBeforePlaying = 2.0;

class Film final : public Media {
public:
    Film() { link_->film = this; }
    ~Film() override {
        {
            const std::lock_guard<std::mutex> lock(link_->mutex);
            link_->film = nullptr, link_->stop.request_stop();
        }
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
        DropTempo();
        if (video_ != nullptr) avcodec_free_context(&video_);
        if (sound_ != nullptr) avcodec_free_context(&sound_);
        if (ahead_) std::thread([ahead = std::move(ahead_)] {}).detach();   // it may wait for the network a moment more
        else if (file_ != nullptr) avformat_close_input(&file_);
        if (card_ != nullptr) av_buffer_unref(&card_);
    }

    bool Start(const Place& place, std::stop_token stop, std::string* error) {
        if (place.Remote()) {
            Photon::Failure failure;
            std::unique_ptr<Photon::RemoteFilm> film = Photon::RemoteFilm::Open(place.address, std::move(stop), &failure);
            if (!film) return Fail(error, Photon::InWords(failure));
            const std::string file = film->Name();
            const std::u8string called = std::filesystem::path(std::u8string(file.begin(), file.end())).stem().u8string();
            title_.assign(called.begin(), called.end());
            ahead_ = std::make_unique<Photon::FilmAhead>(std::move(film));
            file_ = ahead_->Format();
        } else {
            const std::u8string name = place.file.u8string();
            int code = avformat_open_input(&file_, reinterpret_cast<const char*>(name.c_str()), nullptr, nullptr);
            if (code < 0) return Fail(error, Failure("the file did not open", code));
            code = avformat_find_stream_info(file_, nullptr);
            if (code < 0) return Fail(error, Failure("the file's streams were not found", code));
        }
        for (unsigned i = 0; i < file_->nb_streams; ++i) bases_.push_back(av_q2d(file_->streams[i]->time_base));
        if (const AVDictionaryEntry* entry = av_dict_get(file_->metadata, "title", nullptr, 0); entry != nullptr) title_ = entry->value;
        if (ahead_ && !place.name.empty()) title_ = place.name;
        // The picture's decoder is opened at Begin, when the window's device is known.
        const AVCodec* pictures = nullptr;
        videoIndex_ = av_find_best_stream(file_, AVMEDIA_TYPE_VIDEO, -1, -1, &pictures, 0);
        if (pictures == nullptr) videoIndex_ = -1;
        // Every quality of a playlist is a program with streams of its own: the sound is the picture's, and the others are not fetched.
        const AVProgram* const program = ahead_ && videoIndex_ >= 0 ? av_find_program_from_stream(file_, nullptr, videoIndex_) : nullptr;
        const auto other = [&](unsigned stream) {
            return program != nullptr && std::find(program->stream_index, program->stream_index + program->nb_stream_indexes, stream) == program->stream_index + program->nb_stream_indexes;
        };
        for (unsigned i = 0; ahead_ && i < file_->nb_streams; ++i)
            if (const AVMediaType kind = file_->streams[i]->codecpar->codec_type; static_cast<int>(i) != videoIndex_ && (kind != AVMEDIA_TYPE_AUDIO || other(i))) file_->streams[i]->discard = AVDISCARD_ALL;
        soundIndex_ = OpenStream(AVMEDIA_TYPE_AUDIO, &sound_, {}, -1, ahead_ ? videoIndex_ : -1);
        // The sound tracks a decoder exists for, in the file's order; the others' packets are not read.
        for (unsigned i = 0; i < file_->nb_streams; ++i) {
            const AVStream* stream = file_->streams[i];
            if (stream->codecpar->codec_type != AVMEDIA_TYPE_AUDIO || other(i) || avcodec_find_decoder(stream->codecpar->codec_id) == nullptr) continue;
            if (static_cast<int>(i) == soundIndex_) heard_ = asked_ = tracks_.size();
            else file_->streams[i]->discard = AVDISCARD_ALL;
            const auto tag = [&](const char* key) {
                const AVDictionaryEntry* entry = av_dict_get(stream->metadata, key, nullptr, 0);
                return std::string(entry != nullptr ? entry->value : "");
            };
            tracks_.push_back({static_cast<int>(i), {tag("title"), tag("language")}});
        }
        if (videoIndex_ < 0 && soundIndex_ < 0) return Fail(error, ahead_ ? "What the server sent has neither a picture nor a sound that Lumen plays." : "Media: the file has neither a picture nor a sound that can be decoded");
        // The subtitles: the files beside the film, read whole, then the file's own streams, read as they pass.
        for (SubtitleFile& beside : ahead_ ? std::vector<SubtitleFile>() : SubtitleFilesOf(place.file)) {
            SubtitleCues cues = ReadSubtitleFile(beside.path, beside.track.language);
            if (cues.Count() > 0) captions_.push_back({-1, std::move(beside.track), nullptr, std::move(cues)});
        }
        for (unsigned i = 0; i < file_->nb_streams; ++i) {
            AVStream* stream = file_->streams[i];
            if (stream->codecpar->codec_type != AVMEDIA_TYPE_SUBTITLE || other(i)) continue;
            stream->discard = AVDISCARD_ALL;
            const AVCodecParameters* const picture = videoIndex_ >= 0 ? file_->streams[videoIndex_]->codecpar : nullptr;
            std::unique_ptr<SubtitleDecoder> decoder = SubtitleDecoder::Open(stream, picture != nullptr ? picture->width : 0, picture != nullptr ? picture->height : 0);
            if (decoder == nullptr) continue;
            // Texts are small: every track of them is read, and another one chosen shows at once.
            if (!decoder->Pictures()) stream->discard = AVDISCARD_DEFAULT;
            const auto tag = [&](const char* key) {
                const AVDictionaryEntry* entry = av_dict_get(stream->metadata, key, nullptr, 0);
                return std::string(entry != nullptr ? entry->value : "");
            };
            if ((stream->disposition & AV_DISPOSITION_DEFAULT) != 0 && !lastCaptions_) lastCaptions_ = captions_.size();
            captions_.push_back({static_cast<int>(i), {tag("title"), tag("language"), (stream->disposition & AV_DISPOSITION_FORCED) != 0, false}, std::move(decoder), {}});
        }
        shownCaptions_ = FirstSubtitles(SubtitleTracks(), heard_ < tracks_.size() ? tracks_[heard_].named.language : "");
        if (shownCaptions_) lastCaptions_ = shownCaptions_, ReadCaptions();
        if (videoIndex_ >= 0) {
            AVStream* stream = file_->streams[videoIndex_];
            const AVRational shape = av_guess_sample_aspect_ratio(file_, stream, nullptr);
            displayWidth_ = stream->codecpar->width, displayHeight_ = stream->codecpar->height;
            if (shape.num > 0 && shape.den > 0) displayWidth_ = static_cast<int>(std::lround(displayWidth_ * av_q2d(shape)));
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
        return true;
    }

    void Begin(const CardDevice& device) override {
        if (thread_.joinable()) return;
        if (videoIndex_ >= 0 && OpenStream(AVMEDIA_TYPE_VIDEO, &video_, device) < 0) {
            file_->streams[videoIndex_]->discard = AVDISCARD_ALL;
            videoIndex_ = -1;
        }
        if (ahead_) {
            const std::lock_guard<std::mutex> lock(mutex_);
            // A seek asked for before the start has it all to itself.
            if (!seek_) ahead_->Go(std::nullopt);
            waiting_ = Now();
        }
        thread_ = std::thread([this] { Read(); });
    }

    bool HasVideo() const override { return videoIndex_ >= 0; }
    bool HasSound() const override { return soundIndex_ >= 0; }
    void SetVolume(double volume) override { volume_ = static_cast<float>(std::clamp(volume, 0.0, 1.0)); }
    double Volume() const override { return volume_; }
    void SetMuted(bool muted) override { muted_ = muted; }
    bool Muted() const override { return muted_; }
    int DisplayWidth() const override { return displayWidth_; }
    int DisplayHeight() const override { return displayHeight_; }
    double Duration() const override { return duration_; }
    const std::string& AudioFailure() const override { return audioFailure_; }

    void SetPaused(bool paused) override {
        std::lock_guard<std::mutex> lock(mutex_);
        Clock();
        if (!paused) Again();
        paused_ = paused;
        if (audio_) audio_->SetPaused(paused);
    }
    bool Paused() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return paused_;
    }
    void Seek(double seconds) override {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const double most = duration_ > 0.0 ? duration_ : seconds;
            if (Again()) paused_ = false;
            seek_ = start_ + std::clamp(seconds, 0.0, std::max(0.0, most));
            if (audio_) audio_->SetPaused(paused_);
        }
        room_.notify_all();
    }
    std::vector<Chapter> Chapters() const override {
        std::vector<Chapter> chapters;
        for (unsigned i = 0; i < file_->nb_chapters; ++i) {
            const AVChapter* chapter = file_->chapters[i];
            const AVDictionaryEntry* title = av_dict_get(chapter->metadata, "title", nullptr, 0);
            chapters.push_back({title != nullptr ? title->value : "", std::max(static_cast<double>(chapter->start) * av_q2d(chapter->time_base) - start_, 0.0)});
        }
        return chapters;
    }
    std::string Title() const override { return title_; }
    double Waiting() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return waiting_ ? std::max(Now() - *waiting_, 1e-3) : 0.0;
    }
    std::string Lost() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return lost_;
    }
    std::vector<SoundTrack> SoundTracks() const override {
        std::vector<SoundTrack> tracks;
        if (soundIndex_ >= 0)
            for (const Track& track : tracks_) tracks.push_back(track.named);
        return tracks;
    }
    std::size_t HeardSoundTrack() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return asked_;
    }
    void SetSoundTrack(std::size_t index) override {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (soundIndex_ < 0 || index >= tracks_.size() || index == asked_) return;
            asked_ = index;
            if (seek_) return;   // a seek on its way takes the track with it
            seek_ = Where();
        }
        room_.notify_all();
    }
    std::vector<SubtitleTrack> SubtitleTracks() const override {
        std::vector<SubtitleTrack> tracks;
        for (const Captions& captions : captions_) tracks.push_back(captions.named);
        std::lock_guard<std::mutex> lock(mutex_);
        for (const Added& added : added_) tracks.push_back(added.given.track);
        return tracks;
    }
    std::optional<std::size_t> ShownSubtitles() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return shownCaptions_;
    }
    std::optional<std::size_t> SubtitlesToShow() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (lastCaptions_ || !captions_.empty()) return lastCaptions_.value_or(0);
        if (added_.empty()) return std::nullopt;
        return static_cast<std::size_t>(std::ranges::min_element(added_, {}, [](const Added& added) { return std::pair(added.given.track.rank, -added.given.track.likeness); }) - added_.begin());
    }
    void AddSubtitles(std::vector<AddedSubtitles> more) override {
        std::lock_guard<std::mutex> lock(mutex_);
        for (AddedSubtitles& one : more) added_.push_back({std::move(one), {}, false, false});
        ++captionsRevision_;
    }
    std::size_t SubtitlesRevision() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return captionsRevision_;
    }
    void SetSubtitles(std::optional<std::size_t> index) override {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if ((index && *index >= captions_.size() + added_.size()) || index == shownCaptions_) return;
            shownCaptions_ = index;
            if (!index) return;
            lastCaptions_ = index;
            if (*index >= captions_.size()) return ReadAdded(*index - captions_.size());
            // A track of pictures is read only while it shows: the film is read again from here to have it.
            if (!captions_[*index].decoder || !captions_[*index].decoder->Pictures()) return;
            if (!thread_.joinable()) return ReadCaptions();
            if (seek_) return;
            seek_ = Where();
        }
        room_.notify_all();
    }
    std::vector<std::shared_ptr<const Subtitle>> Subtitles() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!shownCaptions_) return {};
        const SubtitleCues& cues = *shownCaptions_ < captions_.size() ? captions_[*shownCaptions_].cues : added_[*shownCaptions_ - captions_.size()].cues;
        return cues.At(const_cast<Film*>(this)->Clock() - start_);
    }
    void SetRate(double rate) override {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            rateAsked_ = std::max(rate, 0.5);
            if (!thread_.joinable()) rate_ = rateAsked_;   // before the start: the first sound is already at it
            if (seek_ || !thread_.joinable()) return;      // a seek on its way takes the speed with it
            seek_ = Where();
        }
        room_.notify_all();
    }
    double Rate() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return rateAsked_;
    }
    bool Ended() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return done_ && pictures_.empty() && Sound() == 0;
    }
    double Position() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return std::max(0.0, const_cast<Film*>(this)->Where() - start_);
    }

    std::shared_ptr<const VideoFrame> Frame() override {
        std::lock_guard<std::mutex> lock(mutex_);
        DropPassed();
        if (!pictures_.empty() && (pictures_.front()->seconds <= Clock() || !shown_ || fresh_)) {
            shown_ = pictures_.front();
            pictures_.pop_front();
            fresh_ = false;
        }
        room_.notify_all();
        return shown_;
    }

    std::optional<double> UntilNextPicture() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (pictures_.empty()) return std::nullopt;
        if (!shown_ || fresh_) return 0.0;
        if (paused_ || waiting_) return std::nullopt;
        return std::max(0.0, pictures_.front()->seconds - const_cast<Film*>(this)->Clock()) / rate_;
    }

private:
    static bool Fail(std::string* error, std::string what) {
        if (error != nullptr) *error = std::move(what);
        return false;
    }

    // The best stream of a kind with its decoder open; -1 when there is none.
    int OpenStream(AVMediaType kind, AVCodecContext** context, const CardDevice& device, int wanted = -1, int beside = -1) {
        const AVCodec* codec = nullptr;
        const int index = av_find_best_stream(file_, kind, wanted, beside, &codec, 0);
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
        if (kind == AVMEDIA_TYPE_VIDEO) UseCard(codec, made, device);
        if (avcodec_open2(made, codec, nullptr) < 0) {
            avcodec_free_context(&made);
            return -1;
        }
        *context = made;
        return index;
    }

    // The graphics card decodes when it has this codec (Direct3D 11 on Windows, VA-API elsewhere); the decoder falls back to the CPU
    // by itself for a stream the card refuses.
    void UseCard(const AVCodec* codec, AVCodecContext* context, const CardDevice& device) {
#ifdef _WIN32
        constexpr AVHWDeviceType kind = AV_HWDEVICE_TYPE_D3D11VA;
#else
        constexpr AVHWDeviceType kind = AV_HWDEVICE_TYPE_VAAPI;
#endif
        for (int i = 0;; ++i) {
            const AVCodecHWConfig* config = avcodec_get_hw_config(codec, i);
            if (config == nullptr) return;
            if ((config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX) == 0 || config->device_type != kind) continue;
            // On the window's device the pictures stay on the card; on a device of the decoder's own each is fetched to memory.
            card_ = CardContextOn(device);
            shared_ = card_ != nullptr;
            if (!shared_ && av_hwdevice_ctx_create(&card_, kind, nullptr, nullptr, 0) < 0) return;
            if (shared_) context->extra_hw_frames = kCardPictures;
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

    // What was lost is asked for again, from where the film stands. Under the mutex. False when nothing was lost.
    bool Again() {
        if (lost_.empty()) return false;
        if (!seek_) seek_ = Where();
        lost_.clear();
        return true;
    }
    // The decoding thread's, under the mutex: whether the playing stands still for the network, or was lost by it, once what was read is
    // shown and heard.
    void Await() {
        const bool dry = audio_ && soundIndex_ >= 0 ? Sound() == 0 : pictures_.empty() || (pictures_.size() == 1 && pictures_.front()->seconds <= Clock());
        if (!losing_.empty()) {
            if (!dry) return;
            Clock();
            lost_ = std::exchange(losing_, {}), paused_ = true, waiting_.reset();
            if (audio_) audio_->SetPaused(true);
            return;
        }
        const Photon::FilmAhead::Waiting has = ahead_->Has();
        if (waiting_ && (has.all || has.seconds >= kBeforePlaying)) Clock(), waiting_.reset();
        else if (!waiting_ && !done_ && lost_.empty() && !has.all && has.packets == 0 && dry) Clock(), waiting_ = Now();
    }

    // Where the film is, in the file's time, or will be once a seek on its way is done. Under the mutex, as Clock.
    double Where() { return seek_ ? *seek_ : landing_ ? *landing_ : Clock(); }
    double Clock() {
        const double now = Now();
        if (waiting_) return clockAt_ = now, clock_;
        if (audio_) {
            // By the device's play head from the first sound's time; when the sound is over, the steady clock goes on from there.
            const bool over = done_ && Sound() == 0;
            if (!over) {
                if (soundStart_) clock_ = std::max(clock_, *soundStart_ + (audio_->Heard() - heardAtStart_) * rate_);
                clockAt_ = now;
                return clock_;
            }
        } else if (!anchored_) {
            // Without sound the clock starts at the first picture, when there is one.
            if (!pictures_.empty()) clock_ = pictures_.front()->seconds, anchored_ = true;
            clockAt_ = now;
            return clock_;
        }
        if (!paused_) clock_ += (now - clockAt_) * rate_;
        clockAt_ = now;
        return clock_;
    }

    // The pictures whose time has passed, all but the last. A window that is not seen takes none: they would fill the room, and the reading
    // would rest with the sound still to come. Under the mutex.
    void DropPassed() {
        const double clock = Clock();
        while (pictures_.size() >= 2 && pictures_[1]->seconds <= clock) pictures_.pop_front();
    }

    // Whether the reading rests. Under the mutex.
    bool Full() const {
        const double sound = static_cast<double>(Sound()) / Audio::kRate;
        const bool pictures = videoIndex_ < 0 || pictures_.size() >= kPicturesAhead;
        const bool sounds = soundIndex_ < 0 || sound >= kSoundAhead;
        if (shared_ && pictures_.size() >= kCardPicturesMost) return true;
        return (pictures && sounds) || pictures_.size() >= kPicturesMost || sound >= kSoundMost;
    }

    // The audio thread's: what waits, up to `frames`.
    std::size_t Pull(float* out, std::size_t frames) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (waiting_) return 0;
        const std::size_t had = std::min(frames, Sound());
        const float gain = muted_ ? 0.0f : volume_.load();
        const float* in = ring_.data() + ringRead_;
        for (std::size_t i = 0; i < had * Audio::kChannels; ++i) out[i] = in[i] * gain;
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
        bool over = false;   // the file's end was read, or the connection lost: the thread waits for a seek
        bool dry = false;    // the network has brought no more: it is looked at again in a moment
        for (;;) {
            std::optional<double> seek;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                room_.wait_for(lock, std::chrono::milliseconds(10), [&] {
                    DropPassed();
                    return stop_ || seek_ || (!over && !dry && !Full());
                });
                if (stop_) break;
                dry = false;
                if (ahead_) Await();
                seek = std::exchange(seek_, std::nullopt);
                if (seek) landing_ = seek;
                if (!seek && (over || Full())) continue;
            }
            if (seek) {
                Jump(*seek);
                over = false;
                continue;
            }
            using Got = Photon::FilmAhead::Got;
            Photon::Failure failure;
            const Got got = ahead_ ? ahead_->Take(packet, &failure) : av_read_frame(file_, packet) < 0 ? Got::End : Got::Packet;
            if (got == Got::Nothing) {
                dry = true;
                continue;
            }
            if (got == Got::Failed) {
                over = true;
                std::lock_guard<std::mutex> lock(mutex_);
                losing_ = Photon::InWords(failure);
                if (losing_.empty()) losing_ = Photon::InWords({Photon::Fault::Network, {}});
                continue;
            }
            if (got == Got::End) {
                if (video_ != nullptr) Decode(video_, nullptr, frame, true);
                if (sound_ != nullptr) Decode(sound_, nullptr, frame, false);
                over = true;
                std::lock_guard<std::mutex> lock(mutex_);
                done_ = true;
                continue;
            }
            if (packet->stream_index == videoIndex_) Decode(video_, packet, frame, true);
            else if (packet->stream_index == soundIndex_) Decode(sound_, packet, frame, false);
            else TakeCaptions(packet);
            av_packet_unref(packet);
        }
        av_frame_free(&frame);
        av_packet_free(&packet);
        std::lock_guard<std::mutex> lock(mutex_);
        done_ = true;
    }

    // The decoding thread's: the file read again from the key picture at or before `to` (the file's time), what waited dropped, the
    // clock set there. Pictures and sound before `to` are decoded and not kept.
    void Jump(double to) {
        // Another sound track was chosen: its decoder takes the place of the one that was heard.
        if (ahead_) ahead_->Halt();
        std::size_t asked;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            asked = asked_;
        }
        if (sound_ != nullptr && asked != heard_ && asked < tracks_.size()) {
            AVCodecContext* made = nullptr;
            if (OpenStream(AVMEDIA_TYPE_AUDIO, &made, {}, tracks_[asked].stream) == tracks_[asked].stream) {
                file_->streams[soundIndex_]->discard = AVDISCARD_ALL;
                file_->streams[tracks_[asked].stream]->discard = AVDISCARD_DEFAULT;
                avcodec_free_context(&sound_);
                sound_ = made, soundIndex_ = tracks_[asked].stream, heard_ = asked;
            } else {
                if (made != nullptr) avcodec_free_context(&made);
                std::lock_guard<std::mutex> lock(mutex_);
                asked_ = heard_;
            }
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ReadCaptions();
        }
        if (ahead_) ahead_->Go(to);
        else av_seek_frame(file_, -1, static_cast<std::int64_t>(to * AV_TIME_BASE), AVSEEK_FLAG_BACKWARD);
        if (video_ != nullptr) avcodec_flush_buffers(video_);
        if (sound_ != nullptr) avcodec_flush_buffers(sound_);
        if (resample_ != nullptr) swr_free(&resample_);
        DropTempo();
        from_ = to;
        lastPicture_ = to;
        std::lock_guard<std::mutex> lock(mutex_);
        for (Captions& captions : captions_)
            if (captions.decoder) captions.decoder->Flush(), captions.cues.DropOpen();
        pictures_.clear();
        ring_.clear(), ringRead_ = 0;
        soundStart_.reset();
        if (audio_) heardAtStart_ = audio_->Heard();
        clock_ = to, clockAt_ = Now();
        landing_.reset();
        anchored_ = true, done_ = false, fresh_ = true;
        rate_ = rateAsked_;
        losing_.clear();
        if (ahead_) waiting_ = Now();
    }

    // Under the mutex: an added track that was chosen, unless it was read or is being.
    void ReadAdded(std::size_t index) {
        Added& added = added_[index];
        if (added.whole || added.reading) return;
        added.reading = true, added.given.track.failed = false;
        std::thread([link = link_, index, read = added.given.read, stop = link_->stop.get_token()] {
            std::optional<SubtitleCues> cues = read(stop);
            const std::lock_guard<std::mutex> lock(link->mutex);
            if (link->film != nullptr) link->film->TakeAdded(index, std::move(cues));
        }).detach();
    }
    // The thread's that read it. One that could not be read is not shown, and may be chosen again.
    void TakeAdded(std::size_t index, std::optional<SubtitleCues> cues) {
        std::lock_guard<std::mutex> lock(mutex_);
        Added& added = added_[index];
        added.reading = false, added.whole = cues.has_value(), added.given.track.failed = !cues;
        if (cues) added.cues = std::move(*cues);
        else if (shownCaptions_ == captions_.size() + index) shownCaptions_.reset();
        if (!cues && lastCaptions_ == captions_.size() + index) lastCaptions_.reset();
        ++captionsRevision_;
    }

    // Which streams of subtitles are read: every one of texts, of pictures the shown one alone. Before the thread or on it, under the mutex.
    void ReadCaptions() {
        for (std::size_t i = 0; i < captions_.size(); ++i)
            if (captions_[i].decoder && captions_[i].decoder->Pictures()) file_->streams[captions_[i].stream]->discard = shownCaptions_ == i ? AVDISCARD_DEFAULT : AVDISCARD_ALL;
    }

    // The decoding thread's: a packet of a stream of subtitles into its track's cues.
    void TakeCaptions(const AVPacket* packet) {
        for (Captions& captions : captions_) {
            if (captions.stream != packet->stream_index) continue;
            std::optional<Subtitle> cue = captions.decoder->Decode(packet, start_);
            if (!cue) return;
            const bool pictures = captions.decoder->Pictures();
            std::lock_guard<std::mutex> lock(mutex_);
            if (pictures) captions.cues.Close(cue->start);
            if (!cue->text.empty() || !cue->pictures.empty()) captions.cues.Add(std::move(*cue));
            if (pictures) captions.cues.Keep(kSubtitlePictures, Clock() - start_);
            return;
        }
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
        return static_cast<double>(frame->best_effort_timestamp) * bases_[static_cast<std::size_t>(stream)];
    }

    // A picture in a layout the kernel does not take (more than 8 bits, 4:2:2, 4:4:4, RGB), made 4:2:0 on the CPU, in `to`: 8 bits a
    // sample, or 10 for a film of high dynamic range.
    const AVFrame* Converted(const AVFrame* frame, bool rgb, bool full, AVPixelFormat to) {
        const AVPixelFormat format = static_cast<AVPixelFormat>(frame->format);
        scale_ = sws_getCachedContext(scale_, frame->width, frame->height, format, frame->width, frame->height, to, SWS_BILINEAR,
                                      nullptr, nullptr, nullptr);
        if (scale_ == nullptr) return nullptr;
        // Y'CbCr stays in its own matrix and range; RGB becomes BT.601 in the narrow range.
        const int* table = sws_getCoefficients(SWS_CS_DEFAULT);
        const int range = rgb ? 0 : (full ? 1 : 0);
        sws_setColorspaceDetails(scale_, table, rgb ? 1 : range, table, range, 0, 1 << 16, 1 << 16);
        if (scratch_ == nullptr || scratch_->width != frame->width || scratch_->height != frame->height || scratch_->format != to) {
            if (scratch_ != nullptr) av_frame_free(&scratch_);
            scratch_ = av_frame_alloc();
            scratch_->format = to, scratch_->width = frame->width, scratch_->height = frame->height;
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
        if (shared_ && decoded->format == cardFormat_) {
            TakeCardPicture(decoded);
            return;
        }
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
        light_ = LightOf(frame, light_);
        const bool wide = light_.High();
        const bool pairs = format == AV_PIX_FMT_NV12 && !wide;
        const AVFrame* source = frame;
        const bool taken = wide ? format == AV_PIX_FMT_YUV420P10LE : format == AV_PIX_FMT_YUV420P || format == AV_PIX_FMT_YUVJ420P || pairs;
        if (!taken) source = Converted(frame, rgb, full, wide ? AV_PIX_FMT_YUV420P10LE : AV_PIX_FMT_YUV420P);
        if (source == nullptr) return;

        auto picture = std::make_shared<VideoFrame>();
        const int w = frame->width, h = frame->height, cw = (w + 1) / 2, ch = (h + 1) / 2;
        picture->width = w, picture->height = h, picture->chromaWidth = cw, picture->chromaHeight = ch;
        picture->interleaved = pairs;
        picture->wide = wide;
        picture->light = light_;
        picture->fullRange = full && !rgb;
        picture->matrix = rgb ? 0 : MatrixOf(frame);
        const std::size_t luma = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
        const std::size_t chroma = static_cast<std::size_t>(cw) * static_cast<std::size_t>(ch);
        const int bytes = wide ? 2 : 1;
        picture->planes.resize(((luma + 2 * chroma) * static_cast<std::size_t>(bytes) + 3) / 4 * 4);
        std::byte* out = picture->planes.data();
        const auto rows = [&out](const std::uint8_t* from, int stride, int bytes, int count) {
            for (int row = 0; row < count; ++row, out += bytes) std::memcpy(out, from + static_cast<std::ptrdiff_t>(row) * stride, static_cast<std::size_t>(bytes));
        };
        rows(source->data[0], source->linesize[0], w * bytes, h);
        if (pairs) {
            rows(source->data[1], source->linesize[1], 2 * cw, ch);
        } else {
            rows(source->data[1], source->linesize[1], cw * bytes, ch);
            rows(source->data[2], source->linesize[2], cw * bytes, ch);
        }
        Queue(frame, std::move(picture));
    }

    // 0 BT.601, 1 BT.709, 2 BT.2020; a file that does not say: high definition is BT.709.
    static int MatrixOf(const AVFrame* frame) {
        if (frame->colorspace == AVCOL_SPC_BT709) return 1;
        if (frame->colorspace == AVCOL_SPC_BT470BG || frame->colorspace == AVCOL_SPC_SMPTE170M) return 0;
        if (frame->colorspace == AVCOL_SPC_BT2020_NCL) return 2;
        return (frame->width >= 1280 || frame->height > 576) ? 1 : 0;
    }

    void Queue(const AVFrame* frame, std::shared_ptr<VideoFrame> picture) {
        picture->seconds = lastPicture_ = SecondsOf(frame, videoIndex_, lastPicture_ + pictureStep_);
        if (frame->duration > 0) pictureStep_ = static_cast<double>(frame->duration) * bases_[static_cast<std::size_t>(videoIndex_)];
        if (picture->seconds + pictureStep_ <= from_) return;   // before the place a seek asked for
        if (displayWidth_ <= 0 || displayHeight_ <= 0) displayWidth_ = picture->width, displayHeight_ = picture->height;
        std::lock_guard<std::mutex> lock(mutex_);
        pictures_.push_back(std::move(picture));
    }

    // A picture left where the card decoded it: the decoder's hold on it goes with the picture.
    void TakeCardPicture(const AVFrame* frame) {
        AVFrame* held = av_frame_clone(frame);
        if (held == nullptr) return;
        auto card = std::make_shared<CardPicture>();
        card->texture = held->data[0];
        card->index = static_cast<int>(reinterpret_cast<std::intptr_t>(held->data[1]));
        // FFmpeg takes the right and the bottom off a picture on the card, and leaves these to be read.
        card->left = static_cast<int>(frame->crop_left), card->top = static_cast<int>(frame->crop_top);
        AVBufferRef* device = av_buffer_ref(card_);
        const std::shared_ptr<AVBufferRef> shared(device, [](AVBufferRef* r) { av_buffer_unref(&r); });
        card->lock = [shared] { CardLock(shared.get(), true); };
        card->unlock = [shared] { CardLock(shared.get(), false); };
        card->keep = std::shared_ptr<void>(held, [](void* f) {
            AVFrame* frame = static_cast<AVFrame*>(f);
            av_frame_free(&frame);
        });
        auto picture = std::make_shared<VideoFrame>();
        picture->width = frame->width - card->left, picture->height = frame->height - card->top;
        picture->chromaWidth = (picture->width + 1) / 2, picture->chromaHeight = (picture->height + 1) / 2;
        picture->matrix = MatrixOf(frame);
        picture->fullRange = frame->color_range == AVCOL_RANGE_JPEG;
        picture->light = light_ = LightOf(frame, light_);
        picture->card = std::move(card);
        Queue(frame, std::move(picture));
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
        const double at = SecondsOf(frame, soundIndex_, start_);
        if (at + static_cast<double>(frame->nb_samples) / std::max(frame->sample_rate, 1) <= from_) return;   // before the place a seek asked for
        double rate = 1.0;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!soundStart_) soundStart_ = at;
            rate = rate_;
        }
        const float* samples = mixed_.data();
        std::size_t count = static_cast<std::size_t>(made) * Audio::kChannels;
        if (rate != 1.0) {
            if (!Tempo(rate, made)) return;
            samples = paced_.data(), count = paced_.size();
        }
        std::lock_guard<std::mutex> lock(mutex_);
        ring_.insert(ring_.end(), samples, samples + count);
    }

    // The sound in mixed_ (`made` stereo samples) at another speed and its own pitch, into paced_: FFmpeg's atempo filter, which
    // answers with what it has ready (less or more than it was given). False when the filter cannot be made.
    bool Tempo(double rate, int made) {
        if (tempo_ == nullptr) {
            tempo_ = avfilter_graph_alloc();
            char source[128], speed[48];
            std::snprintf(source, sizeof source, "sample_rate=%d:sample_fmt=flt:channel_layout=stereo:time_base=1/%d", Audio::kRate, Audio::kRate);
            std::snprintf(speed, sizeof speed, "tempo=%d.%04d", static_cast<int>(rate), static_cast<int>(std::lround((rate - std::floor(rate)) * 10000.0)));
            AVFilterContext* pace = nullptr;
            AVFilterContext* shape = nullptr;
            const bool made_ = tempo_ != nullptr &&
                               avfilter_graph_create_filter(&tempoIn_, avfilter_get_by_name("abuffer"), "in", source, nullptr, tempo_) >= 0 &&
                               avfilter_graph_create_filter(&pace, avfilter_get_by_name("atempo"), "pace", speed, nullptr, tempo_) >= 0 &&
                               avfilter_graph_create_filter(&shape, avfilter_get_by_name("aformat"), "shape",
                                                            "sample_fmts=flt:sample_rates=48000:channel_layouts=stereo", nullptr, tempo_) >= 0 &&
                               avfilter_graph_create_filter(&tempoOut_, avfilter_get_by_name("abuffersink"), "out", nullptr, nullptr, tempo_) >= 0 &&
                               avfilter_link(tempoIn_, 0, pace, 0) >= 0 && avfilter_link(pace, 0, shape, 0) >= 0 &&
                               avfilter_link(shape, 0, tempoOut_, 0) >= 0 && avfilter_graph_config(tempo_, nullptr) >= 0;
            if (!made_) {
                DropTempo();
                return false;
            }
            tempoAt_ = 0;
        }
        AVFrame* in = av_frame_alloc();
        const AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
        in->format = AV_SAMPLE_FMT_FLT, in->sample_rate = Audio::kRate, in->nb_samples = made, in->pts = tempoAt_;
        av_channel_layout_copy(&in->ch_layout, &stereo);
        paced_.clear();
        if (av_frame_get_buffer(in, 0) >= 0) {
            std::memcpy(in->data[0], mixed_.data(), static_cast<std::size_t>(made) * Audio::kChannels * sizeof(float));
            tempoAt_ += made;
            if (av_buffersrc_add_frame(tempoIn_, in) >= 0) {
                AVFrame* out = av_frame_alloc();
                while (av_buffersink_get_frame(tempoOut_, out) >= 0) {
                    const float* data = reinterpret_cast<const float*>(out->data[0]);
                    paced_.insert(paced_.end(), data, data + static_cast<std::ptrdiff_t>(out->nb_samples) * Audio::kChannels);
                    av_frame_unref(out);
                }
                av_frame_free(&out);
            }
        }
        av_frame_free(&in);
        return true;
    }
    void DropTempo() {
        if (tempo_ != nullptr) avfilter_graph_free(&tempo_);
        tempoIn_ = tempoOut_ = nullptr;
    }

    AVFormatContext* file_ = nullptr;             // a film from the network's is ahead_'s, whose thread moves its list of streams
    std::unique_ptr<Photon::FilmAhead> ahead_;    // null for a file
    std::vector<double> bases_;                   // each stream's unit of time in seconds
    std::string title_;
    AVCodecContext* video_ = nullptr;
    AVCodecContext* sound_ = nullptr;
    SwsContext* scale_ = nullptr;
    SwrContext* resample_ = nullptr;
    AVFilterGraph* tempo_ = nullptr;        // the decoding thread's: the sound's speed
    AVFilterContext* tempoIn_ = nullptr;
    AVFilterContext* tempoOut_ = nullptr;
    std::int64_t tempoAt_ = 0;
    std::vector<float> paced_;
    PictureLight light_;   // the last picture's; the decoding thread's
    AVFrame* scratch_ = nullptr;
    AVFrame* fetched_ = nullptr;
    AVBufferRef* card_ = nullptr;
    AVPixelFormat cardFormat_ = AV_PIX_FMT_NONE;
    bool shared_ = false;   // the card's device is the window's: pictures stay on it
    int videoIndex_ = -1, soundIndex_ = -1;
    struct Track {
        int stream = -1;
        SoundTrack named;
    };
    std::vector<Track> tracks_;
    // A track of subtitles: its stream with the decoder, or a file beside the film (-1, its cues whole). The cues are under the mutex,
    // the decoders the decoding thread's.
    struct Captions {
        int stream = -1;
        SubtitleTrack named;
        std::unique_ptr<SubtitleDecoder> decoder;
        SubtitleCues cues;
    };
    std::vector<Captions> captions_;   // all there from the opening
    // The tracks that came later, whose places follow theirs; under the mutex.
    struct Added {
        AddedSubtitles given;
        SubtitleCues cues;
        bool whole = false, reading = false;
    };
    std::vector<Added> added_;
    std::size_t captionsRevision_ = 0;   // under the mutex
    // What the threads that read them have of the film; they may outlive it.
    struct Link {
        std::mutex mutex;
        Film* film = nullptr;
        std::stop_source stop;
    };
    const std::shared_ptr<Link> link_ = std::make_shared<Link>();
    std::optional<std::size_t> shownCaptions_, lastCaptions_;   // under the mutex
    std::size_t heard_ = 0;    // the decoding thread's: the track whose decoder is open
    std::size_t asked_ = 0;    // under the mutex
    std::atomic<int> displayWidth_{0}, displayHeight_{0};   // the first picture says it when the film does not
    double start_ = 0.0, duration_ = 0.0;
    double lastPicture_ = 0.0, pictureStep_ = 0.0;   // the decoding thread's
    double from_ = -1e300;                           // the decoding thread's: what a seek asked for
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
    std::optional<double> waiting_;   // since when the playing stands still for the network
    std::string losing_, lost_;       // why no more comes: what was read still plays, or it was all played
    double clock_ = 0.0, clockAt_ = 0.0;
    std::optional<double> seek_;      // asked for, not begun
    std::optional<double> landing_;   // begun, the clock not there yet
    std::atomic<float> volume_{1.0f};
    std::atomic<bool> muted_{false};
    double rate_ = 1.0, rateAsked_ = 1.0;   // the speed of what is decoded now, and the one asked for (taken at the next jump)
    double heardAtStart_ = 0.0;   // the output's count when the sound now playing began
    bool anchored_ = false, paused_ = false, done_ = false, stop_ = false;
    bool fresh_ = false;          // a seek's first picture shows whatever the clock says
};

} // namespace

std::unique_ptr<Media> Media::Open(const Place& place, std::stop_token stop, std::string* error) {
    auto film = std::make_unique<Film>();
    if (!film->Start(place, std::move(stop), error)) return nullptr;
    return film;
}

} // namespace Lumen
