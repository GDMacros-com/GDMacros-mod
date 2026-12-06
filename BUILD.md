# Build GD Macros Mod on Windows

Install CMake, Ninja, LLVM (clang-cl), the Visual Studio C++ toolchain and the Windows SDK. Set up the Geode CLI and SDK using the [Geode SDK guide](https://github.com/geode-sdk/docs/blob/main/getting-started/sdk.md). Use the Geode version in [public/mod.json](public/mod.json) and install the matching Windows loader libraries with the CLI.

From an x64 Visual Studio developer shell, make sure GEODE_SDK points to that SDK and run:

```powershell
geode sdk install-binaries
cmake -S public -B public/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DGEODE_TARGET_PLATFORM=Win64
cmake --build public/build --config Release
```

The build produces `public/build/gdmacros.public.geode`. Install it using **Install from File** in Geode.

The [Windows packaging workflow](.github/workflows/package-windows.yml) pins the tools and bindings used in CI. For a build log, open the [workflow runs on main](https://github.com/GDMacros-com/GDMacros-mod/actions/workflows/package-windows.yml?query=branch%3Amain).
