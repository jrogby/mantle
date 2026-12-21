/*
 * OnnxModel: ONNX Runtime (CoreML / CPU) or OpenCV dnn behind one API.
 * See OnnxModel.h.
 */

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <unordered_map>
#include <opencv2/dnn.hpp>
#include "OnnxModel.h"
#include "../Module.h"
#include <iomanip>
#include <sstream>
#include "../Log.h"
#include "../Utils.h"

#ifdef HAVE_ONNXRUNTIME
#include <onnxruntime_cxx_api.h>
#endif

namespace mantle {

LOG_DECLARE("OnnxModel");

struct OnnxModel::Impl {
  cv::dnn::Net net;  // OpenCV path
#ifdef HAVE_ONNXRUNTIME
  std::unique_ptr<Ort::Session> session;  // ONNX Runtime path
  std::vector<std::string> in_names, out_names;
  std::vector<ONNXTensorElementDataType> in_types;
#endif
};

#ifdef HAVE_ONNXRUNTIME
static Ort::Env &ortEnv() {
  // ERROR: ORT's load-time warnings (initializers listed as graph inputs,
  // partial CoreML coverage) are informational; real failures are logged here
  static Ort::Env env(ORT_LOGGING_LEVEL_ERROR, "mantle");
  return env;
}
#endif

OnnxModel::OnnxModel() {}

OnnxModel::~OnnxModel() {}

const char *OnnxModel::backendHelp() {
  return "Where the model runs; pick it before the model (changing it reloads the model). coreml: CoreML on GPU and Neural "
         "Engine, fastest with several models running. coreml_gpu: GPU only (GFPGAN flickered less here). coreml_ane: Neural "
         "Engine. coreml_fp16: GPU with fp16 math. coreml_nn: older CoreML format, for models the default cannot compile. "
         "ort_cpu: CPU. opencv / opencl / cuda: OpenCV dnn. auto: coreml when available, else opencv. Speed: coreml is the fastest "
         "when several models run (full face chain ~18 fps vs ~10 with coreml_gpu); alone, coreml and coreml_gpu are about "
         "equal; ort_cpu and opencv are many times slower";
}

const char *OnnxModel::backendChoices() {
  return "auto;coreml;coreml_gpu;coreml_ane;coreml_fp16;coreml_nn;ort_cpu;opencv;opencl;opencl_fp16;cuda;cuda_fp16";
}

int OnnxModel::imageSize() const {
  for(const Input &in : this->in_info)
    if(in.shape.size() == 4) {
      const std::vector<int64_t> &s = in.shape;
      if(s[2] > 0 && s[2] == s[3]) return (int)s[2];               // NCHW
      if(s[1] > 0 && s[1] == s[2] && s[3] <= 4) return (int)s[1];  // NHWC
      return 0;
    }
  return 0;
}

std::string OnnxModel::describe() const {
  if(this->engine_name.empty()) return "";
  std::ostringstream o;
  for(size_t i = 0; i < this->in_info.size(); i++) {
    o << (i ? ", " : "") << this->in_info[i].name << " ";
    for(size_t d = 0; d < this->in_info[i].shape.size(); d++) {
      int64_t v = this->in_info[i].shape[d];
      o << (d ? "x" : "");
      if(v < 0)
        o << "?";
      else
        o << v;
    }
    if(this->in_info[i].shape.empty()) o << "scalar";
  }
  if(!this->in_info.empty()) o << " \u00b7 ";
  o << this->engine_name;
  if(this->load_sec >= 1)
    o << " \u00b7 loaded in " << std::fixed << std::setprecision(1) << this->load_sec << " s";
  else if(this->load_sec > 0)
    o << " \u00b7 loaded in " << (int)std::lround(this->load_sec * 1000) << " ms";
  return o.str();
}

void OnnxModel::release() {
  this->impl.reset();
  this->engine_name.clear();
  this->in_info.clear();
  this->load_sec = 0;
}

bool OnnxModel::empty() const {
  if(!this->impl) return true;
#ifdef HAVE_ONNXRUNTIME
  if(this->impl->session) return false;
#endif
  return this->impl->net.empty();
}

bool OnnxModel::load(const std::string &path_in, const std::string &backend_in, const std::map<std::string, int64_t> &dims) {
  const std::string path = Utils::resolvePath(path_in);
  this->release();
  this->err.clear();
  std::error_code fec;
  if(!std::filesystem::is_regular_file(path, fec)) {
    // checked up front: the engines' own messages for this are cryptic
    this->err = "file not found (scripts/download-models.sh fetches the standard models)";
    LOG(MANTLE_ERROR, "unable to load " << path << ": " << this->err);
    return false;
  }
  const int64 t0 = cv::getTickCount();
  std::string ort_err;  // ONNX Runtime's reason, if it failed before the OpenCV fallback
  std::unique_ptr<Impl> im(new Impl());
  std::string backend = backend_in.empty() ? "auto" : backend_in;

#ifdef HAVE_ONNXRUNTIME
  bool use_ort = backend == "auto" || backend.rfind("coreml", 0) == 0 || backend == "ort_cpu";
#else
  if(backend.rfind("coreml", 0) == 0 || backend == "ort_cpu")
    LOG(MANTLE_WARNING, "backend '" << backend << "' needs ONNX Runtime (not built in): using OpenCV dnn");
  bool use_ort = false;
#endif

#ifdef HAVE_ONNXRUNTIME
  if(use_ort) {
    try {
      Ort::SessionOptions so;
      so.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
      std::string eng = "onnxruntime/cpu";
      if(backend != "ort_cpu") {
        // CoreML rejects unbounded dims (e.g. batch "N"): read the symbolic input
        // dims from a plain CPU session and pin them to 1 before CoreML compiles
        // (modules run batches item by item then, see runBatch)
        std::string pinned;
        {
          Ort::SessionOptions plain;
          plain.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_DISABLE_ALL);
          Ort::Session probe(ortEnv(), path.c_str(), plain);
          for(size_t i = 0; i < probe.GetInputCount(); i++) {
            Ort::TypeInfo info = probe.GetInputTypeInfo(i);  // the shape info below is a view into it
            Ort::ConstTensorTypeAndShapeInfo ti = info.GetTensorTypeAndShapeInfo();
            std::vector<int64_t> shape = ti.GetShape();
            std::vector<const char *> sym(shape.size());
            ti.GetSymbolicDimensions(sym.data(), sym.size());
            for(size_t d = 0; d < shape.size(); d++)
              if(shape[d] < 0 && sym[d] && *sym[d] && pinned.find(std::string(sym[d]) + "=") == std::string::npos) {
                std::map<std::string, int64_t>::const_iterator di = dims.find(sym[d]);
                int64_t val = di != dims.end() ? di->second : 1;
                so.AddFreeDimensionOverrideByName(sym[d], val);
                pinned += std::string(sym[d]) + "=" + std::to_string(val) + ";";
              }
          }
        }
        // compiled CoreML models are cached next to the models: later loads are fast.
        // ONNX Runtime keys its cache by the model's path only, so each model file
        // (real path, size, date) and its pinned dims get their own folder: else a
        // replaced file or other pinning silently reuses a stale compiled model
        std::error_code ec;
        std::filesystem::path real = std::filesystem::canonical(path, ec);
        std::string id = (ec ? path : real.string()) + "|" + std::to_string(std::filesystem::file_size(path, ec)) + "|" +
                         std::to_string((long long)std::filesystem::last_write_time(path, ec).time_since_epoch().count()) + "|" + pinned +
                         "|" + backend;
        std::string cache = "data/models/.coreml-cache/" + std::to_string(std::hash<std::string>()(id));
        ec.clear();
        std::filesystem::create_directories(cache, ec);
        // ALL by default: alone a model is as fast on the GPU only, but in a face chain
        // ALL lets CoreML move detector/mask/restore to the Neural Engine and roughly
        // doubles pipeline fps (M3 Max, 1080p swap+mask+GPEN: ~18 vs ~10 fps)
        std::unordered_map<std::string, std::string> opt = {
            {"ModelFormat", backend == "coreml_nn" ? "NeuralNetwork" : "MLProgram"},
            {"MLComputeUnits", backend == "coreml_gpu"   ? "CPUAndGPU"
                               : backend == "coreml_ane" ? "CPUAndNeuralEngine"
                                                         : "ALL"},
        };
        if(backend == "coreml_fp16") opt["AllowLowPrecisionAccumulationOnGPU"] = "1";
        if(!ec) opt["ModelCacheDirectory"] = cache;
        try {
          so.AppendExecutionProvider("CoreML", opt);
          eng = "onnxruntime/" + (backend == "auto" ? std::string("coreml") : backend);
          if(!pinned.empty()) eng += " (fixed " + pinned.substr(0, pinned.size() - 1) + ")";
        } catch(Ort::Exception &e) { LOG(MANTLE_WARNING, "CoreML execution provider unavailable (" << e.what() << "): using CPU"); }
      }
      im->session.reset(new Ort::Session(ortEnv(), path.c_str(), so));
      Ort::AllocatorWithDefaultOptions alloc;
      for(size_t i = 0; i < im->session->GetInputCount(); i++) {
        im->in_names.push_back(im->session->GetInputNameAllocated(i, alloc).get());
        this->in_info.push_back({im->in_names.back(), im->session->GetInputTypeInfo(i).GetTensorTypeAndShapeInfo().GetShape()});
        im->in_types.push_back(im->session->GetInputTypeInfo(i).GetTensorTypeAndShapeInfo().GetElementType());
      }
      for(size_t i = 0; i < im->session->GetOutputCount(); i++)
        im->out_names.push_back(im->session->GetOutputNameAllocated(i, alloc).get());
      this->engine_name = eng;
      this->load_sec = (cv::getTickCount() - t0) / cv::getTickFrequency();
      this->impl = std::move(im);
      LOG(MANTLE_INFO, "loaded " << path << " with " << this->engine_name);
      return true;
    } catch(Ort::Exception &e) {
      im->session.reset();
      if(backend == "ort_cpu") {
        this->err = e.what();
        LOG(MANTLE_ERROR, "unable to load " << path << " with ONNX Runtime: " << e.what());
        return false;
      }
      ort_err = e.what();
      LOG(MANTLE_WARNING, "ONNX Runtime failed on " << path << " (" << e.what() << "): trying OpenCV dnn");
    }
  }
#endif

