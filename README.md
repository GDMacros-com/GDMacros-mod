# GD Macros Public

Browse the GDMacros catalog inside Geometry Dash. The Windows build targets Geometry Dash 2.2091 and Geode 6.1.0.

- The blue globe in the home menu opens the full catalog. Use **Level** to open the corresponding level in Geometry Dash.
- The blue globe in the pause menu opens recordings for the active level. **Back** opens the full catalog.
- **Download** saves the original replay by level name directly to the listed Geode recorder's replay folder and offers **Open folder**. If that name already exists, choose **Show existing** or **Save copy**. Copies get a number and existing files stay in place. Install the matching recorder through Geode before downloading its files.

The two menus share a local catalog. Opening the catalog can refresh it in the background when the last successful refresh is at least an hour old. Search, filters, and pagination use the cached data. A failed refresh keeps the last complete copy and waits five minutes before trying again. Downloads go to the original file host.

## Build for Windows

Set `GEODE_SDK` to the Geode v6.1.0 SDK directory and put the Geode CLI on PATH. Use a developer shell with the Windows SDK, a supported C++ compiler, and Ninja.

```powershell
cmake -S public -B public/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang-cl -DGEODE_TARGET_PLATFORM=Win64
cmake --build public/build
```

Install `public/build/gdmacros.public.geode` through Geode.
