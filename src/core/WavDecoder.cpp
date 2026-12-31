#include "WavDecoder.h"

#include <QDataStream>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#define MA_NO_DEVICE_IO
#define MA_NO_THREADING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

QByteArray WavDecoder::speechWav(const QByteArray& recording) {
    // AudioRecorder emits a fixed 44-byte WAV header, including when the device
    // only supports a different format. Leave other input containers alone.
    if (recording.size() < RecordingFormat::headerSize || !recording.startsWith("RIFF") ||
        recording.mid(8, 8) != "WAVEfmt " || recording.mid(36, 4) != "data") {
        return recording;
    }
    constexpr quint32 rate = DefaultTargetSampleRate;
    QDataStream header(recording);
    header.setByteOrder(QDataStream::LittleEndian);
    header.skipRawData(20);
    quint16 encoding = 0, channels = 0, bits = 0;
    quint32 sampleRate = 0;
    header >> encoding >> channels >> sampleRate;
    header.skipRawData(6);
    header >> bits;
    if (encoding == 1 && channels == 1 && sampleRate == rate && bits == 16) {
        return recording;
    }

    ma_decoder decoder;
    const auto config = ma_decoder_config_init(ma_format_s16, 1, rate);
    if (ma_decoder_init_memory(recording.constData(), recording.size(), &config, &decoder) != MA_SUCCESS) {
        return {};
    }
    ma_uint64 frames = 0;
    if (ma_decoder_get_length_in_pcm_frames(&decoder, &frames) != MA_SUCCESS || frames == 0 ||
        frames > static_cast<ma_uint64>(rate) * RecordingFormat::maxDuration.count() / 1000) {
        ma_decoder_uninit(&decoder);
        return {};
    }
    QByteArray output(RecordingFormat::headerSize + static_cast<qsizetype>(frames * 2), Qt::Uninitialized);
    ma_uint64 read = 0;
    const auto result =
        ma_decoder_read_pcm_frames(&decoder, output.data() + RecordingFormat::headerSize, frames, &read);
    ma_decoder_uninit(&decoder);
    if (result != MA_SUCCESS || read == 0) {
        return {};
    }

    const auto bytes = static_cast<quint32>(read * 2);
    output.resize(RecordingFormat::headerSize + bytes);
    RecordingFormat::writeHeader(output, bytes, rate, 1, 16, 1);
    return output;
}

/**
 * @brief Decodes a WAV audio payload into 32-bit floating-point mono PCM samples.
 *
 * Utilizes miniaudio for primary decoding and sample-rate conversion to the target
 * rate (default 16 kHz). Falls back to a manual RIFF parser for 16-bit PCM if
 * miniaudio cannot initialize the memory stream.
 *
 * @param wavData Input byte array containing RIFF/WAVE header and sample payload.
 * @param outPcmf32 Output vector receiving normalized [-1.0f, 1.0f] PCM samples.
 * @param targetSampleRate Target sampling rate in Hz (typically 16000 for speech recognition).
 * @return true if decoding succeeded and produced valid PCM frames; false otherwise.
 */
