# Speech model capabilities and recovery

A dictation starts in `DictationCoordinator`. It asks `CompositeSttEngine` for the active client's recording limit before opening the microphone. The cloud path delegates to `CloudSttRouter`. The offline path uses `TranscribeSttClient` and its worker thread. Both paths return a `TranscriptionResult` for cleanup and injection.

## Recording limits

`RecordingFormat` sets a five-minute ceiling for interactive dictation. `AudioRecorder` uses the shorter of this and the active client's limit. It stops on a timer and also caps PCM frames, since a timer can fire late. The notification reports that same recording limit.

| Source | How Tattle handles it |
| --- | --- |
| [transcribe.cpp input limits](https://github.com/handy-computer/transcribe.cpp/blob/fcdf11ce393741db1bf7a84c9d3b6d74c6684866/docs/input-limits.md) | Read `max_audio_ms` at load. Zero leaves the app ceiling in effect. Whisper and Cohere handle longer audio internally. Tattle treats Moonshine's advisory window of about 48 seconds as a recording limit because its inference path already rejects longer clips. |
| [Sarvam Dictate](https://docs.sarvam.ai/api-reference/dictate/clip) | The client reports 30 seconds. The shared cloud client checks the normalized recording again before upload, including manual retries. |
| [Meta speech input](https://dev.meta.ai/docs/speech-to-text) and [Groq speech input](https://console.groq.com/docs/speech-to-text) | Cloud uploads use mono, 16-bit PCM WAV at 16 kHz. Five minutes takes about 9.6 MB. Microphones that require a different capture format are converted once before dispatch. |

## Adding an offline model

1. Add a preset in [TranscribeModelManager.cpp](src/core/TranscribeModelManager.cpp) with a revision-pinned URL, exact byte count and SHA-256 from the publisher. Use a stable ID and a distinct filename when installed versions are incompatible.
2. Set `englishOnly` for an English-only checkpoint. To offer explicit language selection, give the preset a `languageSetting` from [SettingsKeys.h](src/common/SettingsKeys.h). Reuse a key only for models that should share a preference. A new preference belongs in `kOfflineLanguageKeys`, which also controls access through the settings service.
3. Supply `languageHints` for a fixed pack. Leave the list empty for a language-selectable model such as [multilingual Whisper](https://github.com/handy-computer/transcribe.cpp/blob/fcdf11ce393741db1bf7a84c9d3b6d74c6684866/docs/models/whisper.md) that reports its own list after loading. Omit the setting entirely for a model that cannot accept a hint. Set `transcriptStyleSetting` only for a compatible style control.
4. Check `TranscribeSttClient::capabilitiesFor` with a simulated load. It combines catalog restrictions with the current model's capabilities. Both the daemon's catalog and inference use this result. Test switching to a checkpoint that lacks the previous language or style. A new family may also need a library tab in [OfflineSettingsPage.qml](src/ui/settings/OfflineSettingsPage.qml).

## Adding a cloud provider

Implement the request payload and response mapping in a `BaseCloudSttClient` subclass. Register the client in the router and wire its settings, credential store and provider selector. Use `maxAudioDuration()` for a shorter limit and `postRequest()` for authenticated traffic. The shared path applies TLS peer verification, same-origin redirects and a transfer timeout.

Record the model, provider, language source, protected vocabulary and formatting state when building the request. Reconcile those fields with the actual response. For example, a degraded Sarvam response can contain usable raw text. Marking it unformatted lets the user's cleanup policy run. Local cleanup needs established English. Groq cleanup is limited to cloud results. Already formatted text bypasses both.

`HttpRequestRunner` owns the active reply and retry timer. The default policy retries once on selected transient errors or a rate limit with a short delay. Cancellation invalidates the reply before calling [QNetworkReply::abort](https://doc.qt.io/qt-6/qnetworkreply.html#abort), which can emit completion immediately. Changing providers during a request cancels it and leaves the user to decide whether to retry with the new provider. Keep raw response bodies out of logs and notifications.

## Persistence and remaining risks

- `ModelDownloader` checks size and SHA-256 before [QSaveFile::commit](https://doc.qt.io/qt-6/qsavefile.html#commit). Cleanup bundles also have a member manifest. The speech model inventory still discovers existing files by name. Reinstall an older or suspect model to verify it with the current catalog. Continuous integrity checks would need a separate policy for startup cost and custom files.
- History updates hold a [QLockFile](https://doc.qt.io/qt-6/qlockfile.html) across the read and write. If a writer holds the lock or the file contains invalid JSON, append fails and preserves the existing file. Clearing history is an explicit recovery action.
- API keys use the system keyring with a plain-text settings fallback on write failure. The generic settings interface excludes credential keys. A keyring-only mode would need a migration path and a user-visible way to recover when the keyring is unavailable.

Run the headless debug suite with `QT_QPA_PLATFORM=offscreen QT_MEDIA_BACKEND=null ctest --preset test-debug`. The provider tests use simulated HTTP replies. They can verify request shape, error handling and cancellation without testing the provider's current service or an account's quota.
