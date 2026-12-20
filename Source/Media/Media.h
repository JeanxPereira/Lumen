#pragma once

// A film being played: its file read and decoded on a thread of its own (FFmpeg), its sound sent out, its pictures handed over by
// the sound's clock.

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Player {

// One decoded picture, 8 bits a sample, chroma at half the size each way: the luma's rows packed (width x height bytes), then the
// Cb plane and the Cr plane (each chromaWidth x chromaHeight), or one plane of Cb Cr pairs.
struct VideoFrame {
    int width = 0, height = 0;
    int chromaWidth = 0, chromaHeight = 0;
    bool interleaved = false;
    int matrix = 1;            // 0 BT.601, 1 BT.709, 2 BT.2020 non-constant luminance
    bool fullRange = false;
    double seconds = 0.0;      // when it shows, in the file's time
    std::vector<std::byte> planes;
};

class Media {
public:
    // Null and *error when the file cannot be opened or has neither picture nor sound that FFmpeg decodes.
    static std::unique_ptr<Media> Open(const std::filesystem::path& file, std::string* error);
    virtual ~Media() = default;

    virtual bool HasVideo() const = 0;
    // The picture's size as it is shown, its pixels' shape in it (a rotation the file asks for is not applied). Zero without a picture.
    virtual int DisplayWidth() const = 0;
    virtual int DisplayHeight() const = 0;
    // The file's length in seconds; 0 when it does not say.
    virtual double Duration() const = 0;

    virtual void SetPaused(bool paused) = 0;
    virtual bool Paused() const = 0;
    // Everything was read, shown and heard.
    virtual bool Ended() const = 0;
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

} // namespace Player
