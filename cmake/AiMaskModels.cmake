# AI mask models (Apache-2.0): ISNet general-use (Subject), U2-Net-P (Subject
# on devices with less than 4 GB) and EfficientViT-SAM-L0 encoder + decoder
# (Object). Like the denoise models,
# not stored in git: at configure time this module downloads the pinned ONNX
# files, verifies them by SHA-256, converts them to ncnn with the pinned pnnx
# and stages them in ${CMAKE_BINARY_DIR}/models (installed to bin/models).
#
# Options:
#   PHOTON_BUNDLE_AI_MASK_MODELS=ON  download + convert (default)
#   PHOTON_AI_MODEL_SOURCE_DIR=...   take already converted files from a folder
#                                    (shared with AiDenoiseModel.cmake)

include(${CMAKE_CURRENT_LIST_DIR}/Pnnx.cmake)

option(PHOTON_BUNDLE_AI_MASK_MODELS "Download, convert and bundle the AI mask models" ON)
if(PHOTON_BUNDLE_AI_MASK_MODELS AND CMAKE_VERSION VERSION_LESS "3.19")
  message(WARNING "[ AiMaskModels.cmake ] - CMake >= 3.19 is needed to fetch the AI mask "
                  "models; building without them (Subject and Object masks unavailable).")
  set(PHOTON_BUNDLE_AI_MASK_MODELS OFF)
endif()

set(PHOTON_AI_MODEL_DIR "${CMAKE_BINARY_DIR}/models")
set(_aimask_models isnet_general_use u2netp efficientvit_sam_l0_encoder efficientvit_sam_l0_decoder)

# Pinned inputs: URL, ONNX hash, pnnx input shapes, expected outputs.
set(_sam_base "https://huggingface.co/mit-han-lab/efficientvit-sam/resolve/a2f0c5929196a13ef1ffc9338d3f9e482e1e0e68/onnx")
set(_isnet_general_use_url "https://github.com/danielgatis/rembg/releases/download/v0.0.0/isnet-general-use.onnx")
set(_isnet_general_use_onnx_sha256 "60920e99c45464f2ba57bee2ad08c919a52bbf852739e96947fbb4358c0d964a")
set(_isnet_general_use_inputshape "[1,3,1024,1024]")
set(_isnet_general_use_param_sha256 "57e6bbcd1add009257da9c0821c57a159a7ed9fc92f4a07bd593d7f918d2abaa")
set(_isnet_general_use_bin_sha256 "0e18c4ace99e3de283db56a7bf2fafa66902e3468c3a6abfd8bc6f0577b1a10c")
set(_u2netp_url "https://github.com/danielgatis/rembg/releases/download/v0.0.0/u2netp.onnx")
set(_u2netp_onnx_sha256 "309c8469258dda742793dce0ebea8e6dd393174f89934733ecc8b14c76f4ddd8")
set(_u2netp_inputshape "[1,3,320,320]")
set(_u2netp_param_sha256 "faf6e6aa63b8934e7077f4100deeac5f590f64931da03b0000133e5895d1dc42")
set(_u2netp_bin_sha256 "fffa7e0cebdf2565f9993a8141d223a1ddc487bef2eb22cf4b9b970fb42f0833")
set(_efficientvit_sam_l0_encoder_url "${_sam_base}/l0_encoder.onnx")
set(_efficientvit_sam_l0_encoder_onnx_sha256 "7a37ebd16e65c31253416e33897e7e6b07699127765d538e99ecbfaa3ad1e727")
set(_efficientvit_sam_l0_encoder_inputshape "[1,3,512,512]")
set(_efficientvit_sam_l0_encoder_param_sha256 "1a7142b336a5dcb0685bb2ba913c7b70d2741ae556242453103b7b54e4d4bbd1")
set(_efficientvit_sam_l0_encoder_bin_sha256 "e91c036bcbf8eb722cc073a766c310665443ed4185602530b0411df16818ffd3")
set(_efficientvit_sam_l0_decoder_url "${_sam_base}/l0_decoder.onnx")
set(_efficientvit_sam_l0_decoder_onnx_sha256 "053e72c5703736a8a8a92482c9990c4a26dde9dcb7ff26b05843cf0bc433f42f")
set(_efficientvit_sam_l0_decoder_inputshape "[1,256,64,64],[1,16,2],[1,16]")
# After the torch.eq patch below. AiSegmenter.cpp reads the blobs "268" and
# "271" of this exact graph.
set(_efficientvit_sam_l0_decoder_param_sha256 "d6bd6d11181dd23fdfe9d07044af95911d8f50992c1360ed703c1de30e153fd7")
set(_efficientvit_sam_l0_decoder_bin_sha256 "71fc8e203c70c8986d921c95b52422a7aa07a6b0fe574ec625559fedebaefcbe")
# The decoder's label tests, in layer order (from pnnx's Python output).
set(_sam_eq_layers torch.eq_0 torch.eq_2 torch.eq_3 torch.eq_4 torch.eq_5)
set(_sam_eq_values -1.0 0.0 1.0 2.0 3.0)

