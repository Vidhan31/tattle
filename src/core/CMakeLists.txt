add_library(tattle_core STATIC
    ApplicationContext.h
    ApplicationContext.cpp
    AbstractSttClient.h
    AbstractSttClient.cpp
    AbstractCloudSttClient.h
    AbstractCloudSttClient.cpp
    AbstractOfflineSttClient.h
    AbstractOfflineSttClient.cpp
    AbstractLlmClient.h
    AbstractLlmClient.cpp
    AudioFeedbackPlayer.h
    AudioFeedbackPlayer.cpp
    RecordingFormat.h
    AudioRecorder.h
    AudioRecorder.cpp
    GlobalShortcutManager.h
    GlobalShortcutManager.cpp
    ApiKeyStore.h
    ApiKeyStore.cpp
    CloudResponseParser.h
    CloudResponseParser.cpp
    HttpRequestRunner.h
    HttpRequestRunner.cpp
    NetworkTlsHelper.h
    NetworkTlsHelper.cpp
    BaseCloudSttClient.h
    BaseCloudSttClient.cpp
    GroqSttClient.h
    GroqSttClient.cpp
    GeminiSttClient.h
    GeminiSttClient.cpp
    MetaMusaSttClient.h
    MetaMusaSttClient.cpp
    SarvamSttClient.h
    SarvamSttClient.cpp
    CloudSttRouter.h
    CloudSttRouter.cpp
    WavDecoder.h
    WavDecoder.cpp
    TranscribeWorker.h
    TranscribeWorker.cpp
    TranscribeSttClient.h
    TranscribeSttClient.cpp
    ModelDownloader.h
    ModelDownloader.cpp
    CleanupModelManager.h
    CleanupModelManager.cpp
    CleanupWorker.h
    CleanupWorker.cpp
    TranscriptionResult.h
    TranscriptPostProcessor.h
    TranscriptPostProcessor.cpp
    TranscribeModelManager.h
    TranscribeModelManager.cpp
    GroqLlmClient.h
    GroqLlmClient.cpp
    ClipboardManager.h
    ClipboardManager.cpp
    DaemonConnector.h
    DaemonConnector.cpp
    SystemHealthMonitor.h
    SystemHealthMonitor.cpp
    AbstractTextInjector.h
    AbstractTextInjector.cpp
    TextInjector.h
    TextInjector.cpp
    CompositeSttEngine.h
    CompositeSttEngine.cpp
    NotificationPresenter.h
    NotificationPresenter.cpp
    HistoryRepository.h
    HistoryRepository.cpp
    DictationCoordinator.h
    DictationCoordinator.cpp
    SettingsManager.h
    SettingsManager.cpp
    SettingsService.h
    SettingsService.cpp
    SettingsAdaptor.h
    SettingsAdaptor.cpp
    ModelService.h
    ModelService.cpp
    SystemService.h
    SystemService.cpp
    SpeechAdaptor.h
    SpeechAdaptor.cpp
    ModelAdaptor.h
    ModelAdaptor.cpp
    SystemAdaptor.h
    SystemAdaptor.cpp
    DBusService.h
    DBusService.cpp
    LoggingCategories.h
    LoggingCategories.cpp
    StatusNotifierService.h
    StatusNotifierService.cpp
    LinuxNotificationService.h
    LinuxNotificationService.cpp
)

target_include_directories(tattle_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/src
    SYSTEM PUBLIC
        ${transcribe_SOURCE_DIR}/include
)

target_link_libraries(tattle_core
    PUBLIC
        tattle_cleanup
        transcribe
        miniaudio
        Qt6::Core
        Qt6::Gui
        Qt6::Network
        Qt6::Multimedia
        Qt6::DBus
        Qt6Keychain::Qt6Keychain
    PRIVATE
        tattle::compiler_flags
)

if(ENABLE_TINYASR)
    target_sources(tattle_core PRIVATE TinyAsrModel.cpp TinyAsrModel.h)
    target_link_libraries(tattle_core PRIVATE tinyasr_native ZLIB::ZLIB)
    target_compile_definitions(tattle_core
        PUBLIC TATTLE_HAS_TINYASR=1
        PRIVATE TATTLE_TINYASR_REVISION="${TINYASR_REVISION}"
    )
    qt_add_resources(tattle_core "tattle_tinyasr_assets"
        PREFIX "/tinyasr"
        BASE "${TINYASR_ASSET_DIR}"
        FILES
            "${TINYASR_ASSET_DIR}/silero_vad.onnx"
            "${TINYASR_ASSET_DIR}/tinylid.bin"
    )
endif()

find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(LIBARCHIVE QUIET IMPORTED_TARGET libarchive)
    if(LIBARCHIVE_FOUND)
        message(STATUS "Found libarchive ${LIBARCHIVE_VERSION}: enabling cleanup bundle ZIP extraction")
        target_compile_definitions(tattle_core PUBLIC TATTLE_HAS_LIBARCHIVE=1)
        target_link_libraries(tattle_core PRIVATE PkgConfig::LIBARCHIVE)
    else()
        message(STATUS "libarchive not found: cleanup bundle ZIP extraction disabled")
    endif()
endif()

if(GGML_VULKAN AND TARGET Vulkan::Vulkan)
    target_link_libraries(tattle_core PRIVATE Vulkan::Vulkan)
endif()

target_compile_definitions(tattle_core
    PRIVATE
        TATTLE_VERSION="${PROJECT_VERSION}"
)

qt_add_resources(tattle_core "tattle_core_assets"
    PREFIX "/qt/qml/Tattle/assets"
    BASE "${CMAKE_SOURCE_DIR}/assets"
    FILES
        ${CMAKE_SOURCE_DIR}/assets/chime_start.wav
        ${CMAKE_SOURCE_DIR}/assets/chime_stop.wav
        ${CMAKE_SOURCE_DIR}/assets/tattle_logo.svg
        ${CMAKE_SOURCE_DIR}/assets/tattle_logo_16.png
        ${CMAKE_SOURCE_DIR}/assets/tattle_logo_24.png
        ${CMAKE_SOURCE_DIR}/assets/tattle_logo_32.png
        ${CMAKE_SOURCE_DIR}/assets/tattle_logo_64.png
)