  // OpenCV dnn
  try {
    im->net = cv::dnn::readNetFromONNX(path);
    std::string eng = "opencv/cpu";
    if(backend == "cuda" || backend == "cuda_fp16") {
      im->net.setPreferableBackend(cv::dnn::DNN_BACKEND_CUDA);
      im->net.setPreferableTarget(backend == "cuda" ? cv::dnn::DNN_TARGET_CUDA : cv::dnn::DNN_TARGET_CUDA_FP16);
      eng = "opencv/" + backend;
    } else if(backend == "opencl") {
      im->net.setPreferableTarget(cv::dnn::DNN_TARGET_OPENCL);
      eng = "opencv/opencl";
    } else if(backend == "opencl_fp16") {
      im->net.setPreferableTarget(cv::dnn::DNN_TARGET_OPENCL_FP16);
      eng = "opencv/opencl_fp16";
    }
    // cpu: defaults (OpenCV 5.x warns on any explicit target with its new graph engine)
    if(im->net.empty()) throw std::runtime_error("empty network");
    this->engine_name = eng;
    this->load_sec = (cv::getTickCount() - t0) / cv::getTickFrequency();
    this->impl = std::move(im);
    LOG(MANTLE_INFO, "loaded " << path << " with " << this->engine_name);
    return true;
  } catch(std::exception &e) {
    // both engines failed: ONNX Runtime's message is the clearer one
    this->err = ort_err.empty() ? e.what() : ort_err;
    LOG(MANTLE_ERROR, "unable to load " << path << ": " << e.what());
  }
  return false;
}

