# AI mask models (bundled with Photon)

Photon's **AI masks** (Subject and Object components of a brush mask) use three
third-party models, all licensed under the **Apache License, version 2.0**
(see `AIMASK-LICENSE-APACHE-2.0.txt`).

## Subject: ISNet (DIS), general-use weights

- Authors: Xuebin Qin, Hang Dai, Xiaobin Hu, Deng-Ping Fan, Ling Shao,
  Luc Van Gool
- Paper: "Highly Accurate Dichotomous Image Segmentation", ECCV 2022,
  arXiv:2203.03041
- Source code and licence: <https://github.com/xuebinqin/DIS> (Apache-2.0)
- Distribution used: rembg `isnet-general-use.onnx`
  (SHA-256 `60920e99c45464f2ba57bee2ad08c919a52bbf852739e96947fbb4358c0d964a`),
  <https://github.com/danielgatis/rembg/releases/tag/v0.0.0>

## Subject on devices with less than 4 GB: U²-Net-P

- Authors: Xuebin Qin, Zichen Zhang, Chenyang Huang, Masood Dehghan,
  Osmar R. Zaiane, Martin Jagersand
- Paper: "U²-Net: Going Deeper with Nested U-Structure for Salient Object
  Detection", Pattern Recognition 106, 2020, arXiv:2005.09007
- Source code and licence: <https://github.com/xuebinqin/U-2-Net> (Apache-2.0)
- Distribution used: rembg `u2netp.onnx`
  (SHA-256 `309c8469258dda742793dce0ebea8e6dd393174f89934733ecc8b14c76f4ddd8`),
  <https://github.com/danielgatis/rembg/releases/tag/v0.0.0>

## Object: EfficientViT-SAM-L0

- Authors: Zhuoyang Zhang, Han Cai, Song Han (MIT Han Lab)
- Paper: "EfficientViT-SAM: Accelerated Segment Anything Model Without
  Accuracy Loss", arXiv:2402.05008
- Source code and licence: <https://github.com/mit-han-lab/efficientvit>
  (Apache-2.0)
- Distribution used: <https://huggingface.co/mit-han-lab/efficientvit-sam>,
  revision `a2f0c5929196a13ef1ffc9338d3f9e482e1e0e68`, files
  `onnx/l0_encoder.onnx`
  (SHA-256 `7a37ebd16e65c31253416e33897e7e6b07699127765d538e99ecbfaa3ad1e727`)
  and `onnx/l0_decoder.onnx`
  (SHA-256 `053e72c5703736a8a8a92482c9990c4a26dde9dcb7ff26b05843cf0bc433f42f`)

## Modification

The `*.ncnn.{param,bin}` files are format conversions of the ONNX files above
to the ncnn format, produced with pnnx (release 20261020) by
`cmake/AiMaskModels.cmake`:

- `pnnx isnet_general_use.onnx inputshape=[1,3,1024,1024]`
- `pnnx efficientvit_sam_l0_encoder.onnx inputshape=[1,3,512,512]`
- `pnnx efficientvit_sam_l0_decoder.onnx inputshape=[1,256,64,64],[1,16,2],[1,16]`,
  then the constant of each of the decoder's five `torch.eq` layers is written
  into the param file as parameter 0 (pnnx keeps it only in its Python
  output).

The conversion stores the weights as 16-bit floats; the networks are
otherwise unchanged.
