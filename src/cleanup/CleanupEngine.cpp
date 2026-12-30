#include "CleanupEngine.h"

#include "CleanupAtoms.h"
#include "CleanupDecoder.h"
#include "CleanupItn.h"
#include "OnnxWeightFolder.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>

#ifdef TATTLE_HAS_ONNXRUNTIME
#include <onnxruntime_c_api.h>
#endif

namespace tattle::cleanup {

#ifdef TATTLE_HAS_ONNXRUNTIME
namespace {

bool readTextFile(const std::filesystem::path& path, std::string& out, std::string& error) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        error = "failed to open " + path.string();
        return false;
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    if (ifs.bad()) {
        error = "failed to read " + path.string();
        return false;
    }
    out = ss.str();
    return true;
}

bool readBinaryFile(const std::filesystem::path& path, std::vector<std::uint8_t>& out, std::string& error) {
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs) {
        error = "failed to open " + path.string();
        return false;
    }
    const auto end = ifs.tellg();
    if (end <= 0) {
        error = "empty or unreadable file " + path.string();
        return false;
    }
    out.resize(static_cast<std::size_t>(end));
    ifs.seekg(0, std::ios::beg);
    if (!ifs.read(reinterpret_cast<char*>(out.data()), end)) {
        error = "failed to read " + path.string();
        out.clear();
        return false;
    }
    return true;
}

} // namespace
#endif

#ifdef TATTLE_HAS_ONNXRUNTIME
struct OnnxCleanupEngine::Impl {
    const OrtApi* api = nullptr;
    OrtEnv* env = nullptr;
    OrtSession* session = nullptr;
    OrtMemoryInfo* memInfo = nullptr;
    std::vector<std::string> inputNames;
    bool hasAttentionMask = false;
    std::size_t inputIdsSlot = 0;
    std::size_t attentionMaskSlot = 0;
    std::mutex runOptsMutex;
    OrtRunOptions* activeRunOpts = nullptr;

    ~Impl() { reset(); }

    void reset() {
        if (!api) {
            return;
        }
        {
            std::lock_guard<std::mutex> lock(runOptsMutex);
            activeRunOpts = nullptr;
        }
        if (session) {
            api->ReleaseSession(session);
            session = nullptr;
        }
        if (memInfo) {
            api->ReleaseMemoryInfo(memInfo);
            memInfo = nullptr;
        }
        if (env) {
            api->ReleaseEnv(env);
            env = nullptr;
        }
        inputNames.clear();
        hasAttentionMask = false;
    }

    bool checkStatus(OrtStatus* status, std::string& error) const {
        if (!status) {
            return true;
        }
        const char* msg = api->GetErrorMessage(status);
        error = msg ? msg : "ONNX Runtime error";
        api->ReleaseStatus(status);
        return false;
    }
};

#else

struct OnnxCleanupEngine::Impl {
    bool loaded = false;
};

#endif

OnnxCleanupEngine::OnnxCleanupEngine() = default;
OnnxCleanupEngine::~OnnxCleanupEngine() {
    unload();
}

bool OnnxCleanupEngine::isBackendCompiled() noexcept {
#ifdef TATTLE_HAS_ONNXRUNTIME
    return true;
#else
    return false;
#endif
}

bool OnnxCleanupEngine::isLoaded() const noexcept {
#ifdef TATTLE_HAS_ONNXRUNTIME
    return m_impl && m_impl->session != nullptr;
#else
    return false;
#endif
}

void OnnxCleanupEngine::unload() {
    m_impl.reset();
    m_foldedMatmuls = 0;
}

