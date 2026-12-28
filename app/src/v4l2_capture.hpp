// Camera capture with raw V4L2: ioctl() + mmap'ed buffers (D-022, D-035, D-036).
// No OpenCV here: this class only moves the camera's bytes into our program.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// One frame as the driver delivered it. The bytes live in a buffer shared with the kernel:
// they are valid only until the next grabNewest() call (that call hands the buffer back).
struct Frame {
    const std::uint8_t* data = nullptr;  // e.g. YUYV: 2 bytes per pixel
    std::size_t size = 0;                // bytes actually filled by the driver
    int width = 0;
    int height = 0;
    int bytes_per_line = 0;
    std::uint32_t sequence = 0;          // the driver's frame counter (gaps = frames not seen)
    std::int64_t timestamp_ns = 0;       // when the frame was captured (see the two flags)
    bool timestamp_monotonic = false;    // true: timestamp is CLOCK_MONOTONIC (needed for FR-11)
    bool timestamp_at_start = false;     // true: start of the frame; false: end of the frame
    bool corrupted = false;              // the driver flagged a transfer error in this frame
};

class V4L2Capture {
public:
    // Opens the device, sets the format and frame rate, maps the buffers and starts
    // streaming. Throws std::runtime_error if any step fails or the driver can't give
    // exactly the requested size and pixel format.
    V4L2Capture(const std::string& device, int width, int height, std::uint32_t pixel_format,
                int fps, int buffer_count = 4);
    ~V4L2Capture();  // stops streaming, unmaps the buffers, closes the device

    V4L2Capture(const V4L2Capture&) = delete;             // one owner per device
    V4L2Capture& operator=(const V4L2Capture&) = delete;  // (same reason as PwmChannel)

    // Waits up to timeout_ms for a frame. If several frames are ready, keeps only the
    // newest and hands the older ones straight back to the driver (counted in
    // discardedCount()). Returns false on timeout. Throws on a device error.
    bool grabNewest(Frame& frame, int timeout_ms);

    int fps() const { return fps_; }                         // frame rate the driver accepted
    int bufferCount() const { return static_cast<int>(buffers_.size()); }
    std::uint64_t discardedCount() const { return discarded_; }

private:
    struct MappedBuffer {
        void* start = nullptr;
        std::size_t length = 0;
    };

    void openAndCheckDevice(const std::string& device);
    void setFormat(int width, int height, std::uint32_t pixel_format);
    void setFrameRate(int fps);
    void mapBuffers(int buffer_count);
    void queueBuffer(int index);
    void cleanup();  // used by the destructor and when the constructor fails halfway

    int fd_ = -1;
    std::vector<MappedBuffer> buffers_;
    int held_index_ = -1;  // buffer the caller is using now (-1 = none)
    bool streaming_ = false;
    int width_ = 0;
    int height_ = 0;
    int bytes_per_line_ = 0;
    int fps_ = 0;
    std::uint64_t discarded_ = 0;
};
