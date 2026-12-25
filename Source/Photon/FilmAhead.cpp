#include "Photon/FilmAhead.h"

extern "C" {
#include <libavcodec/packet.h>
#include <libavformat/avformat.h>
}

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <utility>

namespace Lumen::Photon {

namespace {

constexpr std::chrono::milliseconds kAgain {20};   // an interruption that came as a seek began was lost: it is asked for again

// The picture that is read, else the sound.
int LeadOf(const AVFormatContext* format) {
    int lead = -1;
    for (unsigned i = 0; i < format->nb_streams; ++i) {
        const AVStream* stream = format->streams[i];
        if (stream->discard >= AVDISCARD_ALL || (stream->disposition & AV_DISPOSITION_ATTACHED_PIC) != 0) continue;
        if (stream->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) return static_cast<int>(i);
        if (stream->codecpar->codec_type == AVMEDIA_TYPE_AUDIO && lead < 0) lead = static_cast<int>(i);
    }
    return lead;
}

} // namespace

FilmAhead::FilmAhead(std::unique_ptr<RemoteFilm> film, AheadLimits limits) : film_(std::move(film)), limits_(limits) {
    thread_ = std::thread([this] { Run(); });
}

FilmAhead::~FilmAhead() {
    {
        std::unique_lock<std::mutex> lock(mutex_);
        stop_ = true;
        changed_.notify_all();
        do film_->Interrupt();
        while (!changed_.wait_for(lock, kAgain, [&] { return gone_; }));
    }
    thread_.join();
    Drop();
}

void FilmAhead::Go(std::optional<double> seconds) {
    const std::lock_guard<std::mutex> lock(mutex_);
    lead_ = LeadOf(film_->Format());
    seek_ = seconds, going_ = true, resting_ = false;
    changed_.notify_all();
}

void FilmAhead::Halt() {
    std::unique_lock<std::mutex> lock(mutex_);
    going_ = false;
    changed_.notify_all();
    if (!resting_) {
        do film_->Interrupt();
        while (!changed_.wait_for(lock, kAgain, [&] { return resting_; }));
    }
    Drop();
    over_.reset(), seek_.reset(), taken_.reset(), last_.reset();
}

void FilmAhead::Drop() {
    for (Packet& each : packets_) av_packet_free(&each.packet);
    packets_.clear(), bytes_ = 0;
}

double FilmAhead::Seconds() const {
    if (!last_) return 0.0;
    const auto first = std::ranges::find_if(packets_, [](const Packet& each) { return each.time.has_value(); });
    return first != packets_.end() ? std::max(0.0, *last_ - *first->time) : 0.0;
}

bool FilmAhead::Full() const {
    if (bytes_ >= limits_.bytes) return true;
    return taken_ && last_ ? *last_ - *taken_ >= limits_.seconds : Seconds() >= limits_.seconds;
}

FilmAhead::Got FilmAhead::Take(AVPacket* packet, Failure* failure) {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (packets_.empty()) {
        if (!over_) return Got::Nothing;
        *failure = *over_;
        return *over_ ? Got::Failed : Got::End;
    }
    Packet first = packets_.front();
    packets_.pop_front();
    bytes_ -= static_cast<std::size_t>(first.packet->size);
    if (first.time) taken_ = first.time;
    av_packet_move_ref(packet, first.packet);
    av_packet_free(&first.packet);
    changed_.notify_all();
    return Got::Packet;
}

FilmAhead::Waiting FilmAhead::Has() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return {packets_.size(), Seconds(), over_.has_value() || Full()};
}

void FilmAhead::Run() {
    AVPacket* packet = av_packet_alloc();
    std::unique_lock<std::mutex> lock(mutex_);
    while (!stop_) {
        if (!going_ || over_ || Full()) {
            if (!going_ && !std::exchange(resting_, true)) changed_.notify_all();
            changed_.wait(lock);
            continue;
        }
        const std::optional<double> seek = std::exchange(seek_, std::nullopt);
        lock.unlock();
        Failure failure;
        RemoteFilm::Got got = RemoteFilm::Got::Packet;
        if (seek) failure = film_->Seek(*seek);
        else got = film_->Read(packet, &failure);
        // Looked at here, where the list of streams does not move.
        std::optional<double> time;
        bool wanted = false;
        if (!seek && got == RemoteFilm::Got::Packet) {
            const AVStream* stream = film_->Format()->streams[packet->stream_index];
            wanted = stream->discard < AVDISCARD_ALL;   // what was read of a stream before it was left out still comes
            const std::int64_t at = packet->dts != AV_NOPTS_VALUE ? packet->dts : packet->pts;
            if (packet->stream_index == lead_ && at != AV_NOPTS_VALUE) time = static_cast<double>(at) * av_q2d(stream->time_base);
        }
        lock.lock();
        if (seek) {
            if (failure && failure.fault != Fault::Cancelled) over_ = failure;
            continue;
        }
        if (got == RemoteFilm::Got::End) over_ = Failure {};
        if (got == RemoteFilm::Got::Failed) over_ = failure;
        if (got != RemoteFilm::Got::Packet) {
            // Interrupted without a word from here: the opening was given up. There is no more to read.
            if (got == RemoteFilm::Got::Interrupted && going_ && !stop_) over_ = failure;
            continue;
        }
        if (!wanted || !going_) {
            av_packet_unref(packet);
            continue;
        }
        Packet kept {av_packet_alloc(), time};
        av_packet_move_ref(kept.packet, packet);
        bytes_ += static_cast<std::size_t>(kept.packet->size);
        if (time) last_ = std::max(last_.value_or(*time), *time);
        packets_.push_back(kept);
    }
    av_packet_free(&packet);
    gone_ = resting_ = true;
    changed_.notify_all();
}

} // namespace Lumen::Photon
