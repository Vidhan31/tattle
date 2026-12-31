#pragma once

#include "RecordingFormat.h"

#include <QByteArray>

#include <cstdint>
#include <vector>

class WavDecoder {
public:
    static constexpr uint32_t DefaultTargetSampleRate = RecordingFormat::sampleRate;

    WavDecoder() = delete;

    [[nodiscard]] static QByteArray speechWav(const QByteArray& recording);

    [[nodiscard]] static bool decode(const QByteArray& wavData, std::vector<float>& outPcmf32,
                                     uint32_t targetSampleRate = DefaultTargetSampleRate);
};
