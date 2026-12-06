# <img src="public/logo.png" width="40" alt=""> GD Macros Public

Find and download [GDMacros.com](https://www.gdmacros.com/) replays in Geometry Dash.

## Install

The Windows build is for Geometry Dash **2.2091** and [Geode **6.1.0**](https://github.com/geode-sdk/geode/releases/tag/v6.1.0).

Open the latest successful [Windows build](https://github.com/GDMacros-com/GDMacros-mod/actions/workflows/package-windows.yml?query=branch%3Amain+is%3Asuccess) and download `gdmacros-public-windows` under **Artifacts**. Extract `gdmacros.public.geode` and install it through Geode's **Install from File** option.

## In game

Click the blue globe on the main menu to browse all replays. In the pause menu, it opens to the level you're playing. The back arrow takes you to the full list, and **View** opens a level in GD.

Downloads go straight into the matching recorder's replay folder. The mod knows where Geode's Mega Hack, Eclipse, Silicate and zBot keep their files. If a level's filename is already taken, you can show the existing replay or save a numbered copy.

## Building

Set `GEODE_SDK` to the Geode 6.1.0 SDK folder and put the Geode CLI on your PATH. Run this from a Windows developer shell with Ninja and `clang-cl`:

```powershell
cmake -S public -B public/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DGEODE_TARGET_PLATFORM=Win64
cmake --build public/build
```

The package is `public/build/gdmacros.public.geode`.

## Bugs

Open a [GitHub issue](https://github.com/GDMacros-com/GDMacros-mod/issues) if something breaks. For replay issues, include the level ID and the recorder you used.

[MIT License](LICENSE)
