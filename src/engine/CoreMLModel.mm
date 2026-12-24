#include "CoreMLModel.h"

#import <CoreML/CoreML.h>

namespace photon::coreml {

struct Model::Impl {
  MLModel* model = nil;
  float outputScale = 1.0f;
};

Model::Model() : d(std::make_unique<Impl>()) {}
Model::~Model() = default;

std::unique_ptr<Model> Model::load(const QString& path, QString* error) {
  @autoreleasepool {
    MLModelConfiguration* config = [[MLModelConfiguration alloc] init];
    config.computeUnits = MLComputeUnitsAll;  // Core ML picks the Neural Engine first
    NSError* err = nil;
    MLModel* mlModel = [MLModel modelWithContentsOfURL:[NSURL fileURLWithPath:path.toNSString()]
                                         configuration:config
                                                 error:&err];
    if (!mlModel) {
      if (error) *error = QString::fromNSString(err.localizedDescription);
      return nullptr;
    }
    std::unique_ptr<Model> model(new Model);
    model->d->model = mlModel;
    NSDictionary* meta = mlModel.modelDescription.metadata[MLModelCreatorDefinedKey];
    if (NSString* scale = meta[@"photon.outputScale"]) model->d->outputScale = scale.floatValue;
    return model;
  }
}

bool Model::predict(const float* in, int channels, int height, int width, std::vector<float>& out,
                    int& outChannels, int& outHeight, int& outWidth, QString* error) {
  @autoreleasepool {
    NSError* err = nil;
    const long plane = long(height) * width;
    // Core ML only reads the input: wrapping it avoids a copy.
    MLMultiArray* x = [[MLMultiArray alloc] initWithDataPointer:const_cast<float*>(in)
                                                          shape:@[ @1, @(channels), @(height), @(width) ]
                                                       dataType:MLMultiArrayDataTypeFloat32
                                                        strides:@[ @(channels * plane), @(plane), @(width), @1 ]
                                                    deallocator:nil
                                                          error:&err];
    MLDictionaryFeatureProvider* features =
        x ? [[MLDictionaryFeatureProvider alloc]
                initWithDictionary:@{@"in0" : [MLFeatureValue featureValueWithMultiArray:x]}
                             error:&err]
          : nil;
    id<MLFeatureProvider> result = features ? [d->model predictionFromFeatures:features error:&err] : nil;
    MLMultiArray* y = [result featureValueForName:@"out0"].multiArrayValue;
    if (!y || y.shape.count != 4 || y.shape[0].integerValue != 1) {
      if (error)
        *error = err ? QString::fromNSString(err.localizedDescription)
                     : QStringLiteral("unexpected Core ML output");
      return false;
    }
    outChannels = y.shape[1].intValue;
    outHeight = y.shape[2].intValue;
    outWidth = y.shape[3].intValue;
    const long cs = y.strides[1].longValue, ys = y.strides[2].longValue, xs = y.strides[3].longValue;
    out.resize(size_t(outChannels) * outHeight * outWidth);
    const int oc = outChannels, oh = outHeight, ow = outWidth;
    const float scale = d->outputScale;
    const MLMultiArrayDataType type = y.dataType;
    const bool ok = type == MLMultiArrayDataTypeFloat32 || type == MLMultiArrayDataTypeFloat16;
    float* dst = out.data();
    if (ok)
      [y getBytesWithHandler:^(const void* bytes, NSInteger) {
        float* o = dst;
        for (int c = 0; c < oc; ++c)
          for (int r = 0; r < oh; ++r)
            for (int i = 0; i < ow; ++i) {
              const long k = c * cs + r * ys + i * xs;
              const float v = type == MLMultiArrayDataTypeFloat32 ? static_cast<const float*>(bytes)[k]
                                                                  : float(static_cast<const _Float16*>(bytes)[k]);
              *o++ = v * scale;
            }
      }];
    else if (error)
      *error = QStringLiteral("unexpected Core ML output type");
    return ok;
  }
}

}  // namespace photon::coreml
