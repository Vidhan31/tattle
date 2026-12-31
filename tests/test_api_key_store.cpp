#include "ApiKeyStore.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QSettings>
#include <QSignalSpy>
#include <QTest>
#include <QUuid>
#include <qt6keychain/keychain.h>

using namespace Qt::StringLiterals;

class TestApiKeyStore : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QCoreApplication::setOrganizationName(u"QTranscribeTestStore"_s);
        QCoreApplication::setApplicationName(u"QTranscribeTestStore"_s);
    }

    void cleanup() {
        QSettings settings;
        settings.clear();
        settings.sync();
    }

    void testDefaultState() {
        ApiKeyStore store;
        QVERIFY(store.apiKey().isEmpty());
        QVERIFY(!store.apiKeySet());
        QVERIFY(!store.isLoading());
        QCOMPARE(store.keychainService(), u"Tattle"_s);
        QCOMPARE(store.keychainKey(), u"groq_api_key"_s);
        QCOMPARE(store.settingsKey(), u"Cloud/Providers/Groq/ApiKey"_s);
    }

    void testSetAndGetApiKeyWithTrimming() {
        ApiKeyStore store;
        store.setStorageKeys(u"TestService"_s, u"test_key"_s, u"Test/ApiKey"_s);

        QSignalSpy keySpy(&store, &ApiKeyStore::apiKeyChanged);
        QSignalSpy setSpy(&store, &ApiKeyStore::apiKeySetChanged);

        store.setApiKey(u"   gsk_test_token_123   "_s);

        QCOMPARE(store.apiKey(), u"gsk_test_token_123"_s);
        QVERIFY(store.apiKeySet());
        QCOMPARE(keySpy.count(), 1);
        QCOMPARE(setSpy.count(), 1);

        // Setting same trimmed value is a no-op
        store.setApiKey(u"gsk_test_token_123"_s);
        QCOMPARE(keySpy.count(), 1);
        QCOMPARE(setSpy.count(), 1);

        // Clearing the key
        store.setApiKey(u""_s);
        QVERIFY(store.apiKey().isEmpty());
        QVERIFY(!store.apiKeySet());
        QCOMPARE(keySpy.count(), 2);
        QCOMPARE(setSpy.count(), 2);
    }

    void testSettingsFallbackAndLegacyMigration() {
        // Populate legacy key in QSettings
        {
            QSettings settings;
            settings.setValue(u"Groq/ApiKey"_s, u"gsk_legacy_migrated_key"_s);
            settings.sync();
        }

        ApiKeyStore store;
        store.setStorageKeys(u"TattleIsolatedTestSvc"_s, u"unused_nonexistent_key_9999"_s,
                             u"Cloud/Providers/Groq/ApiKey"_s);

        // Ensure key load happens
        store.ensureApiKeyLoaded();

        // Give event loop a turn for fallback execution
        QTRY_VERIFY(store.apiKeySet());
        QCOMPARE(store.apiKey(), u"gsk_legacy_migrated_key"_s);

        // Verify that the legacy key was migrated to the new settings key
        QSettings settings;
        QCOMPARE(settings.value(u"Cloud/Providers/Groq/ApiKey"_s).toString(), u"gsk_legacy_migrated_key"_s);
        QVERIFY(settings.value(u"Groq/ApiKey"_s).isNull());
    }

    void testPendingReadCannotUndoNewKey() {
        const QString service = u"TattleIsolatedTestSvc"_s;
        const QString key = u"pending_read_"_s + QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString settingsKey = u"Test/ApiKey"_s;

        // Seed "old" in the keychain when available so the pending read resolves to "old", not a stale "new".
        {
            QKeychain::WritePasswordJob writeJob(service);
            writeJob.setKey(key);
            writeJob.setTextData(u"old"_s);
            writeJob.setAutoDelete(false);
            QEventLoop loop;
            QObject::connect(&writeJob, &QKeychain::Job::finished, &loop, &QEventLoop::quit);
            writeJob.start();
            loop.exec();
        }
        QSettings().setValue(settingsKey, u"old"_s);

        ApiKeyStore store;
        store.setStorageKeys(service, key, settingsKey);
        store.loadApiKey();
        store.setApiKey(u"new"_s);
        QSignalSpy changes(&store, &ApiKeyStore::apiKeyChanged);
        QTRY_VERIFY(!store.isLoading());
        QCOMPARE(changes.count(), 0);
        QCOMPARE(store.apiKey(), u"new"_s);

        QKeychain::DeletePasswordJob deleteJob(service);
        deleteJob.setKey(key);
        deleteJob.setAutoDelete(false);
        QEventLoop loop;
        QObject::connect(&deleteJob, &QKeychain::Job::finished, &loop, &QEventLoop::quit);
        deleteJob.start();
        loop.exec();
    }

    void testCustomStorageKeys() {
        ApiKeyStore store;
        store.setStorageKeys(u"CustomService"_s, u"custom_id"_s, u"Custom/Settings/Key"_s);

        QCOMPARE(store.keychainService(), u"CustomService"_s);
        QCOMPARE(store.keychainKey(), u"custom_id"_s);
        QCOMPARE(store.settingsKey(), u"Custom/Settings/Key"_s);

        {
            QSettings settings;
            settings.setValue(u"Custom/Settings/Key"_s, u"custom_secret_value"_s);
            settings.sync();
        }

        store.loadApiKey();
        QTRY_COMPARE(store.apiKey(), u"custom_secret_value"_s);
        QVERIFY(store.apiKeySet());
    }

    void testClearCachedKeyWhenReloadFindsNoKey() {
        ApiKeyStore store;
        store.setStorageKeys(u"TattleIsolatedTestSvc"_s, u"unused_nonexistent_key_9999"_s,
                             u"Test/ApiKey"_s);

        {
            QSettings settings;
            settings.setValue(u"Test/ApiKey"_s, u"initial_secret"_s);
            settings.sync();
        }

        store.loadApiKey();
        QTRY_COMPARE(store.apiKey(), u"initial_secret"_s);
        QVERIFY(store.apiKeySet());

        {
            QSettings settings;
            settings.remove(u"Test/ApiKey"_s);
            settings.sync();
        }

        QSignalSpy keySpy(&store, &ApiKeyStore::apiKeyChanged);
        QSignalSpy setSpy(&store, &ApiKeyStore::apiKeySetChanged);

        store.loadApiKey();
        QTRY_VERIFY(store.apiKey().isEmpty());
        QVERIFY(!store.apiKeySet());
        QCOMPARE(keySpy.count(), 1);
        QCOMPARE(setSpy.count(), 1);
    }
};

QTEST_GUILESS_MAIN(TestApiKeyStore)
#include "test_api_key_store.moc"
