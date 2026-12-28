#include "face_detector.hpp"

#include <opencv2/imgproc.hpp>  // cv::resize

namespace {

// Non-maximum suppression: when YuNet finds several overlapping boxes for the same
// face, keep the best one and drop boxes that overlap it by more than 30 %.
constexpr float kNmsThreshold = 0.3f;
constexpr int kTopK = 5000;  // max candidate boxes before NMS (OpenCV's default)

// Columns of YuNet's output table (one row per face). 4..13 are 5 landmarks
// (eyes, nose tip, mouth corners) as x,y pairs; we don't use them.
constexpr int kColX = 0;
constexpr int kColY = 1;
constexpr int kColWidth = 2;
constexpr int kColHeight = 3;
constexpr int kColScore = 14;

}  // namespace

FaceDetector::FaceDetector(const std::string& model_path, int input_width, int input_height,
                           float score_threshold)
    : input_size_(input_width, input_height)
{
    // "" = no separate config file (an ONNX file holds both the network and its weights).
    yunet_ = cv::FaceDetectorYN::create(model_path, "", input_size_, score_threshold,
                                        kNmsThreshold, kTopK);
}

std::vector<Face> FaceDetector::detect(const cv::Mat& bgr)
{
    // YuNet must get exactly its input size. Scale the frame if needed, and remember
    // the factors to turn the boxes back into full-frame pixels.
    const cv::Mat* input = &bgr;
    float scale_x = 1.0f;
    float scale_y = 1.0f;
    if (bgr.size() != input_size_) {
        cv::resize(bgr, resized_, input_size_, 0, 0, cv::INTER_AREA);  // INTER_AREA: best for shrinking
        input = &resized_;
        scale_x = static_cast<float>(bgr.cols) / static_cast<float>(input_size_.width);
        scale_y = static_cast<float>(bgr.rows) / static_cast<float>(input_size_.height);
    }

    yunet_->detect(*input, results_);  // results_: N rows x 15 columns of float (N = faces found)

    // Turn OpenCV's table into our plain Face structs (D-038).
    std::vector<Face> faces;
    faces.reserve(static_cast<std::size_t>(results_.rows));
    for (int row = 0; row < results_.rows; ++row) {
        Face face;
        face.x = results_.at<float>(row, kColX) * scale_x;
        face.y = results_.at<float>(row, kColY) * scale_y;
        face.width = results_.at<float>(row, kColWidth) * scale_x;
        face.height = results_.at<float>(row, kColHeight) * scale_y;
        face.score = results_.at<float>(row, kColScore);
        faces.push_back(face);
    }
    return faces;
}
