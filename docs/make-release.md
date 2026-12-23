# Releasing Chatterino OV

The [build workflow](../.github/workflows/build.yml) calls [Publish Velopack release](../.github/workflows/release.yml) for a pushed version tag. The app checks the OVTV API at startup. A GitHub release supplies the files for that service. It does not activate an update.

## Prepare a release

1. Increase the three-part project version in CMakeLists.txt. Use a version higher than the one installed by users. Update the changelog and merge the reviewed changes.
2. In Actions, run Build manually on the intended commit's branch with the stable label. Choose all targets for a full check or select one platform to investigate a build. Manual builds only upload Actions artifacts.
3. Inspect the Velopack artifacts and test installation on each target. Windows packages are currently unsigned and macOS uses ad hoc signing without notarization. Check distribution requirements before tagging.
4. Push one new tag on the reviewed commit. For CMake version 15.5.3, use either `15.5.3` or `v15.5.3`. The workflow checks the version, builds the three updater targets and publishes a GitHub release after all checks pass. Do not create the release beforehand or reuse a published version.

## Hand off the release

Verify the downloaded files against `SHA256SUMS.txt`. Each platform has an installer, a feed and the full package named by that feed. Keep the original filenames.

| Platform | Installer | Feed | Startup metadata |
| --- | --- | --- | --- |
| Windows x64 | Setup.exe | `releases.win-x64-stable.json` | `/v2/updates/windows/metadata?channel=stable` |
| Apple Silicon | .pkg | `releases.osx-arm64-stable.json` | `/v2/updates/macos/metadata?channel=stable` |
| Linux x64 | AppImage | `releases.linux-x64-stable.json` | `/v2/updates/linux/metadata?channel=stable` |

1. Import the full `.nupkg` and corresponding feed into the OVTV update service, or confirm that its importer has fetched them. Make the package available before activating its metadata.
2. Confirm each metadata endpoint on `https://api.ovtv.net` reports the intended version, stable channel, matching platform feed and active release state.
3. Launch an older installed build, confirm it discovers the update, apply it and verify the version after restart.

## Nightlies

Pushes to chatterino7 update the nightly-build prerelease with standalone builds and symbols. Windows ARM64 remains experimental and has no Velopack feed. Use the versioned release for stable API uploads.
