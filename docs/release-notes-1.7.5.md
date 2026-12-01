# NUchat 1.7.5

### Fixed
- The macOS release app no longer crashes at launch on Apple Silicon with "Code Signature Invalid". The 1.7.4 DMG was signed (or left with Qt's own signatures) before macdeployqt rewrote the bundled frameworks, so those signatures no longer matched the file contents. The build now waits until deploy is finished, ad-hoc signs every nested Mach-O and then the app, and runs `codesign --verify --deep --strict` on the app and on the copy inside the DMG. A bad signature fails CI instead of a user's Mac.

If you already installed 1.7.4, you can repair it without upgrading:

`codesign --force --deep --sign - /Applications/nuchat.app`

The release is still ad-hoc signed (no Apple Developer ID), so the first open may still need a right-click and Open.