cv::Mat OnnxModel::run(const std::vector<std::pair<std::string, cv::Mat> > &inputs) {
  std::map<std::string, cv::Mat> all = this->runAll(inputs, true);
  return all.begin()->second;
}

std::map<std::string, cv::Mat> OnnxModel::runAll(const std::vector<std::pair<std::string, cv::Mat> > &inputs) {
  return this->runAll(inputs, false);
}

bool OnnxModel::fixedBatch() const { return !this->in_info.empty() && !this->in_info[0].shape.empty() && this->in_info[0].shape[0] == 1; }

std::map<std::string, cv::Mat> OnnxModel::runBatch(const cv::Mat &blob) {
  int N = blob.dims > 0 ? blob.size[0] : 0;
  if(N <= 1 || !this->fixedBatch()) return this->runAll({std::make_pair(std::string(), blob)}, false);
  std::vector<int> sz(blob.size.p, blob.size.p + blob.dims);
  sz[0] = 1;
  cv::Mat src = blob.isContinuous() ? blob : blob.clone();
  std::map<std::string, cv::Mat> out;
  for(int n = 0; n < N; n++) {
    cv::Mat one(blob.dims, sz.data(), src.type(), const_cast<uchar *>(src.ptr(n)));
    std::map<std::string, cv::Mat> r = this->runAll({std::make_pair(std::string(), one)}, false);
    for(std::map<std::string, cv::Mat>::iterator it = r.begin(); it != r.end(); ++it) {
      const cv::Mat &m = it->second;
      cv::Mat &dst = out[it->first];
      if(dst.empty()) {
        std::vector<int> osz(m.size.p, m.size.p + m.dims);
        if(osz.empty() || osz[0] != 1) throw std::runtime_error("output '" + it->first + "' has no batch dimension");
        osz[0] = N;
        dst.create(m.dims, osz.data(), m.type());
      }
      size_t bytes = m.total() * m.elemSize();
      std::memcpy(dst.ptr(n), m.ptr(), bytes);
    }
  }
  return out;
}

