# Third-party provenance

The Windows build uses **LLVM/MinGW 20260616 (UCRT x64)**, **CMake 4.1.0** and
**Ninja 1.13.1**, pinned with archive hashes in `tools/setup-toolchain.ps1`.
Upstream: <https://github.com/mstorsjo/llvm-mingw/releases/tag/20260616>,
<https://github.com/Kitware/CMake/releases/tag/v4.1.0>,
<https://github.com/ninja-build/ninja/releases/tag/v1.13.1>.
LLVM and its libc++/libunwind runtimes use Apache-2.0 with LLVM exceptions;
MinGW runtime headers/libraries have their respective permissive/public-domain
notices (see the toolchain's licenses directory). CMake is BSD-3-Clause and
Ninja is Apache-2.0. LLVM/MinGW runtime notices are copied into
`dist/notices/toolchain`; build-tool notices remain with their archives in
`.tools`. CMake and Ninja are not runtime dependencies.
No Microsoft compiler, Visual Studio license, proprietary SDK or paid engine
is used by this build. OpenGL is supplied by the operating system/GPU driver.

Runtime library source pins and SHA-256 values are canonical in
`cmake/dependencies.lock.json`:

| Component | Selected version | License | Provenance |
| --- | --- | --- | --- |
| SDL | 3.4.18 | Zlib | https://github.com/libsdl-org/SDL/releases/tag/release-3.4.18 |
| nlohmann/json | 3.12.0 | MIT | https://github.com/nlohmann/json/releases/tag/v3.12.0 |
| Lua | 5.4.9 | MIT | https://www.lua.org/ftp/ |
| Dear ImGui | 1.92.5 | MIT | https://github.com/ocornut/imgui/releases/tag/v1.92.5 |
| NanoSVG | 239e102 | Zlib | https://github.com/memononen/nanosvg/commit/239e102ec2c691f2902e20ace2ed36ee4a35cfe6 |
| RmlUi | 6.3 | MIT | https://github.com/mikke89/RmlUi/releases/tag/6.3 |
| FreeType | 2.14.1 | FreeType License | https://github.com/freetype/freetype/tree/VER-2-14-1 |
| Lato | RmlUi 6.3 sample outlines | SIL Open Font License 1.1 | https://www.latofonts.com/ |

Selected versions are deliberate pins, not claims to be the newest releases.
SDL, Lua and ImGui are linked statically; libc++ and libunwind DLLs accompany
the executable. ImGui's embedded default font and its bundled stb code retain
the notices in the ImGui source distribution. NanoSVG rasterizes the authored
icon recipes into the UI atlas at runtime. No finished external game models,
textures, images or recorded audio are authoring inputs.

The feedback form uses RmlUi's GL3 backend, including its glad-generated
loader, and the FreeType font engine. Portions of this software are copyright
© The FreeType Project (www.freetype.org). All rights reserved. The bundled
Lato outlines are copyright © 2010–2015 Łukasz Dziedzic.
The install carries the library and font notices. On Windows the feedback
form may use Segoe UI from the installed operating system.
The offline feedback dictionary uses the expanded SCOWL en_US 2016.06.26
word lists from Mandelrift V2. The original license notices, provenance, and
SHA-256 hashes are in `notices/SCOWL`.

The owner's supplied HTML/handoff are retained as unchanged reference material,
not third-party library source. No source license is inferred for the new game.

Timberline Gulch intentionally recreates aspects of World of Warcraft's Warsong
Gulch, reference material belonging to Blizzard Entertainment. Its runtime art
and code are project-authored procedural recreations. This does not record
permission for the reference resemblance or assign a public project license.
The copyright-sensitive content and its shared dependencies are tracked in
`src/modes/gulch/provenance.json`, installed as `notices/gulch-provenance.json`.
Owner review is required before distribution. The external Warsong research
archive and selected reference-media metadata are excluded from the runtime
documentation install.

The optional Isle of Conquest mode (`src/modes/saltwake`) uses Blizzard
Entertainment's World of Warcraft as a layout, structure and rules reference.
Its native meshes, material recipes and synthesized cues are project-authored.
Coordinate-derived terrain and placements, labels, structure resemblance and
presentation are flagged for distribution review in its `provenance.json`,
installed as `notices/isle-of-conquest-provenance.json`. This inventory records
derivation and removal paths and grants no permission or public project license.
The removable research archive and private source index are excluded from runtime
installation. `CURVED_BUILD_SALTWAKE=OFF` excludes the mode from a fresh install.
