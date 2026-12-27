#include "pwm_channel.hpp"

#include <cerrno>
#include <cstdio>      // std::snprintf
#include <cstring>     // std::strerror
#include <filesystem>
#include <stdexcept>
#include <fcntl.h>     // open
#include <unistd.h>    // write, pwrite, close

namespace fs = std::filesystem;

namespace {

// Builds an exception message like "/sys/.../export: Device or resource busy".
std::runtime_error sysfsError(const std::string& path)
{
    return std::runtime_error(path + ": " + std::strerror(errno));
}

// Writes a text value to a sysfs file (open, write, close).
// Only used during setup and shutdown, not in the 20 ms loop.
void writeSysfs(const std::string& path, const std::string& value)
{
    const int fd = ::open(path.c_str(), O_WRONLY);
    if (fd < 0) {
        throw sysfsError(path);
    }
    const ssize_t written = ::write(fd, value.c_str(), value.size());
    const int write_errno = errno;  // close() could overwrite errno
    ::close(fd);
    if (written != static_cast<ssize_t>(value.size())) {
        errno = write_errno;
        throw sysfsError(path);
    }
}

}  // namespace

std::string findPwmChip(const std::string& sysfs_root, const std::string& chip_match)
{
    // Each /sys/class/pwm/pwmchipN is a symlink into the device tree, e.g.
    // .../1000120000.pcie/1f00098000.pwm/pwm/pwmchip0. The link target tells us
    // which hardware the chip is, while the number N may change between boots/kernels.
    for (const fs::directory_entry& entry : fs::directory_iterator(sysfs_root)) {
        const std::string name = entry.path().filename().string();
        if (name.rfind("pwmchip", 0) != 0) {
            continue;  // not a pwmchipN entry
        }
        const std::string device_path = fs::canonical(entry.path()).string();
        if (device_path.find(chip_match) != std::string::npos) {
            return entry.path().string();
        }
    }
    throw std::runtime_error("no PWM chip matching '" + chip_match + "' in " + sysfs_root);
}

PwmChannel::PwmChannel(int channel, const std::string& sysfs_root, const std::string& chip_match)
{
    const std::string chip_dir = findPwmChip(sysfs_root, chip_match);
    channel_dir_ = chip_dir + "/pwm" + std::to_string(channel);

    // After a crash the channel may still be exported; writing "export" again
    // would fail with EBUSY, so only export it if its folder doesn't exist yet.
    if (!fs::exists(channel_dir_)) {
        writeSysfs(chip_dir + "/export", std::to_string(channel));
    }

    // Order matters: the kernel rejects a duty cycle longer than the period,
    // so set the period first. Duty 0 = no pulses = servo stays limp until
    // the first setPulseUs().
    writeSysfs(channel_dir_ + "/duty_cycle", "0");
    writeSysfs(channel_dir_ + "/period", std::to_string(kPeriodNs));

    // Keep duty_cycle open: the Control thread updates it every 20 ms.
    const std::string duty_path = channel_dir_ + "/duty_cycle";
    duty_fd_ = ::open(duty_path.c_str(), O_WRONLY);
    if (duty_fd_ < 0) {
        throw sysfsError(duty_path);
    }

    try {
        writeSysfs(channel_dir_ + "/enable", "1");
    } catch (...) {
        // The destructor doesn't run if the constructor throws, so clean up here.
        ::close(duty_fd_);
        throw;
    }
}

PwmChannel::~PwmChannel()
{
    // Destructors must not throw, so errors are ignored here: there is nothing
    // better to do while shutting down.
    try {
        writeSysfs(channel_dir_ + "/enable", "0");
    } catch (...) {
    }
    ::close(duty_fd_);
}

bool PwmChannel::setPulseUs(int pulse_us)
{
    const long pulse_ns = static_cast<long>(pulse_us) * 1000;  // D-027: us -> ns here only
    if (pulse_ns < 0 || pulse_ns > kPeriodNs) {
        return false;
    }

    char text[16];
    const int len = std::snprintf(text, sizeof(text), "%ld", pulse_ns);

    // pwrite() writes at offset 0 without moving a file position, so the same
    // open file can be rewritten every tick. No open()/close() in the loop.
    return ::pwrite(duty_fd_, text, len, 0) == len;
}