bool OnnxCleanupEngine::load(const std::string& bundleDir, std::string& error, NormalizeNfcFn nfcNormalizer,
                             int intraOpThreads) {
    unload();
#ifndef TATTLE_HAS_ONNXRUNTIME
    (void)bundleDir;
    (void)nfcNormalizer;
    (void)intraOpThreads;
    error = "local cleanup ONNX Runtime backend is not compiled into this build";
    return false;
#else
    const std::filesystem::path dir(bundleDir);
    std::string runtimeJson;
    std::string tokenizerJson;
    if (!readTextFile(dir / "runtime.json", runtimeJson, error) ||
        !readTextFile(dir / "tokenizer.json", tokenizerJson, error)) {
        return false;
    }

    CleanupConfig cfg;
    if (!CleanupConfig::parse(runtimeJson, cfg, error)) {
        return false;
    }

    CleanupBpe tok;
    if (!CleanupBpe::fromJson(tokenizerJson, tok, error, std::move(nfcNormalizer))) {
        return false;
    }

    if (cfg.prefixTokens) {
        for (const char* special :
             {"<asr:qwen3>", "<asr:parakeet>", "<asr:apple>", "<style:prose>", "<style:casual>"}) {
            if (!tok.prefixId(special).has_value()) {
                error = std::string("cleanup tokenizer lacks special token ") + special;
                return false;
            }
        }
    }

    std::vector<std::uint8_t> rawModel;
    if (!readBinaryFile(dir / "cleanup_tagger_v3.int8.onnx", rawModel, error)) {
        return false;
    }

    OnnxFoldResult folded;
    if (!foldDynamicQuantizedMatmuls(rawModel, cfg.expectedFoldedMatmuls, folded, error)) {
        return false;
    }
    rawModel.clear();
    rawModel.shrink_to_fit();

    auto idsIt = std::ranges::find(folded.inputs, "input_ids");
    if (idsIt == folded.inputs.end()) {
        error = "cleanup ONNX model has no input_ids input";
        return false;
    }
    const auto maskIt = std::ranges::find(folded.inputs, "attention_mask");
    const bool hasMask = (maskIt != folded.inputs.end());
    const std::size_t expectedInputs = 1U + (hasMask ? 1U : 0U);
    if (folded.inputs.size() != expectedInputs) {
        error = "cleanup ONNX model declares unexpected inputs";
        return false;
    }
    for (const char* outName : kOutputTensorNames) {
        if (std::ranges::find(folded.outputs, outName) == folded.outputs.end()) {
            error = std::string("cleanup ONNX model is missing output ") + outName;
            return false;
        }
    }

    auto impl = std::make_unique<Impl>();
    impl->api = OrtGetApiBase()->GetApi(ORT_API_VERSION);
    if (!impl->api) {
        error = "failed to acquire ONNX Runtime C API";
        return false;
    }
    if (!impl->checkStatus(impl->api->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "tattle_cleanup", &impl->env), error)) {
        return false;
    }
    if (!impl->checkStatus(impl->api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &impl->memInfo),
                           error)) {
        return false;
    }

    OrtSessionOptions* opts = nullptr;
    if (!impl->checkStatus(impl->api->CreateSessionOptions(&opts), error)) {
        return false;
    }
    const int threads = std::clamp(intraOpThreads, 1, 4);
    const bool optsOk =
        impl->checkStatus(impl->api->SetIntraOpNumThreads(opts, threads), error) &&
        impl->checkStatus(impl->api->SetInterOpNumThreads(opts, 1), error) &&
        impl->checkStatus(impl->api->SetSessionExecutionMode(opts, ORT_SEQUENTIAL), error) &&
        impl->checkStatus(impl->api->SetSessionGraphOptimizationLevel(opts, ORT_ENABLE_BASIC), error) &&
        impl->checkStatus(impl->api->AddSessionConfigEntry(opts, "session.intra_op.allow_spinning", "0"), error);
    if (!optsOk) {
        impl->api->ReleaseSessionOptions(opts);
        return false;
    }

    const bool created =
        impl->checkStatus(impl->api->CreateSessionFromArray(impl->env, folded.modelBytes.data(),
                                                            folded.modelBytes.size(), opts, &impl->session),
                          error);
    impl->api->ReleaseSessionOptions(opts);
    folded.modelBytes.clear();
    folded.modelBytes.shrink_to_fit();
    if (!created) {
        return false;
    }

    impl->inputNames = folded.inputs;
    impl->hasAttentionMask = hasMask;
    impl->inputIdsSlot = static_cast<std::size_t>(idsIt - folded.inputs.begin());
    impl->attentionMaskSlot = hasMask ? static_cast<std::size_t>(maskIt - folded.inputs.begin()) : 0;

    m_impl = std::move(impl);
    m_config = std::move(cfg);
    m_tokenizer = std::move(tok);
    m_foldedMatmuls = folded.foldedMatmuls;

    // Warm up and verify the rewritten graph detects a known filler without dropping a protected token.
    CleanupOptions warmOpts;
    warmOpts.asr = AsrProfile::Qwen3;
    const auto warmupRes = cleanText("We can, uh, ship today.", warmOpts);
    if (!warmupRes.ok || warmupRes.text == "We can, uh, ship today.") {
        error = warmupRes.ok ? "cleanup readiness check failed: model did not remove filler"
                             : ("cleanup warmup failed: " + warmupRes.error);
        unload();
        return false;
    }
    warmOpts.protectedTerms = ProtectedTerms({"useState"});
    const auto guardRes = cleanText("Keep useState and --no-verify unchanged.", warmOpts);
    if (!guardRes.ok || guardRes.text != "Keep useState and --no-verify unchanged.") {
        error = guardRes.ok ? "cleanup readiness check failed: protected token was modified"
                            : ("cleanup readiness guard failed: " + guardRes.error);
        unload();
        return false;
    }
    return true;
