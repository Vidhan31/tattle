#include "HistoryRepository.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

using namespace Qt::StringLiterals;

HistoryRepository::HistoryRepository(QString customFilePath, QObject* parent)
    : QObject(parent)
    , m_customFilePath(std::move(customFilePath)) { }

QString HistoryRepository::defaultHistoryFilePath() {
    const QString dirPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return dirPath + u"/history.json"_s;
}

void HistoryRepository::removeHistoryFile() {
    HistoryRepository repo;
    repo.clearHistory();
}

QString HistoryRepository::filePath() const {
    return effectiveFilePath();
}

void HistoryRepository::setFilePath(const QString& path) {
    m_customFilePath = path;
}

QString HistoryRepository::effectiveFilePath() const {
    return m_customFilePath.isEmpty() ? defaultHistoryFilePath() : m_customFilePath;
}

namespace {
constexpr auto ownerOnly = QFileDevice::ReadOwner | QFileDevice::WriteOwner;

QJsonDocument readHistory(const QString& path) {
    if (QFileInfo(path).isSymLink()) {
        return {};
    }
    QFile file(path);
    if (!file.exists()) {
        return QJsonDocument(QJsonArray {});
    }
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    file.setPermissions(ownerOnly);
    const auto data = file.readAll();
    return file.error() == QFileDevice::NoError ? QJsonDocument::fromJson(data) : QJsonDocument {};
}

QList<HistoryRecord> parseRecords(const QJsonArray& arr) {
    QList<HistoryRecord> records;
    records.reserve(arr.size());
    for (const auto val : arr) {
        if (!val.isObject()) {
            continue;
        }
        const QJsonObject obj = val.toObject();
        const QString text = obj.value(u"text"_s).toString();
        if (text.trimmed().isEmpty()) {
            continue;
        }
        QString id = obj.value(u"id"_s).toString();
        if (id.isEmpty()) {
            id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        }
        const QString tsStr = obj.value(u"timestamp"_s).toString();
        QDateTime ts = QDateTime::fromString(tsStr, Qt::ISODate);
        if (!ts.isValid()) {
            ts = QDateTime::currentDateTimeUtc();
        }
        records.append(HistoryRecord {.id = id, .timestamp = ts, .text = text});
    }

    return records;
}

bool prepareDirectory(const QString& path) {
    const auto dir = QFileInfo(path).absolutePath();
    if (QDir(dir).exists() && path != HistoryRepository::defaultHistoryFilePath()) {
        return true;
    }
    return QDir().mkpath(dir) && QFile::setPermissions(dir, ownerOnly | QFileDevice::ExeOwner);
}

bool writeHistory(const QString& path, const QList<HistoryRecord>& records) {
    if (QFileInfo(path).isSymLink()) {
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(ownerOnly)) {
        return false;
    }
    QJsonArray arr;
    for (const auto& rec : records) {
        QJsonObject obj;
        obj[u"id"_s] = rec.id.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : rec.id;
        obj[u"timestamp"_s] = rec.timestamp.isValid() ? rec.timestamp.toString(Qt::ISODate)
                                                      : QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        obj[u"text"_s] = rec.text;
        arr.append(obj);
    }
    const auto bytes = QJsonDocument(arr).toJson(QJsonDocument::Compact);
    return file.write(bytes) == bytes.size() && file.commit();
}
} // namespace

QList<HistoryRecord> HistoryRepository::loadRecords() const {
    return parseRecords(readHistory(effectiveFilePath()).array());
}

QString HistoryRepository::loadRecordsJson() const {
    const auto doc = readHistory(effectiveFilePath());
    return doc.isArray() ? QString::fromUtf8(doc.toJson(QJsonDocument::Compact)) : u"[]"_s;
}

bool HistoryRepository::appendRecord(const QString& text) {
    if (text.trimmed().isEmpty()) {
        return false;
    }
    const HistoryRecord record {
        .id = QUuid::createUuid().toString(QUuid::WithoutBraces),
        .timestamp = QDateTime::currentDateTimeUtc(),
        .text = text,
    };
    return appendRecord(record);
}

bool HistoryRepository::appendRecord(const HistoryRecord& record) {
    if (record.text.trimmed().isEmpty()) {
        return false;
    }

    const QString path = effectiveFilePath();
    QLockFile lock(path + u".lock"_s);
    if (!prepareDirectory(path) || !lock.tryLock()) {
        return false;
    }
    const auto doc = readHistory(path);
    if (!doc.isArray()) {
        return false;
    }
    auto records = parseRecords(doc.array());
    records.prepend(record);
    while (records.size() > kMaxHistoryRecords) {
        records.removeLast();
    }

    if (!writeHistory(path, records)) {
        return false;
    }
    lock.unlock();
    emit historyChanged();
    return true;
}

bool HistoryRepository::saveRecords(const QList<HistoryRecord>& records) {
    const QString path = effectiveFilePath();
    QLockFile lock(path + u".lock"_s);
    return prepareDirectory(path) && lock.tryLock() && writeHistory(path, records);
}

bool HistoryRepository::clearHistory() {
    const QString path = effectiveFilePath();
    if (QFileInfo(path).dir().exists()) {
        QLockFile lock(path + u".lock"_s);
        if (!lock.tryLock() || ((QFile::exists(path) || QFileInfo(path).isSymLink()) && !QFile::remove(path))) {
            return false;
        }
    }
    emit historyCleared();
    emit historyChanged();
    return true;
}
