# Core ML copies of the AI models (iOS), for the Neural Engine: the same pinned
# ONNX sources as AiDenoiseModel.cmake and AiMaskModels.cmake (their URL and
# hash variables), converted to fp16 by scripts/coreml-convert.py in a venv
# with the pinned scripts/coreml-requirements.txt, then compiled with
# `xcrun coremlcompiler` into ${PHOTON_AI_MODEL_DIR}/<name>.mlmodelc. The ncnn
# files stay as the fallback (src/engine/CoreMLModel.h). The SAM decoder is
# not converted: it is small and the app reads blobs inside its graph.
#
# Needs macOS (Xcode), Python 3.10+ and network access when a model is missing.
# -DPHOTON_ENABLE_COREML=OFF builds without it.

set(_coreml_models rawnind_bayer rawnind_linear isnet_general_use u2netp efficientvit_sam_l0_encoder)
# Script arguments per model: input channels, square input sides (the AI
# denoise tile: 512, 256 on low-memory devices), fp16 rescale, and whether
# the accuracy check is left to the device (see the script).
set(_coreml_rawnind_bayer_args --channels 4 --sizes 512,256 --fp16-rescale --device-checked)
set(_coreml_rawnind_linear_args --channels 3 --sizes 512,256 --fp16-rescale --device-checked)
set(_coreml_isnet_general_use_args --channels 3 --sizes 1024 --mask)
set(_coreml_u2netp_args --channels 3 --sizes 320 --mask)
# The attention's products and normalization overflow fp16: kept in fp32.
set(_coreml_efficientvit_sam_l0_encoder_args --channels 3 --sizes 512 --fp32-ops matmul,real_div)

set(_coreml_missing "")
foreach(m IN LISTS _coreml_models)
  if(NOT EXISTS "${PHOTON_AI_MODEL_DIR}/${m}.mlmodelc/coremldata.bin")
    list(APPEND _coreml_missing ${m})
  endif()
endforeach()

if(NOT _coreml_missing)
  message(STATUS "[ CoreMLModels.cmake ] - Core ML models already staged in ${PHOTON_AI_MODEL_DIR}")
  return()
endif()

find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
find_program(PHOTON_XCRUN xcrun REQUIRED)
set(_coreml_work "${CMAKE_BINARY_DIR}/_coreml_work")
set(_coreml_venv "${_coreml_work}/venv")
file(MAKE_DIRECTORY "${_coreml_work}" "${PHOTON_AI_MODEL_DIR}")

function(_photon_coreml_run what)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE _rv OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
  if(NOT _rv EQUAL 0)
    message(FATAL_ERROR "[ CoreMLModels.cmake ] - ${what} failed (${_rv}):\n${_out}\n${_err}\n"
                        "Use -DPHOTON_ENABLE_COREML=OFF to build without Core ML.")
  endif()
  if(_out)
    message(STATUS "${_out}")
  endif()
endfunction()

if(NOT EXISTS "${_coreml_venv}/bin/python")
  message(STATUS "[ CoreMLModels.cmake ] - creating the conversion venv")
  _photon_coreml_run("venv" "${Python3_EXECUTABLE}" -m venv "${_coreml_venv}")
  _photon_coreml_run("pip install" "${_coreml_venv}/bin/python" -m pip install --quiet
                     -r "${CMAKE_SOURCE_DIR}/scripts/coreml-requirements.txt")
endif()

# The ONNX sources, verified by the same hashes as the ncnn conversions.
function(_photon_coreml_onnx m out)
  set(_onnx "${_coreml_work}/${m}.onnx")
  if(m MATCHES "^rawnind_(bayer|linear)$")
    set(_variant ${CMAKE_MATCH_1})
    if(NOT EXISTS "${_coreml_work}/dtmodel")
      file(DOWNLOAD "${_dtmodel_url}" "${_coreml_work}/rawdenoise-nind.dtmodel"
           EXPECTED_HASH "SHA256=${_dtmodel_sha256}" STATUS _st TLS_VERIFY ON)
      list(GET _st 0 _code)
      if(NOT _code EQUAL 0)
        message(FATAL_ERROR "[ CoreMLModels.cmake ] - RawNIND download failed: ${_st}")
      endif()
      file(ARCHIVE_EXTRACT INPUT "${_coreml_work}/rawdenoise-nind.dtmodel"
           DESTINATION "${_coreml_work}/dtmodel" PATTERNS "*.onnx")
    endif()
    file(GLOB_RECURSE _found "${_coreml_work}/dtmodel/*model_${_variant}.onnx")
    list(GET _found 0 _found)
    file(SHA256 "${_found}" _hash)
    if(NOT _hash STREQUAL _${_variant}_onnx_sha256)
      message(FATAL_ERROR "[ CoreMLModels.cmake ] - model_${_variant}.onnx hash mismatch (${_hash})")
    endif()
    configure_file("${_found}" "${_onnx}" COPYONLY)
  else()
    file(DOWNLOAD "${_${m}_url}" "${_onnx}"
         EXPECTED_HASH "SHA256=${_${m}_onnx_sha256}" STATUS _st TLS_VERIFY ON)
    list(GET _st 0 _code)
    if(NOT _code EQUAL 0)
      message(FATAL_ERROR "[ CoreMLModels.cmake ] - ${m} download failed: ${_st}")
    endif()
  endif()
  set(${out} "${_onnx}" PARENT_SCOPE)
endfunction()

foreach(m IN LISTS _coreml_missing)
  _photon_coreml_onnx(${m} _onnx)
  message(STATUS "[ CoreMLModels.cmake ] - converting ${m} ONNX -> Core ML")
  file(REMOVE_RECURSE "${_coreml_work}/${m}.mlpackage" "${PHOTON_AI_MODEL_DIR}/${m}.mlmodelc")
  # Unbuffered, with a traceback on a crash (the log must survive one).
  _photon_coreml_run("conversion of ${m}" "${_coreml_venv}/bin/python" -u -X faulthandler
                     "${CMAKE_SOURCE_DIR}/scripts/coreml-convert.py" "${_onnx}"
                     "${_coreml_work}/${m}.mlpackage" ${_coreml_${m}_args})
  _photon_coreml_run("coremlcompiler of ${m}" "${PHOTON_XCRUN}" coremlcompiler compile
                     "${_coreml_work}/${m}.mlpackage" "${PHOTON_AI_MODEL_DIR}")
endforeach()
# The venv stays for the next missing model; the downloads go.
file(REMOVE_RECURSE "${_coreml_work}/dtmodel")
file(GLOB _coreml_leftovers "${_coreml_work}/*.onnx" "${_coreml_work}/*.mlpackage"
     "${_coreml_work}/*.dtmodel")
if(_coreml_leftovers)
  file(REMOVE_RECURSE ${_coreml_leftovers})
endif()