bool WavDecoder::decode(const QByteArray& wavData, std::vector<float>& outPcmf32, uint32_t targetSampleRate) {
    if (wavData.size() < 12 || targetSampleRate == 0) {
        return false;
    }

    const ma_decoder_config decoderConfig = ma_decoder_config_init(ma_format_f32, 1, targetSampleRate);
    ma_decoder decoder;

    if (ma_decoder_init_memory(wavData.constData(), static_cast<size_t>(wavData.size()), &decoderConfig, &decoder) ==
        MA_SUCCESS) {
        ma_uint64 frameCount = 0;
        if (ma_decoder_get_length_in_pcm_frames(&decoder, &frameCount) == MA_SUCCESS && frameCount > 0) {
            outPcmf32.resize(static_cast<size_t>(frameCount));
            ma_uint64 framesRead = 0;
            if (ma_decoder_read_pcm_frames(&decoder, outPcmf32.data(), frameCount, &framesRead) == MA_SUCCESS &&
                framesRead > 0) {
                outPcmf32.resize(static_cast<size_t>(framesRead));
                ma_decoder_uninit(&decoder);
                return true;
            }
        }
        ma_decoder_uninit(&decoder);
    }

    const char* data = wavData.constData();
    if (std::memcmp(data, "RIFF", 4) != 0 || std::memcmp(data + 8, "WAVE", 4) != 0) {
        return false;
    }

    int pos = 12;
    int dataOffset = -1;
    uint32_t dataBytes = 0;
    uint16_t audioFormat = 1;
    uint16_t numChannels = 1;
    uint32_t sampleRate = targetSampleRate;
    uint16_t bitsPerSample = 16;

    while (pos + 8 <= wavData.size()) {
        const char* chunkId = data + pos;
        uint32_t chunkSize = 0;
        std::memcpy(&chunkSize, data + pos + 4, 4);
        pos += 8;

        if (std::memcmp(chunkId, "fmt ", 4) == 0 && chunkSize >= 16 && pos + 16 <= wavData.size()) {
            std::memcpy(&audioFormat, data + pos, 2);
            std::memcpy(&numChannels, data + pos + 2, 2);
            std::memcpy(&sampleRate, data + pos + 4, 4);
            std::memcpy(&bitsPerSample, data + pos + 14, 2);
        } else if (std::memcmp(chunkId, "data", 4) == 0) {
            dataOffset = pos;
            dataBytes = std::min<uint32_t>(chunkSize, static_cast<uint32_t>(wavData.size() - pos));
            break;
        }

        pos += chunkSize + (chunkSize % 2);
    }

    if (dataOffset < 0 || dataBytes < sizeof(int16_t)) {
        if (wavData.size() > 44) {
            dataOffset = 44;
            dataBytes = static_cast<uint32_t>(wavData.size() - 44);
        } else {
            return false;
        }
    }

    if (numChannels == 0) {
        numChannels = 1;
    }

    const int bytesPerSample = bitsPerSample / 8;
    if (bytesPerSample <= 0) {
        return false;
    }

    const int totalSamples = static_cast<int>(dataBytes / bytesPerSample);
    const int frameCount = totalSamples / numChannels;
    if (frameCount <= 0) {
        return false;
    }

    std::vector<float> monoPcm(frameCount);
    const char* samplePtr = data + dataOffset;

    for (int f = 0; f < frameCount; ++f) {
        float sum = 0.0F;
        for (int ch = 0; ch < numChannels; ++ch) {
            const int sampleIdx = (f * numChannels + ch) * bytesPerSample;
            if (audioFormat == 3 && bitsPerSample == 32) {
                float val = 0.0F;
                std::memcpy(&val, samplePtr + sampleIdx, sizeof(float));
                sum += val;
            } else if (bitsPerSample == 32) {
                int32_t val = 0;
                std::memcpy(&val, samplePtr + sampleIdx, sizeof(int32_t));
                sum += static_cast<float>(val) / 2147483648.0F;
            } else if (bitsPerSample == 16) {
                int16_t val = 0;
                std::memcpy(&val, samplePtr + sampleIdx, sizeof(int16_t));
                sum += static_cast<float>(val) / 32768.0F;
            } else if (bitsPerSample == 8) {
                const auto val = static_cast<uint8_t>(samplePtr[sampleIdx]);
                sum += (static_cast<float>(val) - 128.0F) / 128.0F;
            }
        }
        monoPcm[f] = std::clamp(sum / static_cast<float>(numChannels), -1.0F, 1.0F);
    }

    if (sampleRate != targetSampleRate && sampleRate > 0) {
        const double ratio = static_cast<double>(sampleRate) / static_cast<double>(targetSampleRate);
        const int outSampleCount = static_cast<int>(static_cast<double>(frameCount) / ratio);
        outPcmf32.resize(outSampleCount);
        for (int i = 0; i < outSampleCount; ++i) {
            const double srcIdx = i * ratio;
            const int idx0 = static_cast<int>(srcIdx);
            const int idx1 = std::min(idx0 + 1, frameCount - 1);
            const auto frac = static_cast<float>(srcIdx - idx0);
            outPcmf32[i] = std::lerp(monoPcm[idx0], monoPcm[idx1], frac);
        }
    } else {
        outPcmf32 = std::move(monoPcm);
    }

    return !outPcmf32.empty();
}