#endif
}

bool OnnxCleanupEngine::scoreWords(const std::vector<std::string>& words, AsrProfile asr, bool casual,
                                   std::optional<std::chrono::steady_clock::time_point> deadline,
                                   const std::shared_ptr<CleanupCancelToken>& cancelToken, std::vector<WordLogits>& out,
                                   std::string& error, bool& timedOut, bool& cancelled) {
    timedOut = false;
    cancelled = false;
    out.clear();
    if (words.empty()) {
        return true;
    }
#ifndef TATTLE_HAS_ONNXRUNTIME
    (void)asr;
    (void)casual;
    (void)deadline;
    (void)cancelToken;
    error = "local cleanup ONNX Runtime backend is not compiled into this build";
    return false;
#else
    if (!isLoaded()) {
        error = "cleanup model is not loaded";
        return false;
    }

    std::vector<std::int32_t> prefix;
    if (m_config.prefixTokens) {
        const std::string asrTok = std::string("<asr:") + asrProfileName(asr) + ">";
        const std::string styleTok = casual ? "<style:casual>" : "<style:prose>";
        const auto aId = m_tokenizer.prefixId(asrTok);
        const auto sId = m_tokenizer.prefixId(styleTok);
        if (!aId || !sId) {
            error = "cleanup tokenizer lacks required prefix tokens";
            return false;
        }
        prefix = {*aId, *sId};
    }

    const std::size_t maxLen = std::min(m_config.maxSeqLen, kLinuxMaxSeqLen);
    const auto windows = m_tokenizer.overlapping(words, maxLen, prefix, kWindowOverlap);

    out.assign(words.size(), WordLogits {});
    std::vector<std::size_t> margins(words.size(), 0);

    std::vector<const char*> inNames(m_impl->inputNames.size());
    for (std::size_t i = 0; i < m_impl->inputNames.size(); ++i) {
        inNames[i] = m_impl->inputNames[i].c_str();
    }

    for (const BpeWindow& win : windows) {
        if (cancelToken && cancelToken->cancelled.load(std::memory_order_acquire)) {
            cancelled = true;
            error = "cleanup cancelled";
            return false;
        }
        if (deadline && std::chrono::steady_clock::now() >= *deadline) {
            timedOut = true;
            error = "cleanup deadline expired";
            return false;
        }

        const auto seqLen = static_cast<std::int64_t>(win.inputIds.size());
        const std::array<std::int64_t, 2> shape = {1, seqLen};
        std::vector<std::int64_t> ids64(win.inputIds.begin(), win.inputIds.end());
        std::vector<std::int64_t> mask64(win.inputIds.size(), 1);

        OrtValue* idsTensor = nullptr;
        OrtValue* maskTensor = nullptr;
        if (!m_impl->checkStatus(m_impl->api->CreateTensorWithDataAsOrtValue(
                                     m_impl->memInfo, ids64.data(), ids64.size() * sizeof(std::int64_t), shape.data(),
                                     shape.size(), ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64, &idsTensor),
                                 error)) {
            return false;
        }
        if (m_impl->hasAttentionMask) {
            if (!m_impl->checkStatus(m_impl->api->CreateTensorWithDataAsOrtValue(
                                         m_impl->memInfo, mask64.data(), mask64.size() * sizeof(std::int64_t),
                                         shape.data(), shape.size(), ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64, &maskTensor),
                                     error)) {
                m_impl->api->ReleaseValue(idsTensor);
                return false;
            }
        }

        std::vector<OrtValue*> inValues(m_impl->inputNames.size(), nullptr);
        inValues[m_impl->inputIdsSlot] = idsTensor;
        if (m_impl->hasAttentionMask) {
            inValues[m_impl->attentionMaskSlot] = maskTensor;
        }

        OrtRunOptions* runOpts = nullptr;
        if (!m_impl->checkStatus(m_impl->api->CreateRunOptions(&runOpts), error)) {
            m_impl->api->ReleaseValue(idsTensor);
            if (maskTensor) {
                m_impl->api->ReleaseValue(maskTensor);
            }
            return false;
        }

        {
            std::lock_guard<std::mutex> lock(m_impl->runOptsMutex);
            m_impl->activeRunOpts = runOpts;
        }
        if (cancelToken) {
            cancelToken->setOnTerminate([impl = m_impl.get()]() {
                std::lock_guard<std::mutex> lock(impl->runOptsMutex);
                if (impl->activeRunOpts && impl->api) {
                    if (OrtStatus* st = impl->api->RunOptionsSetTerminate(impl->activeRunOpts)) {
                        impl->api->ReleaseStatus(st);
                    }
                }
            });
            if (cancelToken->cancelled.load(std::memory_order_acquire)) {
                if (OrtStatus* st = m_impl->api->RunOptionsSetTerminate(runOpts)) {
                    m_impl->api->ReleaseStatus(st);
                }
            }
        }

        std::array<OrtValue*, 5> outValues {};
        const bool ok = m_impl->checkStatus(m_impl->api->Run(m_impl->session, runOpts, inNames.data(), inValues.data(),
                                                             inValues.size(), kOutputTensorNames.data(),
                                                             kOutputTensorNames.size(), outValues.data()),
                                            error);

        {
            std::lock_guard<std::mutex> lock(m_impl->runOptsMutex);
            m_impl->activeRunOpts = nullptr;
        }
        if (cancelToken) {
            cancelToken->setOnTerminate(nullptr);
        }
        m_impl->api->ReleaseRunOptions(runOpts);
        m_impl->api->ReleaseValue(idsTensor);
        if (maskTensor) {
            m_impl->api->ReleaseValue(maskTensor);
        }

        if (!ok) {
            for (OrtValue* v : outValues) {
                if (v) {
                    m_impl->api->ReleaseValue(v);
                }
            }
            if (cancelToken && cancelToken->cancelled.load(std::memory_order_acquire)) {
                cancelled = true;
            } else if (deadline && std::chrono::steady_clock::now() >= *deadline) {
                timedOut = true;
            }
            return false;
        }

        std::array<std::vector<float>, 5> heads;
        bool shapesValid = true;
        for (std::size_t h = 0; h < 5; ++h) {
            OrtTensorTypeAndShapeInfo* info = nullptr;
            if (!m_impl->checkStatus(m_impl->api->GetTensorTypeAndShape(outValues[h], &info), error)) {
                shapesValid = false;
                break;
            }
            std::size_t dimCount = 0;
            if (!m_impl->checkStatus(m_impl->api->GetDimensionsCount(info, &dimCount), error)) {
                m_impl->api->ReleaseTensorTypeAndShapeInfo(info);
                shapesValid = false;
                break;
            }
            std::vector<std::int64_t> dims(dimCount, 0);
            if (!m_impl->checkStatus(m_impl->api->GetDimensions(info, dims.data(), dimCount), error)) {
                m_impl->api->ReleaseTensorTypeAndShapeInfo(info);
                shapesValid = false;
                break;
            }
            m_impl->api->ReleaseTensorTypeAndShapeInfo(info);
            if (dimCount != 3 || dims[0] != 1 || dims[1] != seqLen ||
                dims[2] != static_cast<std::int64_t>(kOutputWidths[h])) {
                error = "cleanup ONNX output shape must be [1, T, width]";
                shapesValid = false;
                break;
            }
            float* ptr = nullptr;
            if (!m_impl->checkStatus(m_impl->api->GetTensorMutableData(outValues[h], reinterpret_cast<void**>(&ptr)),
                                     error) ||
                !ptr) {
                shapesValid = false;
                break;
            }
            const std::size_t count = win.inputIds.size() * kOutputWidths[h];
            heads[h].assign(ptr, ptr + count);
        }
        for (OrtValue* v : outValues) {
            if (v) {
                m_impl->api->ReleaseValue(v);
            }
        }
        if (!shapesValid) {
            return false;
        }

        if (deadline && std::chrono::steady_clock::now() >= *deadline) {
            timedOut = true;
            error = "cleanup deadline expired";
            return false;
        }

        std::vector<WordLogits> tokenLogits;
        if (!WordLogits::fromHeads(heads, win.inputIds.size(), tokenLogits, error)) {
            return false;
        }
        const std::size_t localCount = win.firstTokenPos.size();
        for (std::size_t local = 0; local < localCount; ++local) {
            const std::size_t wordIdx = win.wordStart + local;
            const std::size_t margin = std::min(local, localCount - 1 - local) + 1;
            if (margin > margins[wordIdx]) {
                out[wordIdx] = tokenLogits[win.firstTokenPos[local]];
                margins[wordIdx] = margin;
            }
        }
    }

    for (std::size_t m : margins) {
        if (m == 0) {
            error = "cleanup v3 missing atom scores";
            return false;
        }
    }
    return true;
#endif
}

