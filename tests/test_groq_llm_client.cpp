#include "GroqLlmClient.h"

#include "ApiKeyStore.h"
#include "mock_network_access_manager.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QSignalSpy>
#include <QTest>

using namespace Qt::StringLiterals;

namespace {
GroqLlmClient* makeClient(QObject* parent, MockNetworkAccessManager** outNam) {
    auto* client = new GroqLlmClient(parent);
    auto* store = new ApiKeyStore(client);
    store->setStorageKeys(u"QTranscribeTestService"_s, u"test_groq_llm_key"_s, u"GroqLlmTest/ApiKey"_s);
    store->setApiKey(u"gsk_test_key"_s);
    client->setKeyStore(store);

    auto* mockNam = new MockNetworkAccessManager(client);
    client->setNetworkAccessManager(mockNam);
    if (outNam) {
        *outNam = mockNam;
    }
    return client;
}

QByteArray makeCompletionResponse(const QString& content) {
    QJsonObject message;
    message[u"content"_s] = content;
    QJsonObject choice;
    choice[u"message"_s] = message;
    QJsonObject root;
    root[u"choices"_s] = QJsonArray{choice};
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}
} // namespace

class TestGroqLlmClient : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QCoreApplication::setOrganizationName(u"QTranscribeTest"_s);
        QCoreApplication::setApplicationName(u"QTranscribeTest_GroqLlm"_s);
    }

    void cleanup() {
        QSettings settings;
        settings.clear();
        settings.sync();
    }

    void testGptOssRequestAndStructuredUnwrap() {
        MockNetworkAccessManager* mockNam = nullptr;
        auto* client = makeClient(this, &mockNam);
        client->setSelectedModel(u"openai/gpt-oss-120b"_s);
        client->setActivePreset(u"grammar"_s);

        mockNam->nextStatusCode = 200;
        mockNam->nextResponseData =
            makeCompletionResponse(uR"({"cleaned_text":"Hey, how do I fix a segfault in C++?"})"_s);

        QSignalSpy readySpy(client, &AbstractLlmClient::enhancementReady);
        QSignalSpy busy(client, &AbstractLlmClient::busyChanged);
        client->processText(u"hey how do i fix a segfault in c plus plus"_s);
        QCOMPARE(busy.count(), 1);

        QTRY_COMPARE(readySpy.count(), 1);
        QCOMPARE(busy.count(), 2);
        QCOMPARE(readySpy.first().at(0).toString(), u"Hey, how do I fix a segfault in C++?"_s);

        const QJsonObject payload = QJsonDocument::fromJson(mockNam->lastOutgoingData).object();
        QCOMPARE(payload.value(u"model"_s).toString(), u"openai/gpt-oss-120b"_s);
        QVERIFY(!payload.contains(u"reasoning_format"_s));
        QCOMPARE(payload.value(u"include_reasoning"_s).toBool(), false);
        QCOMPARE(payload.value(u"reasoning_effort"_s).toString(), u"low"_s);

        const QJsonArray messages = payload.value(u"messages"_s).toArray();
        QCOMPARE(messages.size(), 2);
        QCOMPARE(messages.at(1).toObject().value(u"role"_s).toString(), u"user"_s);
        QCOMPARE(messages.at(1).toObject().value(u"content"_s).toString(),
                 u"<transcript>\nhey how do i fix a segfault in c plus plus\n</transcript>"_s);

        const QJsonObject responseFormat = payload.value(u"response_format"_s).toObject();
        QCOMPARE(responseFormat.value(u"type"_s).toString(), u"json_schema"_s);
        const QJsonObject jsonSchema = responseFormat.value(u"json_schema"_s).toObject();
        QCOMPARE(jsonSchema.value(u"name"_s).toString(), u"transcript_cleanup"_s);
        QCOMPARE(jsonSchema.value(u"strict"_s).toBool(), true);
        const QJsonObject schema = jsonSchema.value(u"schema"_s).toObject();
        QCOMPARE(schema.value(u"additionalProperties"_s).toBool(), false);
        QCOMPARE(schema.value(u"required"_s).toArray(), QJsonArray{u"cleaned_text"_s});
    }

    void testGptOssEmptyStructuredFieldFallsBackToRaw() {
        MockNetworkAccessManager* mockNam = nullptr;
        auto* client = makeClient(this, &mockNam);
        client->setSelectedModel(u"openai/gpt-oss-20b"_s);
        client->setActivePreset(u"grammar"_s);

        mockNam->nextStatusCode = 200;
        mockNam->nextResponseData = makeCompletionResponse(uR"({"cleaned_text":"   "})"_s);

        QSignalSpy readySpy(client, &AbstractLlmClient::enhancementReady);
        client->processText(u"raw fallback input"_s);

        QTRY_COMPARE(readySpy.count(), 1);
        QCOMPARE(readySpy.first().at(0).toString(), u"raw fallback input"_s);
    }

    void testGptOssPlainTextFallback() {
        MockNetworkAccessManager* mockNam = nullptr;
        auto* client = makeClient(this, &mockNam);
        client->setSelectedModel(u"openai/gpt-oss-20b"_s);
        client->setActivePreset(u"grammar"_s);

        mockNam->nextStatusCode = 200;
        mockNam->nextResponseData = makeCompletionResponse(u"  Plain cleaned text.  "_s);

        QSignalSpy readySpy(client, &AbstractLlmClient::enhancementReady);
        client->processText(u"plain cleaned text"_s);

        QTRY_COMPARE(readySpy.count(), 1);
        QCOMPARE(readySpy.first().at(0).toString(), u"Plain cleaned text."_s);
    }

    void testCustomPresetSkipsStructuredOutput() {
        MockNetworkAccessManager* mockNam = nullptr;
        auto* client = makeClient(this, &mockNam);
        client->setSelectedModel(u"openai/gpt-oss-20b"_s);
        client->setActivePreset(u"custom"_s);
        client->setCustomPrompt(u"Return JSON with a cleaned_text key."_s);

        mockNam->nextStatusCode = 200;
        mockNam->nextResponseData = makeCompletionResponse(uR"({"cleaned_text":"keep raw json"})"_s);

        QSignalSpy readySpy(client, &AbstractLlmClient::enhancementReady);
        client->processText(u"keep raw json"_s);

        QTRY_COMPARE(readySpy.count(), 1);
        QCOMPARE(readySpy.first().at(0).toString(), u"{\"cleaned_text\":\"keep raw json\"}"_s);

        const QJsonObject payload = QJsonDocument::fromJson(mockNam->lastOutgoingData).object();
        QVERIFY(!payload.contains(u"response_format"_s));
        QCOMPARE(payload.value(u"include_reasoning"_s).toBool(), false);
        QCOMPARE(payload.value(u"reasoning_effort"_s).toString(), u"low"_s);
    }

    void testQwenAndLlamaReasoningParameters() {
        MockNetworkAccessManager* mockNam = nullptr;
        auto* client = makeClient(this, &mockNam);
        client->setSelectedModel(u"qwen/qwen3.6-27b"_s);
        client->setActivePreset(u"grammar"_s);

        mockNam->nextStatusCode = 200;
        mockNam->nextResponseData = makeCompletionResponse(u"Cleaned by Qwen."_s);

        QSignalSpy readySpy(client, &AbstractLlmClient::enhancementReady);
        client->processText(u"cleaned by qwen"_s);
        QTRY_COMPARE(readySpy.count(), 1);

        const QJsonObject qwenPayload = QJsonDocument::fromJson(mockNam->lastOutgoingData).object();
        QCOMPARE(qwenPayload.value(u"reasoning_format"_s).toString(), u"hidden"_s);
        QVERIFY(!qwenPayload.contains(u"include_reasoning"_s));
        QVERIFY(!qwenPayload.contains(u"reasoning_effort"_s));
        QVERIFY(!qwenPayload.contains(u"response_format"_s));

        client->setSelectedModel(u"llama-3.3-70b-versatile"_s);
        mockNam->nextResponseData = makeCompletionResponse(u"Cleaned by Llama."_s);
        client->processText(u"cleaned by llama"_s);
        QTRY_COMPARE(readySpy.count(), 2);

        const QJsonObject llamaPayload = QJsonDocument::fromJson(mockNam->lastOutgoingData).object();
        QVERIFY(!llamaPayload.contains(u"reasoning_format"_s));
        QVERIFY(!llamaPayload.contains(u"include_reasoning"_s));
        QVERIFY(!llamaPayload.contains(u"reasoning_effort"_s));
        QVERIFY(!llamaPayload.contains(u"response_format"_s));
    }
};

QTEST_GUILESS_MAIN(TestGroqLlmClient)
#include "test_groq_llm_client.moc"
