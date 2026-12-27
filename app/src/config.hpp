// Program settings from /etc/facetracker.conf (D-033).
// Pure text processing, no hardware access, so it can be unit-tested on the PC.
//
// File format: one "key = value" per line, '#' starts a comment, empty lines are ignored.
// A key missing from the file keeps its built-in default (D-032 values).
// Any mistake (unknown key, bad number, duplicate, unsafe value) throws std::runtime_error:
// a typo must never move a servo somewhere dangerous.
#pragma once

#include "servo_mapping.hpp"

#include <istream>
#include <string>

struct Config {
    ServoCalibration pan;
    ServoCalibration tilt;
};

// Pulses outside this range are never allowed at an angle limit (the MG90S's full travel).
constexpr int kMinSafePulseUs = 500;
constexpr int kMaxSafePulseUs = 2500;

// The built-in values (D-032), used for every key the file doesn't set.
Config defaultConfig();

// Reads settings from a text stream (a file, or a string in the tests), starting from
// the defaults. Throws std::runtime_error("line N: ...") on the first mistake, and if
// the final values are unsafe.
Config parseConfig(std::istream& text);

// Reads the config file at 'path'. If the file doesn't exist, returns the defaults and
// sets used_defaults = true (the caller logs a warning). Throws if the file exists but
// can't be read or contains a mistake; the message starts with the path.
Config loadConfig(const std::string& path, bool& used_defaults);

// Throws std::runtime_error if one axis's values are unsafe ('axis' is "pan" or "tilt",
// used in the message).
void validateServo(const ServoCalibration& cal, const std::string& axis);
