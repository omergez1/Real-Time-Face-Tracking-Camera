// Face detection with YuNet, OpenCV's cv::FaceDetectorYN (D-001, D-038).
#pragma once

#include "face.hpp"

#include <opencv2/core.hpp>
#include <opencv2/objdetect.hpp>

#include <string>
#include <vector>

class FaceDetector {
public:
    // Loads the ONNX model. input_width x input_height is the size YuNet works at
    // (e.g. 640x480 or 320x240); frames of another size are scaled to it first.
    // Throws (cv::Exception, a std::exception) if the model can't be loaded.
    FaceDetector(const std::string& model_path, int input_width, int input_height,
                 float score_threshold = 0.8f);  // D-039

    // bgr: a full camera frame (8-bit BGR, e.g. 640x480).
    // Returns every face scoring at least the threshold, in that frame's pixel coordinates.
    std::vector<Face> detect(const cv::Mat& bgr);

private:
    cv::Ptr<cv::FaceDetectorYN> yunet_;  // cv::Ptr: OpenCV's shared smart pointer
    cv::Size input_size_;
    cv::Mat resized_;                    // reused every frame, so no new allocation per frame
    cv::Mat results_;                    // YuNet's output table, one row per face
};
