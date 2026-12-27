#include "v4l2_capture.hpp"

#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <fcntl.h>        // open
#include <linux/videodev2.h>
#include <poll.h>         // poll
#include <sys/ioctl.h>    // ioctl
#include <sys/mman.h>     // mmap, munmap
#include <unistd.h>       // close

namespace {

std::runtime_error v4l2Error(const std::string& what)
{
    return std::runtime_error("camera: " + what + ": " + std::strerror(errno));
}

// ioctl() can be interrupted by a signal (EINTR) before it did anything: then just retry.
int xioctl(int fd, unsigned long request, void* arg)
{
    int result;
    do {
        result = ::ioctl(fd, request, arg);
    } while (result == -1 && errno == EINTR);
    return result;
}

}  // namespace

V4L2Capture::V4L2Capture(const std::string& device, int width, int height,
                         std::uint32_t pixel_format, int fps, int buffer_count)
{
    // If a step throws, the destructor won't run (the object never finished being
    // built), so undo the steps that did succeed here, then pass the error on.
    try {
        openAndCheckDevice(device);
        setFormat(width, height, pixel_format);
        setFrameRate(fps);
        mapBuffers(buffer_count);
        for (int i = 0; i < bufferCount(); ++i) {
            queueBuffer(i);  // give every empty buffer to the driver
        }
        v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        if (xioctl(fd_, VIDIOC_STREAMON, &type) < 0) {
            throw v4l2Error("VIDIOC_STREAMON");
        }
        streaming_ = true;
    } catch (...) {
        cleanup();
        throw;
    }
}

V4L2Capture::~V4L2Capture()
{
    cleanup();
}