CleanupDocumentResult OnnxCleanupEngine::cleanText(std::string_view text, const CleanupOptions& opts) {
    CleanupDocumentResult result;
    result.foldedMatmuls = m_foldedMatmuls;
    if (text.empty()) {
        result.ok = true;
        return result;
    }

    std::string combined;
    combined.reserve(text.size());

    std::size_t pos = 0;
    while (pos <= text.size()) {
        const std::size_t nl = text.find('\n', pos);
        const bool hasNl = (nl != std::string_view::npos);
        std::string_view line = hasNl ? text.substr(pos, nl - pos) : text.substr(pos);
        bool hasCr = false;
        if (hasNl && !line.empty() && line.back() == '\r') {
            hasCr = true;
            line.remove_suffix(1);
        }

        const Atoms atoms = Atoms::tokenize(line);
        if (atoms.items.empty()) {
            combined.append(line);
        } else {
            std::vector<WordLogits> logits;
            if (!scoreWords(atoms.modelWords(), opts.asr, opts.casual, opts.deadline, opts.cancelToken, logits,
                            result.error, result.timedOut, result.cancelled)) {
                return result;
            }
            LineDecodeResult decoded;
            if (!decodeLine(atoms, logits, m_config, opts.asr, opts.protectedTerms, decoded, result.error)) {
                return result;
            }
            result.restoredCount += decoded.restoredCount;
            combined.append(decoded.text);
        }

        if (!hasNl) {
            break;
        }
        if (hasCr) {
            combined.push_back('\r');
        }
        combined.push_back('\n');
        pos = nl + 1;
    }

    result.text = itn::finishPostProcess(combined, &opts.protectedTerms);
    result.ok = true;
    return result;
}

} // namespace tattle::cleanup
