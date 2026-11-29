#pragma once

class CBlender_temporal_motion : public IBlender
{
public:
	virtual LPCSTR getComment() { return "temporal depth and motion preparation"; }
	virtual BOOL canBeDetailed() { return FALSE; }
	virtual BOOL canBeLMAPped() { return FALSE; }
	virtual void Compile(CBlender_Compile& C);

	CBlender_temporal_motion();
	virtual ~CBlender_temporal_motion();
};

class CBlender_temporal_hud : public IBlender
{
public:
	virtual LPCSTR getComment() { return "temporal HUD auxiliary reconstruction"; }
	virtual BOOL canBeDetailed() { return FALSE; }
	virtual BOOL canBeLMAPped() { return FALSE; }
	virtual void Compile(CBlender_Compile& C);
	CBlender_temporal_hud();
};

class CBlender_temporal_output_aux : public IBlender
{
public:
	LPCSTR getComment() override { return "temporal output depth, motion and flags"; }
	BOOL canBeDetailed() override { return FALSE; }
	BOOL canBeLMAPped() override { return FALSE; }
	void Compile(CBlender_Compile& C) override;
	CBlender_temporal_output_aux() { description.CLS = 0; }
};

class CBlender_temporal_distort : public IBlender
{
public:
	LPCSTR getComment() override { return "temporal distortion resample"; }
	BOOL canBeDetailed() override { return FALSE; }
	BOOL canBeLMAPped() override { return FALSE; }
	void Compile(CBlender_Compile& C) override;
	CBlender_temporal_distort() { description.CLS = 0; }
};

class CBlender_temporal_sharpen : public IBlender
{
public:
    LPCSTR getComment() override { return "temporal output sharpening"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
    CBlender_temporal_sharpen() { description.CLS = 0; }
};

class CBlender_temporal_reactive : public IBlender
{
public:
    LPCSTR getComment() override { return "temporal reactive mask"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
    CBlender_temporal_reactive() { description.CLS = 0; }
};

class CBlender_temporal_fog_holdout : public IBlender
{
public:
    LPCSTR getComment() override { return "temporal P2 fog holdout extraction"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
    CBlender_temporal_fog_holdout() { description.CLS = 0; }
};

class CBlender_temporal_world_composite : public IBlender
{
public:
    LPCSTR getComment() override { return "temporal P7 depth-aware world holdout composite"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
    CBlender_temporal_world_composite() { description.CLS = 0; }
};

class CBlender_temporal_world_motion : public IBlender
{
public:
    LPCSTR getComment() override { return "temporal P8 world motion vector unpack"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
    CBlender_temporal_world_motion() { description.CLS = 0; }
};

class CBlender_temporal_distort_composite : public IBlender
{
public:
    LPCSTR getComment() override { return "temporal P9 output distortion composite"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
    CBlender_temporal_distort_composite() { description.CLS = 0; }
};

class CBlender_temporal_scope_blur : public IBlender
{
public:
    LPCSTR getComment() override { return "temporal P9 isolated scope blur"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
    CBlender_temporal_scope_blur() { description.CLS = 0; }
};

class CBlender_temporal_late_mask : public IBlender
{
public:
    LPCSTR getComment() override { return "temporal P9 outputFlags late mask"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
    CBlender_temporal_late_mask() { description.CLS = 0; }
};

class CBlender_temporal_p11_exclude : public IBlender
{
public:
    LPCSTR getComment() override { return "temporal P11 outputFlags presentation exclusion"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
    CBlender_temporal_p11_exclude() { description.CLS = 0; }
};