std::map<std::string, cv::Mat> OnnxModel::runAll(const std::vector<std::pair<std::string, cv::Mat> > &inputs, bool first_only) {
  if(this->empty()) throw std::runtime_error("model not loaded");

#ifdef HAVE_ONNXRUNTIME
  if(this->impl->session) {
    Impl &im = *this->impl;
    Ort::MemoryInfo mem = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    std::vector<cv::Mat> keep;  // converted blobs must outlive Run()
    std::vector<Ort::Value> values;
    std::vector<const char *> names;
    for(size_t k = 0; k < inputs.size(); k++) {
      size_t idx = 0;
      if(!inputs[k].first.empty()) {
        idx = im.in_names.size();
        for(size_t i = 0; i < im.in_names.size(); i++)
          if(im.in_names[i] == inputs[k].first) idx = i;
        if(idx == im.in_names.size()) {
          std::string all;
          for(size_t i = 0; i < im.in_names.size(); i++) all += (i ? ", " : "") + im.in_names[i];
          throw std::runtime_error("model has no input '" + inputs[k].first + "' (inputs: " + all + ")");
        }
      }
      const cv::Mat &src = inputs[k].second;
      std::vector<int64_t> shape;
      for(int d = 0; d < src.dims; d++) shape.push_back(src.size[d]);
      cv::Mat m;
      if(im.in_types[idx] == ONNX_TENSOR_ELEMENT_DATA_TYPE_DOUBLE) {
        src.convertTo(m, CV_64F);
        m = m.isContinuous() ? m : m.clone();
        keep.push_back(m);
        values.push_back(Ort::Value::CreateTensor<double>(mem, m.ptr<double>(), m.total(), shape.data(), shape.size()));
      } else {
        src.convertTo(m, CV_32F);
        m = m.isContinuous() ? m : m.clone();
        keep.push_back(m);
        values.push_back(Ort::Value::CreateTensor<float>(mem, m.ptr<float>(), m.total(), shape.data(), shape.size()));
      }
      names.push_back(im.in_names[idx].c_str());
    }
    std::vector<const char *> onames;
    for(size_t i = 0; i < (first_only ? 1 : im.out_names.size()); i++) onames.push_back(im.out_names[i].c_str());
    std::vector<Ort::Value> out =
        im.session->Run(Ort::RunOptions{nullptr}, names.data(), values.data(), values.size(), onames.data(), onames.size());
    std::map<std::string, cv::Mat> result;
    for(size_t o = 0; o < out.size(); o++) {
      Ort::TensorTypeAndShapeInfo info = out[o].GetTensorTypeAndShapeInfo();
      std::vector<int64_t> oshape = info.GetShape();
      std::vector<int> sz(oshape.begin(), oshape.end());
      if(sz.empty()) sz.push_back(1);
      cv::Mat res;
      if(info.GetElementType() == ONNX_TENSOR_ELEMENT_DATA_TYPE_DOUBLE)
        cv::Mat((int)sz.size(), sz.data(), CV_64F, out[o].GetTensorMutableData<double>()).convertTo(res, CV_32F);
      else
        res = cv::Mat((int)sz.size(), sz.data(), CV_32F, out[o].GetTensorMutableData<float>()).clone();
      result[onames[o]] = res;
    }
    return result;
  }
#endif

  cv::dnn::Net &net = this->impl->net;
  for(size_t k = 0; k < inputs.size(); k++) net.setInput(inputs[k].second, inputs[k].first);
  std::map<std::string, cv::Mat> result;
  if(first_only) {
    cv::Mat res;
    net.forward().convertTo(res, CV_32F);
    result["output"] = res;
    return result;
  }
  std::vector<std::string> onames = net.getUnconnectedOutLayersNames();
  std::vector<cv::Mat> outs;
  net.forward(outs, onames);
  for(size_t o = 0; o < outs.size() && o < onames.size(); o++) {
    cv::Mat res;
    outs[o].convertTo(res, CV_32F);
    result[onames[o]] = res;
  }
  return result;
}

