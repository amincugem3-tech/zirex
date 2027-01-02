cmake_minimum_required(VERSION 3.22)
project(Zerix VERSION 0.27.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    add_compile_options(/utf-8 /permissive-)
endif()
if(WIN32)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
if(NOT ZIREX_WINDOWS_CROSS)
    find_package(SQLite3 REQUIRED)
    find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets Network)
    find_path(OpenCASCADE_INCLUDE_DIR STEPControl_Reader.hxx PATH_SUFFIXES opencascade REQUIRED)
    find_library(OCCT_STEP TKDESTEP REQUIRED)
    get_filename_component(OpenCASCADE_LIBRARY_DIR "${OCCT_STEP}" DIRECTORY)
endif()
include(CTest)
add_library(zirex-core core/Document.cpp core/SketchSolver.cpp)
target_include_directories(zirex-core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
add_library(zirex-storage adapters/sqlite/Project.cpp)
if(TARGET SQLite3::SQLite3)
    target_link_libraries(zirex-storage PUBLIC zirex-core PRIVATE SQLite3::SQLite3)
else()
    target_link_libraries(zirex-storage PUBLIC zirex-core PRIVATE SQLite::SQLite3)
endif()
add_library(zirex-geometry adapters/occt/Geometry.cpp adapters/occt/Placement.cpp adapters/occt/Features.cpp adapters/occt/Sheet.cpp adapters/occt/Cuts.cpp adapters/occt/Lathe.cpp adapters/occt/Loft.cpp)
target_include_directories(zirex-geometry SYSTEM PRIVATE "${OpenCASCADE_INCLUDE_DIR}")
target_link_directories(zirex-geometry PUBLIC "${OpenCASCADE_LIBRARY_DIR}")
target_link_libraries(zirex-geometry PUBLIC zirex-core PRIVATE
    TKDESTEP TKXSBase TKMesh TKFillet TKBO TKBool TKPrim TKShHealing TKTopAlgo
    TKGeomAlgo TKBRep TKGeomBase TKG3d TKG2d TKMath TKernel)
add_library(zirex-io adapters/Assembly.cpp adapters/Caliper.cpp adapters/FitScan.cpp adapters/Fit.cpp adapters/FitWindow.cpp adapters/FitStudy.cpp adapters/Delta.cpp adapters/FaceChanges.cpp adapters/Revision.cpp adapters/SurfaceWall.cpp adapters/Inspection.cpp adapters/Wall.cpp adapters/WallVariants.cpp adapters/WallExport.cpp adapters/HousingDemo.cpp adapters/Draft.cpp adapters/DraftExport.cpp adapters/DraftDemo.cpp adapters/Sequence.cpp adapters/Sweep.cpp adapters/Guard.cpp adapters/Audit.cpp adapters/Sheet.cpp adapters/SheetExport.cpp adapters/Parameters.cpp adapters/Variants.cpp adapters/Pattern.cpp adapters/WorkspaceFile.cpp adapters/Reports.cpp adapters/Samples.cpp
    adapters/occt/Section.cpp adapters/SectionStudy.cpp adapters/SectionExport.cpp
    adapters/occt/MassProperties.cpp adapters/TravelStudy.cpp adapters/Clash.cpp adapters/ProfileDxf.cpp adapters/CutLayout.cpp
    vendor/clipper2/src/clipper.engine.cpp vendor/clipper2/src/clipper.offset.cpp adapters/AssemblySheet.cpp adapters/SceneGlb.cpp
    adapters/MeshOptimization.cpp vendor/meshoptimizer/vcacheoptimizer.cpp
    adapters/Exchange.cpp adapters/Gltf.cpp adapters/Drawing.cpp adapters/OpenScad.cpp adapters/ThreeMF.cpp vendor/tinygltf/tiny_gltf_v3.c)
target_include_directories(zirex-io PRIVATE vendor/tinygltf)
target_include_directories(zirex-io SYSTEM PRIVATE vendor/clipper2/include "${OpenCASCADE_INCLUDE_DIR}")
target_link_libraries(zirex-io PUBLIC zirex-storage zirex-geometry Qt6::Core)
add_library(zerix-live adapters/LiveChannel.cpp)
target_include_directories(zerix-live PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(zerix-live PUBLIC Qt6::Core Qt6::Network)
add_executable(zerix-cli apps/cli/main.cpp)
target_link_libraries(zerix-cli PRIVATE zirex-io)
add_executable(Zerix WIN32 apps/desktop/AlignmentPanel.cpp apps/desktop/RotationPanel.cpp apps/desktop/MovePanel.cpp apps/desktop/StudioTheme.cpp apps/desktop/Commands.cpp apps/desktop/StudioStart.cpp apps/desktop/main.cpp apps/desktop/Viewport.cpp apps/desktop/SketchPad.cpp apps/desktop/ScanReport.cpp
    apps/desktop/MotionDialog.cpp apps/desktop/SequenceDialog.cpp apps/desktop/TraceDialog.cpp apps/desktop/SweepDialog.cpp apps/desktop/GuardDialog.cpp apps/desktop/AuditDialog.cpp apps/desktop/SheetDialog.cpp apps/desktop/SectionDialog.cpp apps/desktop/SectionStudyDialog.cpp apps/desktop/MassReport.cpp apps/desktop/LiveSession.cpp apps/desktop/PatternDialog.cpp apps/desktop/ParametersDialog.cpp
    apps/desktop/VariantsDialog.cpp apps/desktop/CutsDialog.cpp apps/desktop/StudyReport.cpp apps/desktop/AgentView.cpp apps/desktop/AIWorkspace.cpp apps/desktop/AssemblyWindow.cpp apps/desktop/Intro.cpp apps/desktop/CameraSheet.cpp apps/desktop/DraftDialog.cpp apps/desktop/WallDialog.cpp apps/desktop/WallSizes.cpp apps/desktop/CaliperDialog.cpp apps/desktop/DeltaDialog.cpp apps/desktop/FitDialog.cpp apps/desktop/FitWindowDialog.cpp apps/desktop/FitStudyDialog.cpp)
# Keep the IDE build tree and portable install on the same pair of movie files.
# copy_if_different also handles content-only updates without relinking Qt.
set(ZERIX_ASSETS
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/Vazirmatn.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/zerix.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/zerix-intro.mjpg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/zerix-intro.json")
add_custom_target(zerix-assets
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:Zerix>/assets"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${ZERIX_ASSETS} "$<TARGET_FILE_DIR:Zerix>/assets"
    DEPENDS ${ZERIX_ASSETS}
    VERBATIM)
add_dependencies(Zerix zerix-cli zerix-assets)
target_link_libraries(Zerix PRIVATE zirex-io zerix-live Qt6::Widgets Qt6::Gui)
if(WIN32)
    enable_language(RC)
    target_sources(Zerix PRIVATE packaging/windows/zerix.rc)
    target_include_directories(Zerix PRIVATE packaging/windows)
    if(MINGW)
        target_link_options(Zerix PRIVATE -Wl,-subsystem,windows)
    endif()
endif()
add_executable(zerix-agent apps/agent/main.cpp apps/agent/Registry.cpp apps/agent/Workspace.cpp
    apps/agent/Fits.cpp apps/agent/Sections.cpp apps/agent/Sequences.cpp apps/agent/Cuts.cpp apps/agent/Parameters.cpp apps/agent/Pattern.cpp apps/agent/Live.cpp apps/agent/Server.cpp apps/agent/Inspection.cpp apps/agent/Operations.cpp apps/agent/Design.cpp apps/agent/Render.cpp)
target_link_libraries(zerix-agent PRIVATE zirex-io zerix-live)
target_compile_definitions(zerix-agent PRIVATE ZERIX_VERSION="${PROJECT_VERSION}")
add_dependencies(zerix-agent zerix-cli)
install(TARGETS Zerix zerix-cli zerix-agent RUNTIME DESTINATION .)
install(DIRECTORY services/ai DESTINATION services FILES_MATCHING PATTERN "*.py" PATTERN "README.md")
install(FILES vendor/meshoptimizer/LICENSE.md DESTINATION licenses RENAME meshoptimizer.txt)
install(FILES vendor/meshoptimizer/NOTICE.txt DESTINATION licenses RENAME meshoptimizer-NOTICE.txt)
install(FILES vendor/tinygltf/LICENSE DESTINATION licenses RENAME TinyGLTF.txt)
install(FILES vendor/tinygltf/NOTICE.txt DESTINATION licenses RENAME TinyGLTF-NOTICE.txt)
install(FILES vendor/clipper2/LICENSE DESTINATION licenses RENAME Clipper2.txt)
install(FILES vendor/clipper2/NOTICE.txt DESTINATION licenses RENAME Clipper2-NOTICE.txt)
install(FILES ${ZERIX_ASSETS} assets/zerix.svg DESTINATION assets)
install(FILES assets/fonts/OFL.txt DESTINATION licenses RENAME Vazirmatn-OFL.txt)
install(FILES services/blender/studio.py services/blender/assembly.py DESTINATION services/blender)
install(FILES README.md THIRD_PARTY.md START.html DESTINATION .)
install(DIRECTORY examples docs schemas DESTINATION .)
install(DIRECTORY labs/scara labs/guard labs/audit labs/mold labs/housing labs/caliper labs/delta labs/fit labs/window labs/fit-study DESTINATION labs PATTERN "__pycache__" EXCLUDE PATTERN "node_modules" EXCLUDE)
install(FILES services/freecad/part.FCMacro DESTINATION services/freecad)
if(BUILD_TESTING)
    if(NOT CMAKE_CROSSCOMPILING)
        find_package(Python3 3.9 QUIET COMPONENTS Interpreter)
        if(Python3_Interpreter_FOUND)
            add_test(NAME intro-media COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/intro.py" "$<TARGET_FILE_DIR:Zerix>/assets")
            add_test(NAME agent-contract COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_contract.py" "$<TARGET_FILE:zerix-agent>")
            add_test(NAME motion-glb COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/motion_glb.py" "$<TARGET_FILE:zerix-cli>")
            add_test(NAME sequence-glb COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/sequence_glb.py" "$<TARGET_FILE:zerix-cli>")
            add_test(NAME agent-sequence COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_sequence.py" "$<TARGET_FILE:zerix-agent>" "$<TARGET_FILE:zerix-cli>")
            add_test(NAME audit COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/audit.py" "$<TARGET_FILE:zerix-cli>")
            add_test(NAME audit-lab COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/audit_lab.py" "$<TARGET_FILE:zerix-cli>")
            add_test(NAME agent-audit COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_audit.py" "$<TARGET_FILE:zerix-agent>")
            add_test(NAME guard COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/guard.py" "$<TARGET_FILE:zerix-cli>")
            add_test(NAME guard-lab COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/guard_lab.py" "$<TARGET_FILE:zerix-cli>")
            add_test(NAME agent-guard COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_guard.py" "$<TARGET_FILE:zerix-agent>")
            add_test(NAME sweep COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/sweep.py" "$<TARGET_FILE:zerix-cli>")
            add_test(NAME agent-sweep COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_sweep.py" "$<TARGET_FILE:zerix-agent>")
            add_test(NAME sweep-report COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/sweep_report.py" "$<TARGET_FILE:zerix-agent>")
            add_test(NAME trajectory COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/trajectory.py" "$<TARGET_FILE:zerix-agent>")
            add_test(NAME agent-sheet COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_sheet.py" "$<TARGET_FILE:zerix-agent>" "$<TARGET_FILE:zerix-cli>")
            add_test(NAME agent-sections COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_sections.py" "$<TARGET_FILE:zerix-agent>" "$<TARGET_FILE:zerix-cli>")
            add_test(NAME mold-lab COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/mold_lab.py" "$<TARGET_FILE:zerix-cli>")
            add_test(NAME wall-lab COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/wall_lab.py" "$<TARGET_FILE:zerix-agent>" "$<TARGET_FILE:zerix-cli>")
            add_test(NAME agent-fit COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_fit.py" "$<TARGET_FILE:zerix-agent>" "$<TARGET_FILE:zerix-cli>")
            add_test(NAME agent-fit-study COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_fit_study.py" "$<TARGET_FILE:zerix-agent>" "$<TARGET_FILE:zerix-cli>")
            add_test(NAME fit-study-lab COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/fit_study_lab.py" "$<TARGET_FILE:zerix-agent>")
            add_test(NAME agent-window COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_window.py" "$<TARGET_FILE:zerix-agent>" "$<TARGET_FILE:zerix-cli>")
            add_test(NAME window-lab COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/window_lab.py" "$<TARGET_FILE:zerix-agent>")
            add_test(NAME agent-delta COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_delta.py" "$<TARGET_FILE:zerix-agent>" "$<TARGET_FILE:zerix-cli>")
            add_test(NAME agent-caliper COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_caliper.py" "$<TARGET_FILE:zerix-agent>" "$<TARGET_FILE:zerix-cli>")
            add_test(NAME agent-wall COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_wall.py" "$<TARGET_FILE:zerix-agent>" "$<TARGET_FILE:zerix-cli>")
            add_test(NAME agent-draft COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_draft.py" "$<TARGET_FILE:zerix-agent>" "$<TARGET_FILE:zerix-cli>")
            add_test(NAME agent-cuts COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_cuts.py" "$<TARGET_FILE:zerix-agent>")
            add_test(NAME agent-parameters COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_parameters.py" "$<TARGET_FILE:zerix-agent>")
            add_test(NAME agent-alignment COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_alignment.py" "$<TARGET_FILE:zerix-agent>")
            add_test(NAME agent-rotation COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_rotation.py" "$<TARGET_FILE:zerix-agent>")
            add_test(NAME agent-translation COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/agent_translation.py" "$<TARGET_FILE:zerix-agent>")
            add_test(NAME agent-design COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/design_agent.py" "$<TARGET_FILE:zerix-agent>")
        endif()
    endif()
    add_executable(test-linked-sketch tests/linked_sketch.cpp)
    target_link_libraries(test-linked-sketch PRIVATE zirex-io)
    add_test(NAME linked-sketch COMMAND test-linked-sketch)
    foreach(name IN ITEMS fit fit_scan fit_window fit_study delta face_changes caliper surface_wall wall wall_variants draft parameters variants pattern section sheet_export mesh_optimization)
        add_executable(test-${name} tests/${name}.cpp)
        target_link_libraries(test-${name} PRIVATE zirex-io)
        add_test(NAME ${name} COMMAND test-${name})
    endforeach()
    add_executable(test-solver tests/solver.cpp)
    target_link_libraries(test-solver PRIVATE zirex-core)
    add_test(NAME solver COMMAND test-solver)
    foreach(name IN ITEMS sheet cuts features placement lathe loft)
        add_executable(test-${name} tests/${name}.cpp)
        target_link_libraries(test-${name} PRIVATE zirex-geometry)
        add_test(NAME ${name} COMMAND test-${name})
    endforeach()
    add_executable(test-geometry tests/geometry.cpp)
    target_link_libraries(test-geometry PRIVATE zirex-geometry)
    add_test(NAME geometry COMMAND test-geometry)
    add_executable(test-document tests/document.cpp)
    target_link_libraries(test-document PRIVATE zirex-storage)
    add_test(NAME document COMMAND test-document)
    add_test(NAME workflow COMMAND zerix-cli self-test)
    add_test(NAME ui COMMAND Zerix --self-test)
    add_test(NAME assembly-ui COMMAND Zerix --test-assembly)
    add_test(NAME intro-player COMMAND Zerix --test-intro)
    add_test(NAME draft-ui COMMAND Zerix --test-draft)
    add_test(NAME wall-ui COMMAND Zerix --test-wall)
    add_test(NAME caliper-ui COMMAND Zerix --test-caliper)
    add_test(NAME delta-ui COMMAND Zerix --test-delta)
    add_test(NAME fit-ui COMMAND Zerix --test-fit)
    add_test(NAME fit-window-ui COMMAND Zerix --test-fit-window)
    add_test(NAME align-ui COMMAND Zerix --test-align)
    add_test(NAME rotate-ui COMMAND Zerix --test-rotate)
    add_test(NAME move-ui COMMAND Zerix --test-move)
    add_test(NAME studio-ui COMMAND Zerix --test-studio)
    add_test(NAME command-search COMMAND Zerix --test-commands)
    add_test(NAME fit-study-ui COMMAND Zerix --test-fit-study)
    set_tests_properties(ui align-ui rotate-ui move-ui studio-ui command-search fit-study-ui fit-window-ui fit-ui delta-ui caliper-ui wall-ui draft-ui assembly-ui intro-player PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
