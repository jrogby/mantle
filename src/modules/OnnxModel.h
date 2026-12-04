#pragma once

/*
 * OnnxModel: one ONNX network behind one API, run by ONNX Runtime
 * (CoreML or CPU execution provider) when built with HAVE_ONNXRUNTIME, or by
 * OpenCV dnn.
 *
 * Backends (property value):
 *   auto        ONNX Runtime + CoreML if available, else OpenCV dnn CPU
 *   coreml      ONNX Runtime, CoreML EP (Neural Engine + GPU, CPU fallback)
 *   ort_cpu     ONNX Runtime, CPU EP
 *   opencv      OpenCV dnn, CPU
 *   opencl / opencl_fp16 / cuda / cuda_fp16   OpenCV dnn targets
 *
 * Inputs and outputs are N-d cv::Mat blobs (e.g. from cv::dnn::blobFromImage).
 * An input name "" means the model's first input. Inputs are converted to the
 * element type the model declares (float / double) when run by ONNX Runtime.
 */

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <opencv2/core.hpp>

namespace mantle {

class OnnxModel {
 public:
  OnnxModel();
  ~OnnxModel();

  // Load a model. Returns false (and fills error()) on failure.
  bool load(const std::string &path, const std::string &backend);
  void release();
  bool empty() const;

  // Run with (input name, blob) pairs; returns the first output as a
  // float32 N-d Mat (own copy). Throws std::exception on failure.
  cv::Mat run(const std::vector<std::pair<std::string, cv::Mat> > &inputs);

  // Run and return every output by name (float32 N-d Mats, own copies).
  std::map<std::string, cv::Mat> runAll(const std::vector<std::pair<std::string, cv::Mat> > &inputs);

  const std::string &error() const { return this->err; }
  const std::string &engine() const { return this->engine_name; }  // what actually runs the model

  static const char *backendChoices();  // for Property::setChoices

  // Read a stored weight tensor (graph initializer) straight from an ONNX file,
  // e.g. inswapper's 'emap'. index < 0 counts from the end (-1 = last).
  // float32/float16/double tensors, returned as a float32 Mat (2-d for 2-d
  // tensors, else 1 x N). Throws std::exception on failure.
  static cv::Mat readInitializer(const std::string &path, int index = -1);

 private:
  std::map<std::string, cv::Mat> runAll(const std::vector<std::pair<std::string, cv::Mat> > &inputs, bool first_only);
  struct Impl;
  std::unique_ptr<Impl> impl;
  std::string err;
  std::string engine_name;
};

}  // namespace mantle
