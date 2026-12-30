find_package(Git REQUIRED)
find_package(Threads REQUIRED)
find_package(ZLIB REQUIRED)
find_program(TINYASR_CARGO NAMES cargo REQUIRED)
find_program(TINYASR_GZIP NAMES gzip REQUIRED)

set(TINYASR_REVISION c2e03f26442ab2e4b9e14c3919a85eede2f86d84)

# Skip the model collection. Only the shared voice activity and language detectors are bundled.
FetchContent_Declare(
    tinyasr
    DOWNLOAD_COMMAND
        "${GIT_EXECUTABLE}" init --quiet <SOURCE_DIR>
        COMMAND "${GIT_EXECUTABLE}" -C <SOURCE_DIR> config remote.origin.url https://github.com/dkaraush/tinyasr.git
        COMMAND "${GIT_EXECUTABLE}" -C <SOURCE_DIR> sparse-checkout set --no-cone
            /Cargo.toml /LICENSE /include/ /src/ /models/silero_vad.onnx.gz /models/tinylid.bin.gz
        COMMAND "${GIT_EXECUTABLE}" -C <SOURCE_DIR> fetch --quiet --depth=1 --filter=blob:none
            origin "${TINYASR_REVISION}"
        COMMAND "${GIT_EXECUTABLE}" -C <SOURCE_DIR> checkout --quiet --detach FETCH_HEAD
    UPDATE_COMMAND ""
    DOWNLOAD_NO_EXTRACT TRUE
)
FetchContent_MakeAvailable(tinyasr)

set(TINYASR_ASSET_DIR "${tinyasr_BINARY_DIR}/assets")
file(MAKE_DIRECTORY "${TINYASR_ASSET_DIR}")
foreach(asset IN ITEMS silero_vad.onnx tinylid.bin)
    set(compressed "${tinyasr_SOURCE_DIR}/models/${asset}.gz")
    set(extracted "${TINYASR_ASSET_DIR}/${asset}")
    if("${compressed}" IS_NEWER_THAN "${extracted}")
        execute_process(
            COMMAND "${TINYASR_GZIP}" -dc "${compressed}"
            OUTPUT_FILE "${extracted}.part"
            COMMAND_ERROR_IS_FATAL ANY
        )
        file(RENAME "${extracted}.part" "${extracted}")
    endif()
endforeach()

set(tinyasr_library "${tinyasr_BINARY_DIR}/cargo/release/libtinyasr.a")
add_custom_command(
    OUTPUT "${tinyasr_library}"
    COMMAND "${TINYASR_CARGO}" build --offline --release --features c-api
        --manifest-path "${tinyasr_SOURCE_DIR}/Cargo.toml"
        --target-dir "${tinyasr_BINARY_DIR}/cargo"
    DEPENDS "${tinyasr_SOURCE_DIR}/Cargo.toml" "${CMAKE_CURRENT_LIST_FILE}"
    DEPFILE "${tinyasr_BINARY_DIR}/cargo/release/libtinyasr.d"
    VERBATIM
)
add_custom_target(tinyasr_build DEPENDS "${tinyasr_library}")
add_library(tinyasr_native STATIC IMPORTED GLOBAL)
set_target_properties(tinyasr_native PROPERTIES
    IMPORTED_LOCATION "${tinyasr_library}"
    INTERFACE_INCLUDE_DIRECTORIES "${tinyasr_SOURCE_DIR}/include"
    INTERFACE_LINK_LIBRARIES "Threads::Threads;${CMAKE_DL_LIBS};m"
)
add_dependencies(tinyasr_native tinyasr_build)
