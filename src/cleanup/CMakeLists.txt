add_library(tattle_cleanup STATIC
    CleanupTypes.h
    CleanupJson.h
    CleanupJson.cpp
    CleanupAtoms.h
    CleanupAtoms.cpp
    CleanupBpe.h
    CleanupBpe.cpp
    CleanupCrf.h
    CleanupItn.h
    CleanupItn.cpp
    CleanupSafety.h
    CleanupSafety.cpp
    CleanupRenderer.h
    CleanupRenderer.cpp
    CleanupDecoder.h
    CleanupDecoder.cpp
    OnnxWeightFolder.h
    OnnxWeightFolder.cpp
    CleanupEngine.h
    CleanupEngine.cpp
)

target_include_directories(tattle_cleanup
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(tattle_cleanup
    PRIVATE
        tattle::compiler_flags
)

set(TATTLE_HAS_ONNXRUNTIME FALSE)

if(NOT "${ENABLE_LOCAL_CLEANUP}" STREQUAL "OFF")
    set(_ort_hints "")
    if(DEFINED ONNXRUNTIME_ROOT AND NOT "${ONNXRUNTIME_ROOT}" STREQUAL "")
        list(APPEND _ort_hints "${ONNXRUNTIME_ROOT}")
    elseif(DEFINED ENV{ONNXRUNTIME_ROOT} AND NOT "$ENV{ONNXRUNTIME_ROOT}" STREQUAL "")
        list(APPEND _ort_hints "$ENV{ONNXRUNTIME_ROOT}")
    endif()

    find_path(ONNXRUNTIME_INCLUDE_DIR
        NAMES onnxruntime_c_api.h
        HINTS ${_ort_hints}
        PATH_SUFFIXES include include/onnxruntime include/onnxruntime/core/session
    )
    find_library(ONNXRUNTIME_LIBRARY
        NAMES onnxruntime
        HINTS ${_ort_hints}
        PATH_SUFFIXES lib lib64
    )

    if(ONNXRUNTIME_INCLUDE_DIR AND ONNXRUNTIME_LIBRARY)
        message(STATUS "Local cleanup ONNX Runtime backend enabled: ${ONNXRUNTIME_LIBRARY}")
        set(TATTLE_HAS_ONNXRUNTIME TRUE)
        target_compile_definitions(tattle_cleanup PUBLIC TATTLE_HAS_ONNXRUNTIME=1)
        target_include_directories(tattle_cleanup SYSTEM PRIVATE "${ONNXRUNTIME_INCLUDE_DIR}")
        target_link_libraries(tattle_cleanup PUBLIC "${ONNXRUNTIME_LIBRARY}")
    elseif("${ENABLE_LOCAL_CLEANUP}" STREQUAL "ON")
        message(FATAL_ERROR "ENABLE_LOCAL_CLEANUP=ON but onnxruntime_c_api.h or libonnxruntime was not found. "
                            "Set ONNXRUNTIME_ROOT or install onnxruntime-devel.")
    else()
        message(STATUS "Local cleanup ONNX Runtime backend disabled (onnxruntime not found; decoder library still built)")
    endif()
else()
    message(STATUS "Local cleanup ONNX Runtime backend disabled (ENABLE_LOCAL_CLEANUP=OFF)")
endif()

set(TATTLE_HAS_ONNXRUNTIME ${TATTLE_HAS_ONNXRUNTIME} PARENT_SCOPE)
