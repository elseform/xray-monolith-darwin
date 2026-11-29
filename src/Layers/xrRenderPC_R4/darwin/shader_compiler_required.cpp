// Compiled into Anomaly.DXMT only when XRAY_VKD3D_ROOT did not produce a compiler.
// The playable target must not link the E_NOTIMPL stub; that file belongs to
// XRay.FullLinkHarness alone.
#error "Anomaly.DXMT requires vkd3d. Set XRAY_VKD3D_ROOT. The D3DCompile stub is only for XRay.FullLinkHarness."
