#pragma once

// Core ML copies of the AI models (iOS): Core ML runs them on the Neural
// Engine where it can (fp16), else the GPU or the CPU. Built by
// cmake/CoreMLModels.cmake from the same ONNX sources as the ncnn files,
// which stay the fallback. One float32 NCHW input "in0" (batch 1) and one
// output "out0"; a model rescaled to fit fp16 carries its output scale, applied
// here, so the result matches the ncnn model's.

#include <QString>
#include <memory>
#include <vector>

namespace photon::coreml {

class Model {
 public:
  ~Model();
  Model(const Model&) = delete;
  Model& operator=(const Model&) = delete;

  // A compiled model folder (<name>.mlmodelc); null with `error` set when it
  // cannot be loaded.
  static std::unique_ptr<Model> load(const QString& path, QString* error);

  // `in`: channels x height x width planes. `out` gets the output planes and
  // its shape. False (with `error`) when the prediction fails.
  bool predict(const float* in, int channels, int height, int width,
               std::vector<float>& out, int& outChannels, int& outHeight,
               int& outWidth, QString* error = nullptr);

 private:
  Model();
  struct Impl;
  std::unique_ptr<Impl> d;
};

}  // namespace photon::coreml
