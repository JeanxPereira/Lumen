#pragma once

// A film being played: its file read and decoded on a thread of its own (FFmpeg), its sound sent out, its pictures handed over by
// the sound's clock.

#include "Media/Place.h"
#include "Media/Subtitles.h"
#include "Video/ToneMap.h"

#include <cstddef>
#include <functional>
#include <filesystem>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

namespace Lumen {

// The device the window draws with, for the decoder to work on: its pictures then stay on the graphics card. Empty where that is not
// written; the decoder then uses a device of its own and each picture is fetched to memory.
struct CardDevice {
    void* d3d11 = nullptr;   // ID3D11Device*, Windows
};

// A picture that stayed on the graphics card: the decoder's texture (ID3D11Texture2D*, an array of NV12 or P010 pictures) and this
// picture's place in it. The decoder shares the device's video context: lock and unlock go around every use of it.
struct CardPicture {
    void* texture = nullptr;
    int index = 0;
    int left = 0, top = 0;   // where in it the picture begins, in a file that crops there
    std::function<void()> lock, unlock;
    std::shared_ptr<void> keep;   // the decoder's hold on the picture
};

// One decoded picture, chroma at half the size each way: the luma's rows packed (width x height samples), then the Cb plane and the Cr
// plane (each chromaWidth x chromaHeight), or one plane of Cb Cr pairs. A sample is a byte, or ten bits in two (`wide`).
struct VideoFrame {
    int width = 0, height = 0;
    int chromaWidth = 0, chromaHeight = 0;
    bool interleaved = false;
    bool wide = false;
    int matrix = 1;            // 0 BT.601, 1 BT.709, 2 BT.2020 non-constant luminance
    bool fullRange = false;
    PictureLight light;
    double seconds = 0.0;      // when it shows, in the file's time
    std::vector<std::byte> planes;
    // Set when the picture stayed on the card; `planes` is empty then.
    std::shared_ptr<const CardPicture> card;
};

// One of a file's sound tracks as the file names it: its title and its language's code, each empty when the file does not say.
struct SoundTrack {
    std::string title, language;
};

// One of a file's chapters: its title (empty when the file does not say) and where it starts, in seconds from the file's start.
struct Chapter {
    std::string title;
    double start = 0.0;
};

// Subtitles that are not the file's: what is told of them, and how they are read once they are chosen, on a thread of its own; none when they
// cannot be.
struct AddedSubtitles {
    SubtitleTrack track;
    std::function<std::optional<SubtitleCues>(std::stop_token)> read;
};

class Media {
public:
    // Null and *error when the film cannot be opened or has neither picture nor sound that FFmpeg decodes. An address may take long: `stop`
    // gives up its opening, and does nothing to a film that is open once it is another opening's.
    static std::unique_ptr<Media> Open(const Place& place, std::stop_token stop, std::string* error);
    virtual ~Media() = default;

    // Starts the decoding, the picture's on `device` when it can be. Once, before the first Frame.
    virtual void Begin(const CardDevice& device) = 0;

    virtual bool HasVideo() const = 0;
    // Whether the film has sound that is heard.
    virtual bool HasSound() const = 0;
    // The sound's loudness, 0 to 1 (the samples are multiplied by it), and whether it is muted, which leaves the loudness as it is.
    virtual void SetVolume(double volume) = 0;
    virtual double Volume() const = 0;
    virtual void SetMuted(bool muted) = 0;
    virtual bool Muted() const = 0;
    // The file's sound tracks that can be decoded, the one heard, and another chosen: the playing goes on from where it is.
    virtual std::vector<SoundTrack> SoundTracks() const = 0;
    virtual std::size_t HeardSoundTrack() const = 0;
    virtual void SetSoundTrack(std::size_t index) = 0;
    // The film's subtitle tracks: the files beside it first, then the file's own, then the ones added. The one shown (none: off), and another chosen.
    virtual std::vector<SubtitleTrack> SubtitleTracks() const = 0;
    virtual std::optional<std::size_t> ShownSubtitles() const = 0;
    virtual void SetSubtitles(std::optional<std::size_t> index) = 0;
    // More tracks, after those there are, whose places stay. Any thread.
    virtual void AddSubtitles(std::vector<AddedSubtitles> more) = 0;
    // Another number when a track was added, or read: what is shown may be another though the film is paused.
    virtual std::size_t SubtitlesRevision() const = 0;
    // The track "On" brings back: the last one shown, else the one the file marks as its default, else the file's first, else the added one whose
    // language is the likeliest. None without tracks.
    virtual std::optional<std::size_t> SubtitlesToShow() const = 0;
    // What the shown track says where the playing is, the earliest first.
    virtual std::vector<std::shared_ptr<const Subtitle>> Subtitles() const = 0;
    // The file's chapters, in their order; none for a file without them.
    virtual std::vector<Chapter> Chapters() const = 0;
    // The file's title tag; empty without one.
    virtual std::string Title() const = 0;
    // The picture's size as it is shown, its pixels' shape in it (a rotation the file asks for is not applied). Zero without a picture, and
    // until the first one when only it says its size.
    virtual int DisplayWidth() const = 0;
    virtual int DisplayHeight() const = 0;
    // The file's length in seconds; 0 when it does not say.
    virtual double Duration() const = 0;

    virtual void SetPaused(bool paused) = 0;
    virtual bool Paused() const = 0;
    // The playing goes on from `seconds` after the file's start (held inside the file's length): the picture there shows at once, paused
    // or not.
    virtual void Seek(double seconds) = 0;
    // Everything was read, shown and heard.
    // The playing's speed, 1 the film's own: the pictures follow it and the sound keeps its pitch. From 0.5 up.
    virtual void SetRate(double rate) = 0;
    virtual double Rate() const = 0;
    virtual bool Ended() const = 0;
    // For how many seconds the playing has stood still for the network to bring more; 0 when it does not.
    virtual double Waiting() const = 0;
    // Why the network brings no more, for the person; empty when it does. The film is then paused where it was, and playing it or a seek
    // tries again.
    virtual std::string Lost() const = 0;
    // Where the playing is, in seconds from the file's start.
    virtual double Position() const = 0;
    // The picture for now: the latest whose time has come. Null before the first one is decoded.
    virtual std::shared_ptr<const VideoFrame> Frame() = 0;
    // How long until a picture other than the one Frame gave last is due: 0 when one is due now, none when no picture waits (the
    // decoding has not reached it, the film is paused, or it is over).
    virtual std::optional<double> UntilNextPicture() const = 0;
    // Why the sound has no way out; empty when it has one, or the file has no sound.
    virtual const std::string& AudioFailure() const = 0;
};

} // namespace Lumen
