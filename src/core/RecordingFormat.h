#pragma once

#include <QByteArray>
#include <QDataStream>
#include <QIODevice>

#include <chrono>

namespace RecordingFormat {

inline constexpr std::chrono::milliseconds maxDuration = std::chrono::minutes(5);
inline constexpr quint32 sampleRate = 16000;
inline constexpr qsizetype headerSize = 44;

inline void writeHeader(QByteArray& wav, quint32 bytes, quint32 rate, quint16 channels, quint16 bits,
                        quint16 encoding) {
    const quint16 blockAlign = channels * (bits / 8);
    QDataStream stream(&wav, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.writeRawData("RIFF", 4);
    stream << quint32(36 + bytes);
    stream.writeRawData("WAVEfmt ", 8);
    stream << quint32(16) << encoding << channels << rate << quint32(rate * blockAlign) << blockAlign << bits;
    stream.writeRawData("data", 4);
    stream << bytes;
}

} // namespace RecordingFormat