// ---------------------------------------------------------------- ONNX initializer reader
// Minimal protobuf walk: ModelProto.graph (7) -> GraphProto.initializer (5)
// -> TensorProto { dims (1), data_type (2), float_data (4), double_data (10), raw_data (9) }.
// Seeks over everything else, so large models are not read into memory.

namespace {
struct PbReader {
  std::ifstream f;
  uint64_t varint() {
    uint64_t v = 0;
    for(int shift = 0; shift < 64; shift += 7) {
      int c = f.get();
      if(c == EOF) throw std::runtime_error("truncated ONNX file");
      v |= (uint64_t)(c & 0x7f) << shift;
      if(!(c & 0x80)) return v;
    }
    throw std::runtime_error("bad varint in ONNX file");
  }
  void skip(int wire) {
    switch(wire) {
      case 0:
        varint();
        break;
      case 1:
        f.seekg(8, std::ios::cur);
        break;
      case 2: {
        uint64_t n = varint();
        f.seekg((std::streamoff)n, std::ios::cur);
        break;
      }
      case 5:
        f.seekg(4, std::ios::cur);
        break;
      default:
        throw std::runtime_error("unsupported protobuf wire type in ONNX file");
    }
  }
};
}  // namespace

cv::Mat OnnxModel::readInitializer(const std::string &path, int index) {
  PbReader r;
  r.f.open(Utils::resolvePath(path), std::ios::binary);
  if(!r.f) throw std::runtime_error("cannot open " + path);
  r.f.seekg(0, std::ios::end);
  std::streamoff file_end = r.f.tellg();
  r.f.seekg(0);

  // find the graph
  std::streamoff graph_end = -1;
  while(r.f.tellg() < file_end) {
    uint64_t key = r.varint();
    if((key >> 3) == 7 && (key & 7) == 2) {
      uint64_t n = r.varint();
      graph_end = r.f.tellg() + (std::streamoff)n;
      break;
    }
    r.skip((int)(key & 7));
  }
  if(graph_end < 0) throw std::runtime_error("no graph in " + path);

  // collect initializer positions
  std::vector<std::pair<std::streamoff, uint64_t> > inits;
  while(r.f.tellg() < graph_end) {
    uint64_t key = r.varint();
    if((key >> 3) == 5 && (key & 7) == 2) {
      uint64_t n = r.varint();
      inits.push_back(std::make_pair(r.f.tellg(), n));
      r.f.seekg((std::streamoff)n, std::ios::cur);
    } else {
      r.skip((int)(key & 7));
    }
  }
  int i = index < 0 ? (int)inits.size() + index : index;
  if(i < 0 || i >= (int)inits.size()) throw std::runtime_error("initializer index out of range in " + path);

  // parse the tensor
  std::streamoff pos = inits[i].first, end = pos + (std::streamoff)inits[i].second;
  r.f.seekg(pos);
  std::vector<int64_t> dims;
  int dtype = 0;
  std::vector<char> raw;
  std::vector<float> fdata;
  std::vector<double> ddata;
  while(r.f.tellg() < end) {
    uint64_t key = r.varint();
    int field = (int)(key >> 3), wire = (int)(key & 7);
    if(field == 1 && wire == 0) {
      dims.push_back((int64_t)r.varint());
    } else if(field == 1 && wire == 2) {
      std::streamoff e = r.f.tellg() + (std::streamoff)r.varint();
      while(r.f.tellg() < e) dims.push_back((int64_t)r.varint());
    } else if(field == 2 && wire == 0) {
      dtype = (int)r.varint();
    } else if(field == 9 && wire == 2) {
      raw.resize((size_t)r.varint());
      r.f.read(raw.data(), (std::streamsize)raw.size());
    } else if(field == 4 && wire == 2) {
      fdata.resize((size_t)r.varint() / 4);
      r.f.read((char *)fdata.data(), (std::streamsize)(fdata.size() * 4));
    } else if(field == 10 && wire == 2) {
      ddata.resize((size_t)r.varint() / 8);
      r.f.read((char *)ddata.data(), (std::streamsize)(ddata.size() * 8));
    } else {
      r.skip(wire);
    }
  }

  int64_t total = 1;
  for(size_t d = 0; d < dims.size(); d++) total *= dims[d];
  int rows = dims.size() == 2 ? (int)dims[0] : 1;
  int cols = (int)(total / std::max<int64_t>(1, rows));
  cv::Mat out;
  // ONNX data types: 1 float, 10 float16, 11 double
  if(dtype == 1) {
    if(!raw.empty() && (int64_t)raw.size() == total * 4)
      out = cv::Mat(rows, cols, CV_32F, raw.data()).clone();
    else if((int64_t)fdata.size() == total)
      out = cv::Mat(rows, cols, CV_32F, fdata.data()).clone();
  } else if(dtype == 10 && (int64_t)raw.size() == total * 2) {
    cv::Mat(rows, cols, CV_16F, raw.data()).convertTo(out, CV_32F);
  } else if(dtype == 11) {
    if(!raw.empty() && (int64_t)raw.size() == total * 8)
      cv::Mat(rows, cols, CV_64F, raw.data()).convertTo(out, CV_32F);
    else if((int64_t)ddata.size() == total)
      cv::Mat(rows, cols, CV_64F, ddata.data()).convertTo(out, CV_32F);
  }
  if(out.empty()) throw std::runtime_error("unsupported initializer (data type " + std::to_string(dtype) + ") in " + path);
  return out;
}

void OnnxModel::addProperties(Module *m, const std::string &default_backend, PropertyCallback reload, void *userdata,
                              const std::string &info_help, const std::string &backend_help) {
  Property *b = new Property(default_backend, backend_help);
  b->setChoices(backendChoices());
  if(reload) b->addCallback(reload, userdata);
  m->properties["backend"] = b;
  Property *info = new Property("", info_help);
  info->setReadOnly(true);
  m->properties["model_info"] = info;
}

bool OnnxModel::loadFor(Module *m, const std::string &path, const std::string &hint, const std::map<std::string, int64_t> &dims,
                        const std::string &backend) {
  if(!this->load(path, backend.empty() ? m->property("backend").asString() : backend, dims)) {
    m->setError("Unable to load " + path + (hint.empty() ? "" : " (" + hint + ")") + ": " + this->err);
    m->property("model_info").setInfo("");
    return false;
  }
  m->property("model_info").setInfo(this->describe());
  return true;
}

}  // namespace mantle
