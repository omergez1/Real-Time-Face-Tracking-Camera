// Unit tests for PwmChannel against a fake sysfs tree in a temporary folder (D-028, D-029).
#include "pwm_channel.hpp"

#include <gtest/gtest.h>
#include <cstdlib>     // mkdtemp
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

namespace {

std::string readFile(const fs::path& path)
{
    std::ifstream in(path);
    std::string text;
    std::getline(in, text);
    return text;
}

void writeFile(const fs::path& path, const std::string& text)
{
    std::ofstream(path) << text;
}

// Builds a miniature copy of the Pi's /sys/class/pwm:
//   <tmp>/devices/1f00098000.pwm/pwm/pwmchip0/{export, pwm0/{period,duty_cycle,enable}}
//   <tmp>/class/pwm/pwmchip0 -> ../../devices/1f00098000.pwm/pwm/pwmchip0   (symlink)
// Real sysfs creates pwm0/ when "0" is written to export; a plain folder can't,
// so pwm0/ is created up front (= "already exported").
class FakeSysfs : public ::testing::Test {
protected:
    void SetUp() override
    {
        char tmpl[] = "/tmp/fake_sysfs_XXXXXX";
        root_ = mkdtemp(tmpl);
        chip_ = root_ / "devices/1f00098000.pwm/pwm/pwmchip0";
        fs::create_directories(chip_ / "pwm0");
        for (const char* file : {"export", "pwm0/period", "pwm0/duty_cycle", "pwm0/enable"}) {
            writeFile(chip_ / file, "");
        }
        class_dir_ = root_ / "class/pwm";
        fs::create_directories(class_dir_);
        fs::create_directory_symlink(chip_, class_dir_ / "pwmchip0");
    }

    void TearDown() override { fs::remove_all(root_); }

    fs::path root_, chip_, class_dir_;
};

}  // namespace

TEST_F(FakeSysfs, FindsChipByDevicePath)
{
    EXPECT_EQ(findPwmChip(class_dir_, "98000.pwm"), (class_dir_ / "pwmchip0").string());
}

TEST_F(FakeSysfs, ThrowsWhenChipIsMissing)
{
    EXPECT_THROW(findPwmChip(class_dir_, "9c000.pwm"), std::runtime_error);
}

TEST_F(FakeSysfs, ConstructorSetsPeriodAndEnables)
{
    PwmChannel pwm(0, class_dir_);
    EXPECT_EQ(readFile(chip_ / "pwm0/period"), "20000000");
    EXPECT_EQ(readFile(chip_ / "pwm0/enable"), "1");
    EXPECT_EQ(readFile(chip_ / "export"), "");  // already exported: export not touched
}

TEST_F(FakeSysfs, WritesPulseInNanoseconds)
{
    PwmChannel pwm(0, class_dir_);
    EXPECT_TRUE(pwm.setPulseUs(1633));
    EXPECT_EQ(readFile(chip_ / "pwm0/duty_cycle"), "1633000");
}

TEST_F(FakeSysfs, RejectsPulseLongerThanPeriod)
{
    PwmChannel pwm(0, class_dir_);
    ASSERT_TRUE(pwm.setPulseUs(1500));
    EXPECT_FALSE(pwm.setPulseUs(25000));  // 25 ms > 20 ms period
    EXPECT_FALSE(pwm.setPulseUs(-1));
    EXPECT_EQ(readFile(chip_ / "pwm0/duty_cycle"), "1500000");  // unchanged
}

TEST_F(FakeSysfs, DestructorDisablesChannel)
{
    {
        PwmChannel pwm(0, class_dir_);
        EXPECT_EQ(readFile(chip_ / "pwm0/enable"), "1");
    }  // pwm goes out of scope here -> destructor runs
    EXPECT_EQ(readFile(chip_ / "pwm0/enable"), "0");
}

TEST_F(FakeSysfs, ExportsChannelWhenItIsMissing)
{
    // pwm1/ doesn't exist, so the constructor writes "1" to export. In a fake folder
    // nothing creates pwm1/ in response, so setup then fails -> exception.
    EXPECT_THROW(PwmChannel(1, class_dir_), std::runtime_error);
    EXPECT_EQ(readFile(chip_ / "export"), "1");
}
