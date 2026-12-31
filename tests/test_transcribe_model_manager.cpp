#include "ModelDownloader.h"
#include "SettingsManager.h"
#include "TranscribeModelManager.h"

#include <QFile>
#include <QHostAddress>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

#include <limits>

using namespace Qt::StringLiterals;

class TranscribeModelManagerTest : public QObject {
    Q_OBJECT

#ifdef TATTLE_HAS_TINYASR
    static constexpr int expectedModelCount = 14;
#else
    static constexpr int expectedModelCount = 11;
#endif

private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(u"TattleTest"_s);
        QCoreApplication::setApplicationName(u"TattleTest_ModelManager"_s);
        if (auto* inst = SettingsManager::instance()) {
            inst->setTranscribeSelectedModel(QString());
        }
        QSettings settings;
        settings.clear();
        settings.sync();
    }

    void cleanupTestCase() {
        if (auto* inst = SettingsManager::instance()) {
            inst->setTranscribeSelectedModel(QString());
        }
        QSettings settings;
        settings.clear();
        settings.sync();
        QStandardPaths::setTestModeEnabled(false);
    }

    void init() {
        if (auto* inst = SettingsManager::instance()) {
            inst->setTranscribeSelectedModel(u"whisper-base.en"_s);
        }
        QSettings settings;
        settings.clear();
        settings.sync();
    }

    void cleanup() {
        if (auto* inst = SettingsManager::instance()) {
            inst->setTranscribeSelectedModel(QString());
        }
        QSettings settings;
        settings.clear();
        settings.sync();
    }
    void testPresetsCountAndMetadata() {
        TranscribeModelManager manager;
        QCOMPARE(manager.modelCount(), expectedModelCount);

        for (const auto& item : manager.models()) {
            QVERIFY(!item.id.isEmpty());
            QVERIFY(!item.name.isEmpty());
            QVERIFY(!item.fileName.isEmpty());
            QCOMPARE(item.sha256.size(), 32);
            QVERIFY(!item.downloadUrl.contains(u"/resolve/main/"_s));
            if (item.id.startsWith(u"tinyasr-"_s)) {
                QVERIFY(item.fileName.endsWith(u".tzf.gz"_s));
                QVERIFY(item.downloadUrl.startsWith(u"https://raw.githubusercontent.com/dkaraush/tinyasr/"_s));
            } else {
                QVERIFY(item.fileName.endsWith(u".gguf"_s));
                QVERIFY(item.downloadUrl.startsWith(u"https://huggingface.co/"_s));
                if (item.id.startsWith(u"cohere-"_s)) {
                    QVERIFY(!item.englishOnly);
                }
            }
            QVERIFY(item.sizeBytes > 0);
            QVERIFY(!item.sizeFormatted.isEmpty());
            QVERIFY(!item.memoryFormatted.isEmpty());
            QVERIFY(!item.description.isEmpty());
        }

        const int tinyIdx = manager.findModelIndex(u"whisper-tiny.en"_s);
        QVERIFY(tinyIdx >= 0);

        const auto modelOpt = manager.model(u"whisper-tiny.en"_s);
        QVERIFY(modelOpt.has_value());
        QCOMPARE(modelOpt->id, u"whisper-tiny.en"_s);
        QCOMPARE(modelOpt->fileName, u"whisper-tiny.en-Q8_0.gguf"_s);

        const auto invalidOpt = manager.model(u"non_existent_model"_s);
        QVERIFY(!invalidOpt.has_value());
        QCOMPARE(manager.findModelIndex(u"non_existent_model"_s), -1);
    }

    void testCoherePresetsMetadataAndSha256() {
        TranscribeModelManager manager;

        const auto nano = manager.model(u"cohere-transcribe-2.0-nano"_s);
        QVERIFY(nano.has_value());
        QCOMPARE(nano->fileName, u"cohere-transcribe-2.0-nano-Q8_0.gguf"_s);
        QCOMPARE(nano->sizeBytes, qint64(527797280));
        QVERIFY(nano->downloadUrl.contains(u"/e964315c3683c5c767418452ccce0819f455ac11/"_s));
        QCOMPARE(nano->sha256,
                 QByteArray::fromHex("2afb16bce03e75f2c25aefc3dbc0eaba8734a98a6ddb3bba50147d6b6fcbcd89"));
        QVERIFY(!nano->englishOnly);

        const auto full = manager.model(u"cohere-transcribe-2.0"_s);
        QVERIFY(full.has_value());
        QCOMPARE(full->fileName, u"cohere-transcribe-2.0-Q8_0.gguf"_s);
        QCOMPARE(full->sizeBytes, qint64(2352361856));
        QVERIFY(full->sizeBytes > std::numeric_limits<int>::max());
        QVERIFY(full->downloadUrl.contains(u"/c5ee570b152bafdede71a08da15a10526d889209/"_s));
        QCOMPARE(full->sha256,
                 QByteArray::fromHex("5541edf296d1c2eac72aa299d653ad750dc1161c8986e1a3df560c3f1507d9ca"));
        QVERIFY(!full->englishOnly);
    }

    void testModelDownloaderBasics() {
        ModelDownloader downloader;
        QVERIFY(!downloader.isDownloadingAny());
        QVERIFY(downloader.downloadingModelId().isEmpty());
        QCOMPARE(downloader.downloadProgress(), 0.0);
        QCOMPARE(downloader.downloadBytesReceived(), 0);
        QCOMPARE(downloader.downloadTotalBytes(), 0);
        QVERIFY(downloader.downloadSpeedFormatted().isEmpty());
        QVERIFY(downloader.downloadBytesFormatted().isEmpty());

        downloader.cancelDownload(u"non_existent"_s);
        QVERIFY(!downloader.isDownloadingAny());

        QCOMPARE(ModelDownloader::formatBytes(0), u"0 B"_s);
        QCOMPARE(ModelDownloader::formatBytes(512), u"512 B"_s);
        QCOMPARE(ModelDownloader::formatBytes(1024), u"1.0 KiB"_s);
        QCOMPARE(ModelDownloader::formatBytes(1024 * 1024), u"1.0 MiB"_s);
        QCOMPARE(ModelDownloader::formatBytes(1024LL * 1024LL * 1024LL), u"1.00 GiB"_s);
    }

    void testDownloadVerifiesContentBeforeReplacingModel_data() {
        QTest::addColumn<QByteArray>("response");
        QTest::addColumn<QByteArray>("digest");
        QTest::addColumn<bool>("success");
        QTest::addColumn<QByteArray>("installed");
        const auto hash = QByteArray::fromHex("2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824");
        QTest::newRow("matching digest") << QByteArray("hello") << hash << true << QByteArray("hello");
        QTest::newRow("same size with wrong digest")
            << QByteArray("jello") << hash << false << QByteArray("previous model");
        QTest::newRow("size larger than expected")
            << QByteArray("hello!") << hash << false << QByteArray("previous model");
        QTest::newRow("size smaller than expected")
            << QByteArray("hell") << hash << false << QByteArray("previous model");
    }

    void testMissingDigestCannotStartDownload() {
        QTemporaryDir dir;
        ModelDownloader downloader;
        QVERIFY(!downloader.startDownload(u"model"_s, u"Model"_s, u"https://example.invalid/model"_s,
                                          dir.filePath(u"model.gguf"_s), 5, {}));
        QVERIFY(!downloader.isDownloadingAny());
        QVERIFY(downloader.lastError().contains(u"SHA-256"_s));
    }

    void testDownloadVerifiesContentBeforeReplacingModel() {
        QFETCH(QByteArray, response);
        QFETCH(QByteArray, digest);
        QFETCH(bool, success);
        QFETCH(QByteArray, installed);

        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString destination = directory.filePath(digest.isEmpty() ? u"model.gguf"_s : u"model.tzf.gz"_s);
        {
            QFile previous(destination);
            QVERIFY(previous.open(QIODevice::WriteOnly));
            QCOMPARE(previous.write("previous model"), 14);
        }

        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        connect(&server, &QTcpServer::newConnection, &server, [&]() {
            auto* socket = server.nextPendingConnection();
            socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(response.size()) +
                          "\r\nConnection: close\r\n\r\n" + response);
            socket->disconnectFromHost();
        });

        ModelDownloader downloader;
        QSignalSpy finished(&downloader, &ModelDownloader::downloadFinished);
        QVERIFY(downloader.startDownload(u"test-model"_s, u"Test model"_s,
                                         u"http://127.0.0.1:%1/model"_s.arg(server.serverPort()), destination, 5,
                                         digest));
        QTRY_COMPARE(finished.count(), 1);
        QCOMPARE(finished.first().at(1).toBool(), success);
        QFile file(destination);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), installed);
        QVERIFY(!QFile::exists(destination + u".part"_s));
    }

    void testCustomDirectoryAndScanning() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        TranscribeModelManager manager;
        manager.setModelsDirectory(tempDir.path());
        QCOMPARE(manager.modelsDirectory(), tempDir.path());

        QVERIFY(!manager.isModelInstalled(u"whisper-tiny.en"_s));

        const QString filePath = tempDir.path() + u"/whisper-tiny.en-Q8_0.gguf"_s;
        {
            QFile file(filePath);
            QVERIFY(file.open(QIODevice::WriteOnly));
            constexpr quint32 kGgufMagic = 0x46554747;
            file.write(reinterpret_cast<const char*>(&kGgufMagic), sizeof(kGgufMagic));
            file.write("dummy_gguf_content_bytes");
            file.close();
        }

        QSignalSpy statusSpy(&manager, &TranscribeModelManager::modelStatusChanged);
        QSignalSpy dataSpy(&manager, &QAbstractItemModel::dataChanged);
        manager.scanInstalledModels();

        QVERIFY(manager.isModelInstalled(u"whisper-tiny.en"_s));
        QCOMPARE(manager.getModelPath(u"whisper-tiny.en"_s), filePath);
        QVERIFY(statusSpy.count() >= 1);
        QVERIFY(dataSpy.count() >= 1);
    }

    void testModelSelection() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        TranscribeModelManager manager;
        manager.setModelsDirectory(tempDir.path());

        const QString tinyPath = tempDir.path() + u"/whisper-tiny.en-Q8_0.gguf"_s;
        const QString basePath = tempDir.path() + u"/whisper-base.en-Q8_0.gguf"_s;
        {
            QFile file(tinyPath);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("dummy_tiny_data");
            file.close();
        }
        {
            QFile file(basePath);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("dummy_base_data");
            file.close();
        }
        manager.scanInstalledModels();
        QVERIFY(manager.isModelInstalled(u"whisper-tiny.en"_s));
        QVERIFY(manager.isModelInstalled(u"whisper-base.en"_s));

        QCOMPARE(manager.selectedModelId(), u"whisper-base.en"_s);

        QSignalSpy selectSpy(&manager, &TranscribeModelManager::selectedModelChanged);
        manager.setSelectedModelId(u"whisper-tiny.en"_s);

        QCOMPARE(manager.selectedModelId(), u"whisper-tiny.en"_s);
        QCOMPARE(manager.selectedModelPath(), tinyPath);
        QVERIFY(manager.isSelectedModelInstalled());
        QCOMPARE(selectSpy.count(), 1);
    }

    void testModelDeletion() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        TranscribeModelManager manager;
        manager.setModelsDirectory(tempDir.path());

        const QString filePath = tempDir.path() + u"/whisper-tiny.en-Q8_0.gguf"_s;
        {
            QFile file(filePath);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("dummy");
            file.close();
        }

        manager.scanInstalledModels();
        QVERIFY(manager.isModelInstalled(u"whisper-tiny.en"_s));

        QSignalSpy statusSpy(&manager, &TranscribeModelManager::modelStatusChanged);
        const bool deleted = manager.deleteModel(u"whisper-tiny.en"_s);

        QVERIFY(deleted);
        QVERIFY(!QFile::exists(filePath));
        QVERIFY(!manager.isModelInstalled(u"whisper-tiny.en"_s));
        QCOMPARE(statusSpy.count(), 1);
    }

    void testOrphanPartFileCleanup() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        const QString partFile = tempDir.path() + u"/whisper-base.en-Q8_0.gguf.part"_s;
        {
            QFile file(partFile);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("incomplete_chunk");
            file.close();
        }
        QVERIFY(QFile::exists(partFile));
        const QString unrelated = tempDir.filePath(u"other-download.part"_s);
        QVERIFY(QFile::copy(partFile, unrelated));

        TranscribeModelManager manager;
        manager.setModelsDirectory(tempDir.path());

        QVERIFY(!QFile::exists(partFile));
        QVERIFY(QFile::exists(unrelated));
    }

    void testQAbstractListModelInterface() {
        TranscribeModelManager manager;
        QCOMPARE(manager.rowCount(), expectedModelCount);

        const QModelIndex firstIndex = manager.index(0);
        QVERIFY(firstIndex.isValid());
        QCOMPARE(manager.data(firstIndex, TranscribeModelManager::IdRole).toString(), u"whisper-tiny.en"_s);
        QCOMPARE(manager.data(firstIndex, TranscribeModelManager::FileNameRole).toString(), u"whisper-tiny.en-Q8_0.gguf"_s);
        QCOMPARE(manager.data(firstIndex, TranscribeModelManager::CanDeleteRole).toBool(), false);

        const auto roles = manager.roleNames();
        QCOMPARE(roles.value(TranscribeModelManager::IdRole), "modelId");
        QCOMPARE(roles.value(TranscribeModelManager::NameRole), "name");
        QCOMPARE(roles.value(TranscribeModelManager::FileNameRole), "fileName");
        QCOMPARE(roles.value(TranscribeModelManager::DownloadUrlRole), "downloadUrl");
        QCOMPARE(roles.value(TranscribeModelManager::SizeBytesRole), "sizeBytes");
        QCOMPARE(roles.value(TranscribeModelManager::SizeFormattedRole), "sizeFormatted");
        QCOMPARE(roles.value(TranscribeModelManager::IsInstalledRole), "isInstalled");
        QCOMPARE(roles.value(TranscribeModelManager::IsSelectedRole), "isSelected");
        QCOMPARE(roles.value(TranscribeModelManager::IsDownloadingRole), "isDownloading");
    }

    void testFormatBytes() {
        QCOMPARE(TranscribeModelManager::formatBytes(0), u"0 B"_s);
        QCOMPARE(TranscribeModelManager::formatBytes(512), u"512 B"_s);
        QCOMPARE(TranscribeModelManager::formatBytes(1024), u"1.0 KiB"_s);
        QCOMPARE(TranscribeModelManager::formatBytes(1024 * 1024), u"1.0 MiB"_s);
        QCOMPARE(TranscribeModelManager::formatBytes(1024LL * 1024LL * 1024LL), u"1.00 GiB"_s);
    }

    void testDownloadSelectsWhenCurrentNotInstalled() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        auto downloader = std::make_unique<ModelDownloader>();
        auto* downloaderPtr = downloader.get();

        TranscribeModelManager manager(std::move(downloader));
        manager.setModelsDirectory(tempDir.path());

        QCOMPARE(manager.selectedModelId(), u"whisper-base.en"_s);
        QVERIFY(!manager.isSelectedModelInstalled());

        const QString tinyPath = tempDir.path() + u"/whisper-tiny.en-Q8_0.gguf"_s;
        {
            QFile file(tinyPath);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("dummy_data");
            file.close();
        }

        emit downloaderPtr->downloadFinished(u"whisper-tiny.en"_s, true, QString());

        QCOMPARE(manager.selectedModelId(), u"whisper-tiny.en"_s);
        QVERIFY(manager.isSelectedModelInstalled());
    }
};

QTEST_GUILESS_MAIN(TranscribeModelManagerTest)
#include "test_transcribe_model_manager.moc"
