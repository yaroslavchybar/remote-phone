# Contributing

Thanks for helping with RemotePhone. A few things worth knowing before you open a pull request.

## Before you start

- A small fix: open a pull request directly.
- Anything larger, such as a new client, a protocol change or a new dependency: open an issue first and describe what you want to do. It saves work on both sides.

## One protocol, several clients

The Android app is the server. Every client, desktop or otherwise, speaks the protocol described in [PROTOCOL.md](PROTOCOL.md).

- A change to the protocol goes into the phone app and every client in the same pull request, together with `PROTOCOL.md`. A release of the app and a release of the clients must work with each other.
- Every decision about who may watch or control the phone is made on the phone. A client never gets a way around approval, the challenge or the certificate binding.

## Code

- Comment only what the code does not say by itself.
- Declare native dependencies in `CMakeLists.txt`. Format desktop sources with clang-format.
- Add Qt Test cases in `tests/phone_tests.cpp` and run `ctest --test-dir build/native --output-on-failure`. For a full TLS pairing and decoding check, start `mock_phone --tls --port 18765` with FFmpeg and OpenSSL on PATH and set `REMOTE_PHONE_TEST_PORT=18765` in the test environment.
- Build the optional `generate_icons` target to render artwork using Qt SVG. Run it from the repository root. Pass a separate output directory to preview the results.
- Run `./gradlew testDebugUnitTest assembleDebug` from the Android directory after Android changes.
- Keep the diff to the change at hand. Unrelated cleanups go in their own pull request.

## Pull requests

- Say what you tested and on what: phone model and Android version, and the client's OS or browser.
- Mention whether the protocol changed. If it did, see above.
- Include the desktop and Android versions used for interoperability tests.

Pull requests are squash merged, so commit messages on your branch can be whatever helps you work.

How to run the desktop client and the Android app is in the README under **Setup**.

By contributing you agree that your work is released under the MIT license in `LICENSE`.
