#pragma once

#include "CleanupBpe.h"
#include "CleanupSafety.h"
#include "CleanupTypes.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace tattle::cleanup {

struct CleanupCancelToken {
    std::atomic<bool> cancelled {false};
    std::mutex mutex;
    std::function<void()> onTerminate;

    void setOnTerminate(std::function<void()> fn) {
        std::lock_guard<std::mutex> lock(mutex);
        onTerminate = std::move(fn);
    }

    void cancel() {
        cancelled.store(true, std::memory_order_release);
        std::lock_guard<std::mutex> lock(mutex);
        if (onTerminate) {
            onTerminate();
        }
    }
};

struct CleanupDocumentResult {
    bool ok = false;
    bool timedOut = false;
    bool cancelled = false;
    std::string text;
    std::string error;
    std::size_t restoredCount = 0;
    std::size_t foldedMatmuls = 0;
};

struct CleanupOptions {
    AsrProfile asr = AsrProfile::Qwen3;
    bool casual = false;
    ProtectedTerms protectedTerms;
    std::optional<std::chrono::steady_clock::time_point> deadline;
    std::shared_ptr<CleanupCancelToken> cancelToken;
};

class CleanupEngine {
public:
    virtual ~CleanupEngine() = default;

    [[nodiscard]] virtual bool isLoaded() const noexcept = 0;
    [[nodiscard]] virtual CleanupDocumentResult cleanText(std::string_view text, const CleanupOptions& opts) = 0;
    virtual void unload() = 0;
};

class OnnxCleanupEngine final : public CleanupEngine {
public:
    OnnxCleanupEngine();
    ~OnnxCleanupEngine() override;

    OnnxCleanupEngine(const OnnxCleanupEngine&) = delete;
    OnnxCleanupEngine& operator=(const OnnxCleanupEngine&) = delete;

    static bool isBackendCompiled() noexcept;

    bool load(const std::string& bundleDir, std::string& error, const NormalizeNfcFn& nfcNormalizer = {},
              int intraOpThreads = 4);
    void unload() override;

    [[nodiscard]] bool isLoaded() const noexcept override;
    [[nodiscard]] std::size_t foldedMatmuls() const noexcept { return m_foldedMatmuls; }
    [[nodiscard]] const CleanupConfig& config() const noexcept { return m_config; }

    [[nodiscard]] CleanupDocumentResult cleanText(std::string_view text, const CleanupOptions& opts) override;

    // Runs inference over raw words for parity testing.
    bool scoreWords(const std::vector<std::string>& words, AsrProfile asr, bool casual,
                    std::optional<std::chrono::steady_clock::time_point> deadline,
                    const std::shared_ptr<CleanupCancelToken>& cancelToken, std::vector<WordLogits>& out,
                    std::string& error, bool& timedOut, bool& cancelled);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    CleanupConfig m_config;
    CleanupBpe m_tokenizer;
    std::size_t m_foldedMatmuls = 0;
};

} // namespace tattle::cleanup
