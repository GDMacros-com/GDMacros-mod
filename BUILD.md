# Build GD Macros Mod

## Publishing an update

Publish all three packages and their signed manifests together in the latest stable release of [GDMacros-mod](https://github.com/GDMacros-com/GDMacros-mod/releases).

| Platform | Package | Signed manifest |
| --- | --- | --- |
| Windows | `gdmacros.public.geode` | `update-manifest.json` |
| Android | `gdmacros.public-android.geode` | `update-manifest-android.json` |
| iOS | `gdmacros.public-ios.geode` | `update-manifest-ios.json` |

1. Build the three platform packages for the same version as the release tag. Include both ARM architectures in the Android package.
2. Run [`New-UpdateManifest.ps1`](tools/New-UpdateManifest.ps1) once per final package. It checks the platform's native files and signs the package hash. Regenerate the manifest whenever package bytes change.
3. Run [`tests/release-assets.ps1`](tests/release-assets.ps1) against the directory containing all six files. It checks the updater URLs, architectures, signatures and cross-platform rejection.
4. Attach all six files to one draft release. List the three downloads by platform in the release notes, publish as the latest stable release, and verify the public URLs.

```powershell
./tools/New-UpdateManifest.ps1 -Package out/release/gdmacros.public.geode -OutputPath out/release/update-manifest.json
./tools/New-UpdateManifest.ps1 -Package out/release/gdmacros.public-android.geode -OutputPath out/release/update-manifest-android.json
./tools/New-UpdateManifest.ps1 -Package out/release/gdmacros.public-ios.geode -OutputPath out/release/update-manifest-ios.json
./tests/release-assets.ps1 -AssetDirectory out/release
```

The archived platform repositories serve the signed v0.2.2 compatibility release to v0.2.1 installs. Once upgraded, those installs check GDMacros-mod for all future releases.

## Windows

Install CMake, Ninja, LLVM (clang-cl), the Visual Studio C++ toolchain and the Windows SDK. Set up the Geode CLI and SDK using the [Geode SDK guide](https://github.com/geode-sdk/docs/blob/main/getting-started/sdk.md). Use the Geode version in [public/mod.json](public/mod.json) and install the matching Windows loader libraries with the CLI.

From an x64 Visual Studio developer shell, make sure GEODE_SDK points to that SDK and run:

```powershell
geode sdk install-binaries
cmake -S public -B public/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DGEODE_TARGET_PLATFORM=Win64
cmake --build public/build --config Release
```

The build produces `public/build/gdmacros.public.geode`. Install it using **Install from File** in Geode.

The [Windows packaging workflow](.github/workflows/package-windows.yml) pins the tools and bindings used in CI. For a build log, open the [workflow runs on main](https://github.com/GDMacros-com/GDMacros-mod/actions/workflows/package-windows.yml?query=branch%3Amain).

## Android

Install Android NDK r29 alongside CMake, Ninja, and the Geode CLI. Set `GEODE_SDK` and `ANDROID_NDK_ROOT` to the SDK and NDK directories.

```powershell
geode sdk install-binaries -p android64
geode sdk install-binaries -p android32
$ndk = "$env:ANDROID_NDK_ROOT/build/cmake/android.toolchain.cmake"

cmake -S public -B out/android64 -G Ninja "-DCMAKE_TOOLCHAIN_FILE=$ndk" -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-23 -DANDROID_STL=c++_shared -DGEODE_TARGET_PLATFORM=Android64 -DCMAKE_BUILD_TYPE=Release
cmake --build out/android64
cmake -S public -B out/android32 -G Ninja "-DCMAKE_TOOLCHAIN_FILE=$ndk" -DANDROID_ABI=armeabi-v7a -DANDROID_PLATFORM=android-23 -DANDROID_STL=c++_shared -DGEODE_TARGET_PLATFORM=Android32 -DCMAKE_BUILD_TYPE=Release
cmake --build out/android32

New-Item -ItemType Directory -Force out/android | Out-Null
geode package new public --binary out/android64/gdmacros.public.android64.so out/android32/gdmacros.public.android32.so --output out/android/gdmacros.public-android.geode
```

Install the combined package from the Geode launcher. It contains both ARM architectures.

## iOS

Use the Geode CLI, Ninja, CMake, and an Xcode toolchain with the iPhoneOS SDK. Set `GEODE_SDK` to the matching Geode SDK directory.

```sh
geode sdk install-binaries -p ios
cmake -S public -B out/ios-build -G Ninja -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0 -DCMAKE_OSX_SYSROOT="$(xcrun --sdk iphoneos --show-sdk-path)" -DGEODE_TARGET_PLATFORM=iOS -DCMAKE_BUILD_TYPE=Release
cmake --build out/ios-build
mkdir -p out/ios
geode package new public --binary out/ios-build/gdmacros.public.ios.dylib --output out/ios/gdmacros.public-ios.geode
```

Install the package through the [Geode iOS launcher](https://github.com/geode-sdk/ios-launcher/blob/main/INSTALL.md). In JIT-less mode, the update prompt opens the release so the launcher can handle the installation and signing.