void V4L2Capture::cleanup()
{
    if (streaming_) {
        v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        xioctl(fd_, VIDIOC_STREAMOFF, &type);  // also takes back every queued buffer
        streaming_ = false;
    }
    for (MappedBuffer& buffer : buffers_) {
        if (buffer.start != nullptr) {
            ::munmap(buffer.start, buffer.length);
        }
    }
    buffers_.clear();
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

void V4L2Capture::openAndCheckDevice(const std::string& device)
{
    // O_NONBLOCK: VIDIOC_DQBUF returns EAGAIN instead of sleeping when no frame is ready.
    // We wait with poll() instead, which has a timeout (D-036).
    fd_ = ::open(device.c_str(), O_RDWR | O_NONBLOCK);
    if (fd_ < 0) {
        throw v4l2Error("open " + device);
    }

    v4l2_capability caps{};
    if (xioctl(fd_, VIDIOC_QUERYCAP, &caps) < 0) {
        throw v4l2Error(device + " is not a V4L2 device (VIDIOC_QUERYCAP)");
    }
    // device_caps describes this /dev node (a UVC camera also has a metadata node).
    const std::uint32_t node_caps =
        (caps.capabilities & V4L2_CAP_DEVICE_CAPS) ? caps.device_caps : caps.capabilities;
    if (!(node_caps & V4L2_CAP_VIDEO_CAPTURE) || !(node_caps & V4L2_CAP_STREAMING)) {
        errno = ENODEV;
        throw v4l2Error(device + " can't capture video with streaming buffers");
    }
}

void V4L2Capture::setFormat(int width, int height, std::uint32_t pixel_format)
{
    v4l2_format format{};
    format.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    format.fmt.pix.width = static_cast<std::uint32_t>(width);
    format.fmt.pix.height = static_cast<std::uint32_t>(height);
    format.fmt.pix.pixelformat = pixel_format;
    format.fmt.pix.field = V4L2_FIELD_ANY;
    if (xioctl(fd_, VIDIOC_S_FMT, &format) < 0) {
        throw v4l2Error("VIDIOC_S_FMT");
    }
    // The driver may silently pick the closest format it supports. We need exactly
    // what we asked for (FR-01: 640x480), so anything else is an error.
    if (format.fmt.pix.width != static_cast<std::uint32_t>(width) ||
        format.fmt.pix.height != static_cast<std::uint32_t>(height) ||
        format.fmt.pix.pixelformat != pixel_format) {
        throw std::runtime_error("camera: the driver didn't accept the requested format, it offered " +
                                 std::to_string(format.fmt.pix.width) + "x" +
                                 std::to_string(format.fmt.pix.height));
    }
    width_ = width;
    height_ = height;
    bytes_per_line_ = static_cast<int>(format.fmt.pix.bytesperline);
}

void V4L2Capture::setFrameRate(int fps)
{
    // V4L2 sets the frame *interval* as a fraction: 1/30 s per frame = 30 fps.
    v4l2_streamparm parm{};
    parm.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    parm.parm.capture.timeperframe.numerator = 1;
    parm.parm.capture.timeperframe.denominator = static_cast<std::uint32_t>(fps);
    if (xioctl(fd_, VIDIOC_S_PARM, &parm) < 0) {
        throw v4l2Error("VIDIOC_S_PARM");
    }
    const v4l2_fract accepted = parm.parm.capture.timeperframe;  // what the driver chose
    fps_ = (accepted.numerator > 0) ? static_cast<int>(accepted.denominator / accepted.numerator)
                                    : fps;
}

void V4L2Capture::mapBuffers(int buffer_count)
{
    // Ask the driver to allocate the buffers in kernel memory (MMAP mode).
    v4l2_requestbuffers request{};
    request.count = static_cast<std::uint32_t>(buffer_count);
    request.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    request.memory = V4L2_MEMORY_MMAP;
    if (xioctl(fd_, VIDIOC_REQBUFS, &request) < 0) {
        throw v4l2Error("VIDIOC_REQBUFS");
    }
    if (request.count < 2) {  // the driver may give fewer than asked; 1 can't stream
        errno = ENOMEM;
        throw v4l2Error("only " + std::to_string(request.count) + " buffer(s) available");
    }

    // Map each buffer into our address space: the same memory the driver writes into,
    // so a frame reaches us without being copied.
    buffers_.resize(request.count);
    for (std::uint32_t i = 0; i < request.count; ++i) {
        v4l2_buffer info{};
        info.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        info.memory = V4L2_MEMORY_MMAP;
        info.index = i;
        if (xioctl(fd_, VIDIOC_QUERYBUF, &info) < 0) {
            throw v4l2Error("VIDIOC_QUERYBUF");
        }
        void* start = ::mmap(nullptr, info.length, PROT_READ | PROT_WRITE, MAP_SHARED, fd_,
                             info.m.offset);
        if (start == MAP_FAILED) {
            throw v4l2Error("mmap");
        }
        buffers_[i].start = start;
        buffers_[i].length = info.length;
    }
}

void V4L2Capture::queueBuffer(int index)
{
    v4l2_buffer buffer{};
    buffer.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    buffer.memory = V4L2_MEMORY_MMAP;
    buffer.index = static_cast<std::uint32_t>(index);
    if (xioctl(fd_, VIDIOC_QBUF, &buffer) < 0) {
        throw v4l2Error("VIDIOC_QBUF");
    }
}

bool V4L2Capture::grabNewest(Frame& frame, int timeout_ms)
{
    // The previous frame's buffer goes back to the driver, so it can be filled again.
    if (held_index_ >= 0) {
        queueBuffer(held_index_);
        held_index_ = -1;
    }

    // Sleep until a frame is ready, or the timeout passes (no CPU used while waiting).
    pollfd waiter{};
    waiter.fd = fd_;
    waiter.events = POLLIN;
    const int ready = ::poll(&waiter, 1, timeout_ms);
    if (ready < 0) {
        if (errno == EINTR) {
            return false;  // a signal (e.g. shutdown) woke us: treated like a timeout
        }
        throw v4l2Error("poll");
    }
    if (ready == 0) {
        return false;  // timeout: no frame within timeout_ms
    }

    // Take every frame that's ready; keep the newest, give the older ones straight back.
    v4l2_buffer newest{};
    bool have_frame = false;
    while (true) {
        v4l2_buffer buffer{};
        buffer.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buffer.memory = V4L2_MEMORY_MMAP;
        if (xioctl(fd_, VIDIOC_DQBUF, &buffer) < 0) {
            if (errno == EAGAIN) {
                break;  // no more ready frames
            }
            throw v4l2Error("VIDIOC_DQBUF");
        }
        if (have_frame) {
            queueBuffer(static_cast<int>(newest.index));  // an older frame: drop it
            ++discarded_;
        }
        newest = buffer;
        have_frame = true;
    }
    if (!have_frame) {
        return false;  // poll() said ready, but the frame was gone (rare); try again later
    }

    held_index_ = static_cast<int>(newest.index);
    frame.data = static_cast<const std::uint8_t*>(buffers_[newest.index].start);
    frame.size = newest.bytesused;
    frame.width = width_;
    frame.height = height_;
    frame.bytes_per_line = bytes_per_line_;
    frame.sequence = newest.sequence;
    frame.timestamp_ns = static_cast<std::int64_t>(newest.timestamp.tv_sec) * 1'000'000'000 +
                         static_cast<std::int64_t>(newest.timestamp.tv_usec) * 1'000;
    frame.timestamp_monotonic =
        (newest.flags & V4L2_BUF_FLAG_TIMESTAMP_MASK) == V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC;
    frame.timestamp_at_start =
        (newest.flags & V4L2_BUF_FLAG_TSTAMP_SRC_MASK) == V4L2_BUF_FLAG_TSTAMP_SRC_SOE;
    frame.corrupted = (newest.flags & V4L2_BUF_FLAG_ERROR) != 0;
    return true;
}
