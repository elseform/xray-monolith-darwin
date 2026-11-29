# xrECore - Editor core engine and scene framework
file(GLOB_RECURSE XRECORE_SOURCES CONFIGURE_DEPENDS
    "*.cpp"
    "*.h"
    "*.inl"
)
list(FILTER XRECORE_SOURCES EXCLUDE REGEX "Engine/GameMtlLib\\.cpp$")
list(APPEND XRECORE_SOURCES
    "${CMAKE_SOURCE_DIR}/src/editors/launcher/SetupModel.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/dx10HW.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/dx10StateUtils.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/StateManager/dx10ShaderResourceStateCache.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/StateManager/dx10StateManager.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/StateManager/dx10StateCache.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/StateManager/dx10SamplerStateCache.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/blenders/Blender.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/HWCaps.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/Utils/dxHashHelper.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/dxImGuiRender.cpp"
    "${CMAKE_SOURCE_DIR}/src/3rd party/imgui/backends/imgui_impl_dx11.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/PSLibrary.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/ParticleEffect.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/ParticleGroup.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/ModelPool.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/dxParticleCustom.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/FBasicVisual.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/FVisual.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/FHierrarhyVisual.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/FProgressive.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/FSkinned.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/SkeletonAnimated.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/SkeletonCustom.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/SkeletonRigid.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/SkeletonX.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/R_Backend.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/R_Backend_DBG.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/R_Backend_Runtime.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/R_Backend_hemi.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/R_Backend_tree.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/R_Backend_xform.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/R_DStreams.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/r_constants.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/ResourceManager.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/ResourceManager_Loader.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/ResourceManager_Reset.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/dx10ResourceManager_Resources.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/dx10ResourceManager_Scripting.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/Shader.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/SH_Atomic.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/SH_Constant.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/SH_Matrix.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/dx10SH_RT.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/dx10SH_Texture.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/dx10BufferUtils.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/dx10ConstantBuffer.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/dx10r_constants.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/dx10r_constants_cache.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/StateManager/dx10State.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/Animation.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/DetailModel.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/ETextureParams.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/TextureDescrManager.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/stats_manager.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/tga.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/tss_def.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/xrRender_console.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/blenders/Blender_Palette.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/blenders/Blender_Recorder.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/Blender_Editor_Selection.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/Blender_Editor_Wire.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/Blender_Particle.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/Blender_Recorder_R2.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/Blender_Recorder_StandartBinding.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/Blender_Screen_SET.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/Blender_Recorder_R3.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/dxApplicationRender.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/dxConsoleRender.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/dxDebugRender.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/dxEnvironmentRender.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/dxFontRender.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/dxLensFlareRender.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/dxRainRender.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/dxObjectSpaceRender.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/dxRenderFactory.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/dxStatGraphRender.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/dxStatsRender.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/dxThunderboltDescRender.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/dxThunderboltRender.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/dxUIRender.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/dxUISequenceVideoItem.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/dxUIShader.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/dxWallMarkArray.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/gifPlayer.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/dx10TextureUtils.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/darwin/d3dx_compat.cpp"
)

add_library(xrECore STATIC ${XRECORE_SOURCES})

set_target_properties(xrECore PROPERTIES
    OUTPUT_NAME "XRay.Editor.Core"
    FOLDER "Editors/Core"
)

# Darwin windows.h / windows_base.h shims must beat DXMT. Darwin d3d9.h
# (value types only) must beat DXMT's COM d3d9.h. Same order as XRay.Render.R4.
target_include_directories(xrECore BEFORE PUBLIC
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/darwin/shim"
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/Editor"
    "${CMAKE_CURRENT_SOURCE_DIR}/Engine"
    "${CMAKE_CURRENT_SOURCE_DIR}/WildMagic"
    "${CMAKE_CURRENT_SOURCE_DIR}/../xrEUI"
    "${CMAKE_CURRENT_SOURCE_DIR}/../xrEProps"
    "${CMAKE_CURRENT_SOURCE_DIR}/../Public"
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/blenders"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/StateManager"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/darwin"
    "${CMAKE_SOURCE_DIR}/src/xrEngine"
    "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin"
    "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/shim"
    "${CMAKE_SOURCE_DIR}/src/xrCDB"
    "${CMAKE_SOURCE_DIR}/src/Include"
    "${CMAKE_SOURCE_DIR}/src/3rd party"
    "${CMAKE_SOURCE_DIR}/src/3rd party/imgui"
    "${CMAKE_SOURCE_DIR}/sdk/include"
    "${CMAKE_SOURCE_DIR}/sdk/include/dxsdk"
    "${XRAY_DXMT_ROOT}/include/native/directx"
    "${XRAY_DXMT_ROOT}/include/native/windows"
)

target_compile_definitions(xrECore PUBLIC
    XR_EDITOR_NEW
    _EDITOR
    USE_DX11
    REDITOR=1
    XRECORE_EXPORTS
)

target_compile_options(xrECore PRIVATE
    -UXRAY_NO_DEVICE_MATH
    -fdelayed-template-parsing
    -ferror-limit=0
    -include${CMAKE_SOURCE_DIR}/src/xrPlatform_Darwin.h
    -include${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/darwin/shim/r4_sal.h
    -include${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/darwin/shim/r4_win32_compat.h
)

target_link_libraries(xrECore PUBLIC
    xrEUI
    xrEProps
    XRay.Core
    XRay.Collision
    XRay.Physics
    XRay.Sound
    XRay.Engine
    lua_extensions
    XRay.DdsLoader
    XRay.TextureExport
)

if(TARGET XRay.Vkd3dShader)
    target_sources(xrECore PRIVATE "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/darwin/d3dcompiler_vkd3d.cpp")
    target_link_libraries(xrECore PUBLIC XRay.Vkd3dShader)
    target_include_directories(xrECore PRIVATE "${XRAY_VKD3D_ROOT}/include")
endif()

if(EXISTS "/opt/homebrew/lib/libvorbisenc.dylib")
    target_link_libraries(xrECore PUBLIC
        "/opt/homebrew/lib/libvorbisenc.dylib"
        "/opt/homebrew/lib/libvorbis.dylib")
endif()