function(_photon_aimask_check name)
  file(SHA256 "${PHOTON_AI_MODEL_DIR}/${name}.ncnn.param" _p)
  file(SHA256 "${PHOTON_AI_MODEL_DIR}/${name}.ncnn.bin" _b)
  if(NOT _p STREQUAL _${name}_param_sha256 OR NOT _b STREQUAL _${name}_bin_sha256)
    message(WARNING "[ AiMaskModels.cmake ] - converted ${name} hashes differ from the "
                    "reference conversion (param ${_p}, bin ${_b}); bundled anyway — "
                    "verify the AI masks if this is unexpected.")
  endif()
endfunction()

# Two fixes to pnnx's decoder param: torch.eq's constant, kept only in its
# Python output, is written as parameter 0 (read by AiSegmenter's TorchEq
# layer); the one-piece split of the batch axis (an identity) gets axis 0,
# since ncnn rejects the batch axis (-233).
function(_photon_patch_sam_decoder param)
  file(READ "${param}" _text)
  string(REGEX MATCH "Slice +split_0 +1 1 in0 [0-9]+ -23300=1,-233 1=-233" _line "${_text}")
  if(NOT _line)
    message(FATAL_ERROR "[ AiMaskModels.cmake ] - split_0 not found in the SAM decoder")
  endif()
  string(REPLACE " 1=-233" " 1=0" _fixed "${_line}")
  string(REPLACE "${_line}" "${_fixed}" _text "${_text}")
  foreach(_layer _value IN ZIP_LISTS _sam_eq_layers _sam_eq_values)
    string(REGEX MATCH "torch\\.eq +${_layer} +1 1 [0-9]+ [0-9]+" _line "${_text}")
    if(NOT _line)
      message(FATAL_ERROR "[ AiMaskModels.cmake ] - ${_layer} not found in the SAM decoder")
    endif()
    string(REPLACE "${_line}" "${_line} 0=${_value}" _text "${_text}")
  endforeach()
  file(WRITE "${param}" "${_text}")
endfunction()

function(_photon_aimask_stage_notice)
  configure_file("${CMAKE_SOURCE_DIR}/cmake/aimask/NOTICE.md"
                 "${PHOTON_AI_MODEL_DIR}/AIMASK-NOTICE.md" COPYONLY)
  configure_file("${CMAKE_SOURCE_DIR}/cmake/aimask/LICENSE-APACHE-2.0.txt"
                 "${PHOTON_AI_MODEL_DIR}/AIMASK-LICENSE-APACHE-2.0.txt" COPYONLY)
endfunction()

