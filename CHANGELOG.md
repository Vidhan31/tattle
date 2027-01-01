# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [1.3.0] - 2027-01-01

### Fixed
- Open the settings window without waiting for D-Bus timeouts when offline transcription preferences are unset.

## [1.2.0] - 2026-12-31

### Added
- Local ONNX transcript cleanup using Hex CleanupTaggerV3.1 with verified streaming model installation and a dedicated background worker thread.
- Unified transcript post-processor routing between Off, Local, and Groq cleanup modes.
- Sarvam AI cloud speech-to-text provider with all 23 documented language codes and settings UI.
- Optional TinyASR CPU offline backend (`-DENABLE_TINYASR=ON`) with model pack downloads and language selection.
- Cohere Transcribe 2.0 offline models.

### Changed
- Upgraded `transcribe.cpp` to `v0.6.0` and corrected multilingual Whisper Tiny/Base download sizes.
- Enforced per-model recording duration limits (up to 5 minutes) and exposed loaded Whisper languages in the offline language picker.
- Standardized cloud STT request handling with shared TLS, same-origin redirect policy, timeouts, retry backoff, and cancellation.
- Pinned GGUF model presets and TinyASR packs with SHA-256 verification that keeps existing installs intact on failure.

### Fixed
- Hardened Groq LLM transcript framing, structured output handling, and reasoning parameters.
- Hardened history persistence with atomic writes, symlink rejection, and recovery on clear.
- Fixed a keyring read/write race in `ApiKeyStore` and removed raw response bodies from cloud error logs and messages.
- Kept the cloud provider selector enabled when disconnected from the daemon and preserved history-save warnings on cleanup fallback.

## [1.1.0] - 2026-11-22

### Added
- Prompt to switch to offline dictation when network connectivity drops during cloud transcription.
- New Tattle logo and desktop application icons across all supported display sizes.

### Changed
- Redesigned the dictation view, settings screens, and navigation.
- Simplified settings labels and terminology.
- Limited the offline switch prompt to show only when you have at least one local speech model downloaded.

### Fixed
- Prevented speech engine changes from interrupting an active recording until dictation finishes.
- Preserved your selected speech engine when dismissing an offline prompt.

## [1.0.0] - 2026-11-16

### Added
- Initial public release of Tattle, a modern push-to-talk speech-to-text dictation application for Linux (Wayland).
- Hybrid STT engine support: local offline inference with Whisper models powered by `transcribe.cpp` and cloud providers (Groq, Google Gemini, and Meta Musa).
- Optional background dictation daemon (`tattled`) with D-Bus integration (`io.github.tattle.SpeechService`) and system tray StatusNotifierItem integration.
- Hardware key injection service (`keyinjectord`) with `uinput` capability support.
- Pre-built distribution packages for Debian/Ubuntu (`.deb`), Fedora (`.rpm`), and Arch Linux (`.pkg.tar.zst`).

[1.3.0]: https://github.com/Vidhan31/tattle/compare/v1.2.0...v1.3.0
[1.2.0]: https://github.com/Vidhan31/tattle/compare/v1.1.0...v1.2.0
[1.1.0]: https://github.com/Vidhan31/tattle/compare/v1.0.0...v1.1.0
[1.0.0]: https://github.com/Vidhan31/tattle/releases/tag/v1.0.0
