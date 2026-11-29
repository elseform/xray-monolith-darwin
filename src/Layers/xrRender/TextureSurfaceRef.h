#pragma once

// Adopts the reference returned by CTexture::surface_get(). Consumers borrow
// get() only for this scope; destruction balances the acquisition, including null.
class TextureSurfaceRef
{
    ID3DBaseTexture* surface;
public:
    explicit TextureSurfaceRef(ID3DBaseTexture* acquired) : surface(acquired) {}
    ~TextureSurfaceRef() { if (surface) surface->Release(); }
    TextureSurfaceRef(const TextureSurfaceRef&) = delete;
    TextureSurfaceRef& operator=(const TextureSurfaceRef&) = delete;
    ID3DBaseTexture* get() const { return surface; }
};
