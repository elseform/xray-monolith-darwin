# AppKit shell. It does not link xrECore, the game, or DXMT, and it does not
# mount the game filesystem. build-editor.py packages this binary as the app
# executable; editor tools are helpers beside it.

add_executable(AnomalyEditors EXCLUDE_FROM_ALL
    main.mm
    SetupModel.cpp
    SetupModel.h
)

set_target_properties(AnomalyEditors PROPERTIES
    FOLDER "Editors/Apps"
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED YES
    OBJCXX_STANDARD 20
    OBJCXX_STANDARD_REQUIRED YES
    BUILD_RPATH ""
    INSTALL_RPATH ""
    SKIP_BUILD_RPATH TRUE
)

target_compile_definitions(AnomalyEditors PRIVATE
    "XRAY_EDITOR_BUNDLE_ID=\"com.elseform.xray.AnomalyEditors\"")

target_compile_options(AnomalyEditors PRIVATE
    -fobjc-arc
    "SHELL:-mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}")

target_link_options(AnomalyEditors PRIVATE
    "SHELL:-mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}")

target_link_libraries(AnomalyEditors PRIVATE "-framework AppKit")

xray_add_editor_launcher(AnomalyEditors)
