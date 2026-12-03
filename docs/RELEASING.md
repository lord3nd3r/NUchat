# Releasing

GitHub Release assets are built by [`.github/workflows/release.yml`](../.github/workflows/release.yml). The workflow does not create the tag or the release. It builds the four platform jobs that already run on pull requests, packs each artifact into the same archive name used on previous releases, and uploads those archives together with the Linux packages (`.deb`, AppImage and, when it builds, a Flatpak bundle).

## Assets

| Archive | Workflow | Archive contents |
|---------|----------|------------------|
| `nuchat-linux.zip` | Linux | `nuchat` (mode `0755`) |
| `nuchat-freebsd.zip` | FreeBSD | `nuchat` (mode `0755`) |
| `nuchat-macos.zip` | macOS | `nuchat-macos.dmg` |
| `nuchat-windows-installer.zip` | Windows | `NUchat_<version>_Windows_x64.exe` |

| Linux package | Linux workflow job | Notes |
|---------------|--------------------|-------|
| `nuchat-<version>-ubuntu24.04-amd64.deb`, `nuchat-<version>-ubuntu26.04-amd64.deb` | `deb` (matrix: `ubuntu-24.04`, `ubuntu-26.04`) | `cpack -G DEB`, renamed with the release; installed with apt and started headless in CI. One per release because each depends on that release's `libpython3.x`. |
| `NUchat-<version>-x86_64.AppImage` | `appimage` (`ubuntu-22.04`, Qt 6.8.3) | `packaging/appimage/build-appimage.sh`; started headless in CI |
| `NUchat-<version>-x86_64.flatpak` | `flatpak` (`ubuntu-latest`) | Optional: the job is `continue-on-error`, and the release skips the bundle when it fails |

These are attached as they are, not zipped. The Upload job passes them to the same `gh release upload --clobber` call as the zips.

`<version>` is `project(NUchat VERSION ...)` in `CMakeLists.txt`. CPack reads that project version (`CPACK_PACKAGE_FILE_NAME`), so the installer filename inside the zip changes when the project version changes. The Windows job runs `cpack -C Release -G NSIS` and does not pass a separate version flag.

## macOS signing

The macOS job runs `macdeployqt` first, then ad-hoc signs every nested Mach-O and the `.app` bundle (`codesign --force --deep --sign -`). It verifies with `codesign --verify --deep --strict` both on the built app and on the app inside the DMG. A failed signature fails the job. The build is ad-hoc signed (no Apple Developer ID), so Gatekeeper may still require a right-click and Open the first time.

Linux ASan/UBSan stays a pull-request check. It does not produce a release asset.

Push and pull request CI is unchanged. Each platform workflow still runs on its own for pushes and pull requests to `main`. `workflow_call` is how the release workflow runs those same steps.

## Publish a release

1. Update the version in `CMakeLists.txt`, `CHANGELOG.md`, and the version badge in `README.md`. Merge that to `main`.
2. Publish a GitHub Release whose tag matches `v*` (for example `v1.2.3`) and whose target is the commit to ship. Publishing creates the tag.
3. The Release workflow starts for the `release` `published` event and for the `v*` tag push. Both runs share one concurrency group for that tag, so the later run cancels the earlier one. The run that finishes uploads with `gh release upload --clobber`, which replaces an asset of the same name.

A `v*` tag push whose release already exists is enough on its own. The upload waits about a minute for the release to appear, then fails if it is still missing.

## Run the workflow without publishing

After this workflow file is on the default branch, open **Actions → Release → Run workflow**.

- Leave **tag** empty to build and package only. The Package job uploads a `release-zips` artifact with the four archives and a `release-packages` artifact with the Linux packages, and does not call `gh release upload`.
- Set **tag** to an existing release tag to build again and upload with `--clobber`.

Pick the branch or tag to build from the **Use workflow from** menu. The workflow definition must exist on the default branch before GitHub lists it.

## Permissions

| Job | `GITHUB_TOKEN` |
|-----|----------------|
| Linux, macOS, Windows | `contents: read`, `actions: write` (cache save, same as the pull-request workflows) |
| FreeBSD, Package | `contents: read` |
| Upload | `contents: write` |

`contents: write` is only on the upload job. That is what `gh release upload` needs. The package job is the one that downloads the build artifacts and creates the zip files.

## Building the Linux packages locally

- `.deb`: `cmake -B build-deb -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr && cmake --build build-deb && (cd build-deb && cpack -G DEB)`. Needs `dpkg-dev` (for `dpkg-shlibdeps`). The package targets the release it was built on.
- AppImage: `packaging/appimage/build-appimage.sh [output-dir]` (default `dist-test/`). Downloads linuxdeploy and linuxdeploy-plugin-qt to `~/.cache/nuchat-appimage-tools`. Uses `qmake6` from `PATH` unless `QMAKE` is set. The AppImage needs a glibc at least as new as the build machine's. Python scripting is turned off in the AppImage (the embedded interpreter needs the exact Python standard library it was built against).
- Flatpak: `flatpak-builder --user --install-deps-from=flathub --force-clean --repo=build-flatpak/repo build-flatpak/app packaging/flatpak/dev.nuchat.NUchat.yml`, then `flatpak build-bundle build-flatpak/repo NUchat-<version>-x86_64.flatpak dev.nuchat.NUchat`. Add `--disable-rofiles-fuse` where FUSE is not usable.