if(PHOTON_AI_MODEL_SOURCE_DIR)
  file(MAKE_DIRECTORY "${PHOTON_AI_MODEL_DIR}")
  foreach(m IN LISTS _aimask_models)
    if(EXISTS "${PHOTON_AI_MODEL_SOURCE_DIR}/${m}.ncnn.param" AND
       EXISTS "${PHOTON_AI_MODEL_SOURCE_DIR}/${m}.ncnn.bin")
      configure_file("${PHOTON_AI_MODEL_SOURCE_DIR}/${m}.ncnn.param"
                     "${PHOTON_AI_MODEL_DIR}/${m}.ncnn.param" COPYONLY)
      configure_file("${PHOTON_AI_MODEL_SOURCE_DIR}/${m}.ncnn.bin"
                     "${PHOTON_AI_MODEL_DIR}/${m}.ncnn.bin" COPYONLY)
      _photon_aimask_check(${m})
    else()
      message(WARNING "[ AiMaskModels.cmake ] - ${m}.ncnn.{param,bin} missing in "
                      "${PHOTON_AI_MODEL_SOURCE_DIR}; its AI mask is unavailable")
    endif()
  endforeach()
  _photon_aimask_stage_notice()
elseif(PHOTON_BUNDLE_AI_MASK_MODELS)
  set(_work "${CMAKE_BINARY_DIR}/_ai_mask_work")
  foreach(m IN LISTS _aimask_models)
    if(EXISTS "${PHOTON_AI_MODEL_DIR}/${m}.ncnn.param" AND
       EXISTS "${PHOTON_AI_MODEL_DIR}/${m}.ncnn.bin")
      continue()
    endif()
    # Its own copy: AiDenoiseModel.cmake deletes the one it fetched.
    if(NOT _aimask_pnnx)
      photon_fetch_pnnx("${_work}" _aimask_pnnx)
    endif()
    set(_conv "${_work}/${m}")
    file(MAKE_DIRECTORY "${_conv}" "${PHOTON_AI_MODEL_DIR}")
    message(STATUS "[ AiMaskModels.cmake ] - downloading ${m}")
    file(DOWNLOAD "${_${m}_url}" "${_conv}/${m}.onnx"
         EXPECTED_HASH "SHA256=${_${m}_onnx_sha256}" STATUS _st TLS_VERIFY ON)
    list(GET _st 0 _code)
    if(NOT _code EQUAL 0)
      message(FATAL_ERROR "[ AiMaskModels.cmake ] - ${m} download failed: ${_st}. "
                          "Use -DPHOTON_BUNDLE_AI_MASK_MODELS=OFF or PHOTON_AI_MODEL_SOURCE_DIR.")
    endif()
    message(STATUS "[ AiMaskModels.cmake ] - converting ${m} ONNX -> ncnn")
    execute_process(
        COMMAND "${_aimask_pnnx}" "${m}.onnx" "inputshape=${_${m}_inputshape}"
        WORKING_DIRECTORY "${_conv}"
        RESULT_VARIABLE _rv OUTPUT_QUIET ERROR_VARIABLE _err)
    if(NOT _rv EQUAL 0 OR NOT EXISTS "${_conv}/${m}.ncnn.param")
      message(FATAL_ERROR "[ AiMaskModels.cmake ] - pnnx conversion of ${m} failed (${_rv}): ${_err}")
    endif()
    if(m STREQUAL "efficientvit_sam_l0_decoder")
      _photon_patch_sam_decoder("${_conv}/${m}.ncnn.param")
    endif()
    configure_file("${_conv}/${m}.ncnn.param" "${PHOTON_AI_MODEL_DIR}/${m}.ncnn.param" COPYONLY)
    configure_file("${_conv}/${m}.ncnn.bin" "${PHOTON_AI_MODEL_DIR}/${m}.ncnn.bin" COPYONLY)
    _photon_aimask_check(${m})
    file(REMOVE_RECURSE "${_conv}")
  endforeach()
  file(REMOVE_RECURSE "${_work}")
  _photon_aimask_stage_notice()
else()
  message(STATUS "[ AiMaskModels.cmake ] - AI mask models not bundled; Photon looks for "
                 "them in <app>/models or $PHOTON_AI_MODEL_DIR")
endif()

if(EXISTS "${PHOTON_AI_MODEL_DIR}/isnet_general_use.ncnn.param" OR
   EXISTS "${PHOTON_AI_MODEL_DIR}/efficientvit_sam_l0_encoder.ncnn.param")
  install(DIRECTORY "${PHOTON_AI_MODEL_DIR}/" DESTINATION ${CMAKE_INSTALL_BINDIR}/models)
endif()
