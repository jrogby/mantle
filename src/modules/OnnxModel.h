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
#include "../Property.h"

namespace mantle {

class Module;

class OnnxModel {
 public:
  OnnxModel();
  ~OnnxModel();

  // Load a model. Returns false (and fills error()) on failure.
  // dims: values for named free input dimensions (e.g. {"height", 256}); CoreML
  // needs fixed sizes, so free dims not listed are pinned to 1
  bool load(const std::string &path, const std::string &backend, const std::map<std::string, int64_t> &dims = {});
  void release();
  bool empty() const;

  // Run with (input name, blob) pairs; returns the first output as a
  // float32 N-d Mat (own copy). Throws std::exception on failure.
  cv::Mat run(const std::vector<std::pair<std::string, cv::Mat> > &inputs);

  // Run and return every output by name (float32 N-d Mats, own copies).
  std::map<std::string, cv::Mat> runAll(const std::vector<std::pair<std::string, cv::Mat> > &inputs);

  // Run a batch [N, ...] through the first input. Models with a fixed batch of 1
  // (as exported, or pinned for CoreML) run once per item; the outputs are joined
  // along dim 0 again.
  std::map<std::string, cv::Mat> runBatch(const cv::Mat &blob);
  bool fixedBatch() const;  // first input's batch dimension is 1

  // the model's inputs as its file declares them (ONNX Runtime only; empty
  // with OpenCV dnn): name and shape, -1 for a free dimension
  struct Input {
    std::string name;
    std::vector<int64_t> shape;
  };
  const std::vector<Input> &inputs() const { return this->in_info; }
  // square spatial size of the first 4-d image input (NCHW or NHWC), 0 if not fixed
  int imageSize() const;
  // one line for the GUI: inputs, engine, load time
  std::string describe() const;

  const std::string &error() const { return this->err; }
  const std::string &engine() const { return this->engine_name; }  // what actually runs the model

  // Module helpers, shared by the ONNX modules:
  // the 'backend' property (choices + help, reload(userdata) on change, if given)
  // and the read-only 'model_info' line
  static void addProperties(Module *m, const std::string &default_backend, PropertyCallback reload, void *userdata,
                            const std::string &info_help = "Loaded model: its inputs, inference engine and load time",
                            const std::string &backend_help = backendHelp());
  // load() with the module's 'backend' (or this one); success: 'model_info' =
  // describe(); failure: the module's error "Unable to load <file> (<hint>): ..."
  bool loadFor(Module *m, const std::string &path, const std::string &hint = "", const std::map<std::string, int64_t> &dims = {},
               const std::string &backend = "");

  static const char *backendChoices();  // for Property::setChoices
  static const char *backendHelp();     // description of the choices, for the GUI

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
  std::vector<Input> in_info;
  double load_sec = 0;
};

}  // namespace mantle
