# Zerix 0.10.0 Alpha 10 • Software notices

Each project retains its own terms. The public source collection grants no blanket license to Zerix or to the other projects. This release adds no general license for the original Zerix code. Review the applicable licenses before incorporating or redistributing any component.

## Included and linked code

- Open CASCADE Technology (OCCT), copyright Open CASCADE SAS and contributors, provides geometry, tessellation and STEP. The Windows build uses shared OCCT 7.9.3 under LGPL-2.1 with the Open CASCADE exception.
- Qt 6.12.1 Core, Gui, Network, Widgets and platform plugins, copyright The Qt Company Ltd. and contributors, are used as shared libraries under LGPL-3.0. SQLite is public domain.
- [Clipper2 2.0.1](https://github.com/openscad/Clipper2/tree/7ee8173d2483501799daf84bba14758313af771b), copyright Angus Johnson 2010–2025, supplies polygon offsets for DXF export. The [included subset](vendor/clipper2/NOTICE.txt) is covered by the [Boost Software License 1.0](vendor/clipper2/LICENSE).
- [meshoptimizer 1.3](https://github.com/zeux/meshoptimizer/tree/67a14bf4845963b35b67f857234ab3baf62260d9), copyright 2016–2026 Arseny Kapoulkine, provides vertex cache optimization for triangle indices under the [MIT license](vendor/meshoptimizer/LICENSE.md). The [notice](vendor/meshoptimizer/NOTICE.txt) identifies the files included.
- [TinyGLTF](https://github.com/syoyo/tinygltf/tree/1a86212a13e5e863d7ce72f88c3dc2987351c492) supplies the C writer. Its [license](vendor/tinygltf/LICENSE) and [additional notices](vendor/tinygltf/NOTICE.txt) cover MIT and Boost Software License components.
- This software uses libraries from the FFmpeg project under LGPL-2.1-or-later. FFmpeg and libtiff use the limited configurations in the Windows build scripts. FreeImage sources and patches are included in the MSYS2 source archive under the FreeImage Public License. Portions of the software are copyright The FreeType Project. This software is based in part on the work of the Independent JPEG Group.
- The complete Windows runtime inventory and accompanying terms are in the extracted ZIP under **licenses**. See **packages.json**, **SOURCES.txt**, the per-provider notices, Qt's SPDX inventory and the Windows recipes. Preserve these files with the distribution. Users may replace the compatible shared libraries and reverse engineer the combined work to debug modifications to the LGPL libraries.

The [mirror of corresponding library sources](https://github.com/amincugem3-tech/zirex/tree/v0.1.0-winlibs.1) contains 36 verified archives for 38 runtime providers. The [build lock](packaging/windows/dependencies.lock.json) identifies original URLs and hashes. [Build instructions](packaging/windows/README.md) include downloading these sources individually. Preserve source access and check any new build configuration before redistribution.

## Separate tools and references

Blender and FreeCAD are optional separate installations invoked by the user. The package includes integration scripts. OpenSCAD is an optional editor for exported files. The regression tests use ezdxf and lib3mf as independent readers. No Blender, FreeCAD or OpenSCAD executable is included. These project names identify interoperability with their respective upstream projects.

The reference catalog points to specific upstream revisions and evidence for review. Archived projects may contain components with additional conditions. Check upstream file headers, exceptions, assets and dependencies. See [the source policy](sources/README.md).
