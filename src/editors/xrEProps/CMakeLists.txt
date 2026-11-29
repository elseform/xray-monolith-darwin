# xrEProps - Object Property Grids and Inspectors for X-Ray Editors
add_library(xrEProps STATIC
    ChooseTypes.H
    ChooseTypesHelper.H
    FolderLib.cpp
    FolderLib.h
    ItemListHelper.cpp
    ItemListHelper.h
    PropertiesListHelper.cpp
    PropertiesListTypes.cpp
    UIBoneView.cpp
    UIBoneView.h
    UIKeyPressForm.cpp
    UIKeyPressForm.h
    UINumericVectorForm.cpp
    UINumericVectorForm.h
    UITextForm.cpp
    UITextForm.h
    WaveForm.cpp
    WaveForm.h
    stdafx.cpp
    stdafx.h

    NodeBuilder/BoneNodes.cpp
    NodeBuilder/BoneNodes.h
    NodeBuilder/Builder.cpp
    NodeBuilder/Builder.h
    NodeBuilder/DialogNode.cpp
    NodeBuilder/DialogNode.h
    NodeBuilder/MacroNodes.cpp
    NodeBuilder/MacroNodes.h
    NodeBuilder/Nodes.cpp
    NodeBuilder/Nodes.h

    Tree/Base/UITreeItem.cpp
    Tree/Base/UITreeItem.h
    Tree/Choose/UIChooseForm.cpp
    Tree/Choose/UIChooseForm.h
    Tree/Choose/UIChooseFormItem.cpp
    Tree/Choose/UIChooseFormItem.h
    Tree/ItemList/UIItemListForm.cpp
    Tree/ItemList/UIItemListForm.h
    Tree/Properties/UIPropertiesForm.cpp
    Tree/Properties/UIPropertiesForm.h
    Tree/Properties/UIPropertiesItem.cpp
    Tree/Properties/UIPropertiesItem.h
    Tree/Properties/UIPropertiesItem_DrawProp.cpp
    Tree/Properties/UIPropertiesItem_Mixed.cpp
)

set_target_properties(xrEProps PROPERTIES
    OUTPUT_NAME "XRay.Editor.Props"
    FOLDER "Editors/Core"
)

target_include_directories(xrEProps PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/NodeBuilder"
    "${CMAKE_CURRENT_SOURCE_DIR}/Tree/Base"
    "${CMAKE_CURRENT_SOURCE_DIR}/Tree/Choose"
    "${CMAKE_CURRENT_SOURCE_DIR}/Tree/ItemList"
    "${CMAKE_CURRENT_SOURCE_DIR}/Tree/Properties"
    "${CMAKE_CURRENT_SOURCE_DIR}/../xrEUI"
    "${CMAKE_CURRENT_SOURCE_DIR}/../Public"
    "${CMAKE_SOURCE_DIR}/src/3rd party"
    "${CMAKE_SOURCE_DIR}/src/3rd party/imgui"
    "${CMAKE_SOURCE_DIR}/sdk/include"
)

target_compile_definitions(xrEProps PUBLIC
    XR_EDITOR_NEW
    _EDITOR
)

target_link_libraries(xrEProps PUBLIC
    xrEUI
    XRay.Core
    XRay.XMLParser
    imgui
)
