#include "stdafx.h"
#include "igame_level.h"
#include "x_ray.h"

#include "gamefont.h"
#include "fDemoRecord.h"
#include "xr_ioconsole.h"
#include "xr_input.h"
#include "xr_object.h"
#include "render.h"
#include "CustomHUD.h"
#include "CameraManager.h"
#include "../xrGame/UICursor.h"
#include <imgui.h>
extern BOOL g_bDisableRedText;
static Flags32 s_hud_flag = {0};
static Flags32 s_dev_flags = {0};

BOOL stored_weapon;
BOOL stored_cross;
BOOL stored_red_text;

CDemoRecord* xrDemoRecord = 0;
CDemoRecord* CDemoRecord::s_editor = nullptr;

static bool demo_sidecar_path(const char* demo_path, LPSTR out, u32 out_size)
{
	if (!demo_path || !demo_path[0])
		return false;
	const u32 n = xr_strlen(demo_path);
	if (n + 4 >= out_size)
		return false;
	xr_strcpy(out, out_size, demo_path);
	xr_strcat(out, out_size, ".txt");
	return true;
}

static const char* sidecar_value(char* line)
{
	while (*line == ' ' || *line == '\t')
		line++;
	if (*line == 0 || *line == '#')
		return nullptr;
	char* value = line;
	while (*value && *value != ' ' && *value != '\t')
		value++;
	if (*value == 0)
		return nullptr;
	*value++ = 0;
	while (*value == ' ' || *value == '\t')
		value++;
	return *value ? value : nullptr;
}

bool demo_read_sidecar(const char* demo_path, DemoSidecar& out)
{
	out.has_seconds = false;
	out.seconds = 1.f;
	string_path path;
	if (!demo_sidecar_path(demo_path, path, sizeof(path)) || !FS.exist(path))
		return false;
	IReader* file = FS.r_open(path);
	if (!file)
		return false;
	const u32 n = file->length();
	xr_vector<char> text(n + 1);
	if (n)
		CopyMemory(text.data(), file->pointer(), n);
	text[n] = 0;
	FS.r_close(file);

	char* cursor = text.data();
	while (*cursor)
	{
		char* line = cursor;
		while (*cursor && *cursor != '\n' && *cursor != '\r')
			cursor++;
		const char break_char = *cursor;
		*cursor = 0;
		if (break_char)
		{
			cursor++;
			if (break_char == '\r' && *cursor == '\n')
				cursor++;
		}
		char* key = line;
		while (*key == ' ' || *key == '\t')
			key++;
		const char* value = sidecar_value(key);
		if (!value)
			continue;
		if (xr_strcmp(key, "seconds") == 0)
		{
			out.has_seconds = true;
			out.seconds = clampr(float(atof(value)), 0.05f, 30.f);
		}
	}
	return true;
}
CDemoRecord::force_position CDemoRecord::g_position = { false, {0, 0, 0} };
CDemoRecord::force_direction CDemoRecord::g_direction = {false, {0, 0, 0}};

Fbox curr_lm_fbox;

void setup_lm_screenshot_matrices()
{
	psHUD_Flags.assign(0);

	// build camera matrix
	Fbox bb = curr_lm_fbox;
	bb.getcenter(Device.vCameraPosition);

	Device.vCameraDirection.set(0.f, -1.f, 0.f);
	Device.vCameraTop.set(0.f, 0.f, 1.f);
	Device.vCameraRight.set(1.f, 0.f, 0.f);
	Device.mView.build_camera_dir(Device.vCameraPosition, Device.vCameraDirection, Device.vCameraTop);

	bb.xform(Device.mView);
	// build project matrix
	Device.mProject.build_projection_ortho(bb.max.x - bb.min.x,
	                                       bb.max.y - bb.min.y,
	                                       bb.min.z,
	                                       bb.max.z);
}

Fbox get_level_screenshot_bound()
{
	Fbox res = g_pGameLevel->ObjectSpace.GetBoundingVolume();
	if (g_pGameLevel->pLevel->section_exist("level_map"))
	{
		Fvector4 res2d = g_pGameLevel->pLevel->r_fvector4("level_map", "bound_rect");
		res.min.x = res2d.x;
		res.min.z = res2d.y;

		res.max.x = res2d.z;
		res.max.z = res2d.w;
	}

	return res;
}

void _InitializeFont(CGameFont*& F, LPCSTR section, u32 flags);

CDemoRecord::CDemoRecord(const char* name, float life_time, BOOL return_ctrl_inputs) : CEffectorCam(cefDemo, life_time/*,FALSE*/)
{
	stored_red_text = g_bDisableRedText;
	g_bDisableRedText = TRUE;
	m_iLMScreenshotFragment = -1;
	/*
	 stored_weapon = psHUD_Flags.test(HUD_WEAPON);
	 stored_cross = psHUD_Flags.test(HUD_CROSSHAIR);
	 psHUD_Flags.set(HUD_WEAPON, FALSE);
	 psHUD_Flags.set(HUD_CROSSHAIR, FALSE);
	 */
	m_b_redirect_input_to_level = false;
	// Points stay in memory and are written on exit or Save, so an existing demo is
	// only replaced once something was recorded.
	xr_strcpy(m_file_name, sizeof(m_file_name), name);
	m_valid = true;
	m_editor = false;
	m_dirty = false;
	m_selected = -1;
	m_preview = false;
	m_preview_time = 0.f;
	m_fly_scale = 1.f;
	m_seconds_per_point = 1.f;
	isInputBlocked = FALSE;
	pDemoRecords = nullptr;
	if (m_valid)
	{
		g_position.set_position = false;
		IR_Capture(); // capture input
		m_Camera.invert(Device.mView);
		m_fCameraBoundary = 100.f;

		// parse yaw
		Fvector& dir = m_Camera.k;
		Fvector DYaw;
		DYaw.set(dir.x, 0.f, dir.z);
		DYaw.normalize_safe();
		if (DYaw.x < 0) m_HPB.x = acosf(DYaw.z);
		else m_HPB.x = 2 * PI - acosf(DYaw.z);

		// parse pitch
		dir.normalize_safe();
		m_HPB.y = asinf(dir.y);
		m_HPB.z = 0;

		if (return_ctrl_inputs) {
			// Set the camera position behind the actor's position
			m_Actor_Position.set(m_Camera.c.x, m_Camera.c.y, m_Camera.c.z);

			// Move the camera a bit in front of the actor
			float distanceInFrontOfActor = 3.0f; // Set this to the desired distance
			Fvector cameraOffset = m_Camera.k;
			cameraOffset.mul(-distanceInFrontOfActor); // Note the negative sign
			m_Camera.c.add(m_Actor_Position, cameraOffset);

			// Turn the camera towards the actor
			// m_Camera.k.invert();
			m_Position.set(m_Camera.c);
		} else {
			// Set the camera position to the actor's position
			m_Position.set(m_Camera.c);
			m_Actor_Position.set(m_Camera.c.x, m_Camera.c.y, m_Camera.c.z);
		}
		m_fGroundPosition = m_Actor_Position.y - 1.0f;
		m_vVelocity.set(0, 0, 0);
		m_vAngularVelocity.set(0, 0, 0);

		m_vT.set(0, 0, 0);
		m_vR.set(0, 0, 0);
		m_bMakeCubeMap = FALSE;
		m_bMakeScreenshot = FALSE;
		m_bMakeLevelMap = FALSE;
		return_ctrl_inputs = FALSE;
		m_CameraBoundaryEnabled = FALSE;
		m_fSpeed0 = pSettings->r_float("demo_record", "speed0");
		m_fSpeed1 = pSettings->r_float("demo_record", "speed1");
		m_fSpeed2 = pSettings->r_float("demo_record", "speed2");
		m_fSpeed3 = pSettings->r_float("demo_record", "speed3");
		m_fAngSpeed0 = pSettings->r_float("demo_record", "ang_speed0");
		m_fAngSpeed1 = pSettings->r_float("demo_record", "ang_speed1");
		m_fAngSpeed2 = pSettings->r_float("demo_record", "ang_speed2");
		m_fAngSpeed3 = pSettings->r_float("demo_record", "ang_speed3");
	} else
	{
		fLifeTime = -1;
	}
}

CDemoRecord::CDemoRecord(const char* name, xr_unordered_set<CDemoRecord*>* pDemoRecords, BOOL isInputBlocked, float life_time, BOOL return_ctrl_inputs, BOOL edit_existing) : CDemoRecord(name, life_time, return_ctrl_inputs)
{
	pDemoRecords->insert(this);
	this->pDemoRecords = pDemoRecords;
	this->isInputBlocked = isInputBlocked;
	this->return_ctrl_inputs = return_ctrl_inputs;
	if (!m_valid) {
		StopDemo();
	}
	m_editor = !isInputBlocked && !return_ctrl_inputs;
	if (edit_existing)
	{
		IReader* fs = FS.exist(m_file_name) ? FS.r_open(m_file_name) : nullptr;
		const u32 size = fs ? fs->length() : 0;
		if (!fs || size == 0 || size % sizeof(Fmatrix) != 0)
		{
			Msg("! demo_edit: can't open demo [%s]", m_file_name);
			if (fs) FS.r_close(fs);
			StopDemo();
		}
		else
		{
			m_points.resize(size / sizeof(Fmatrix));
			CopyMemory(m_points.data(), fs->pointer(), size);
			FS.r_close(fs);
			m_selected = 0;
			SetCameraFromView(m_points[0]);
			Msg("* demo_edit: [%s], %u points", m_file_name, (u32)m_points.size());
		}
	}
	if (m_editor)
		s_editor = this;
	if (m_editor && m_valid && fLifeTime >= 0)
		LoadSidecar();
	// when demo_record is launched, mouse controls are redirected to camera movements, so we hide the cursor
	GetUICursor().Hide();
}

void CDemoRecord::StopDemo() {
	fLifeTime = -1;
	if (pDemoRecords) {
		pDemoRecords->erase(this);
	}
}

void CDemoRecord::EnableReturnCtrlInputs() {
	return_ctrl_inputs = TRUE;
}
void CDemoRecord::SetCameraBoundary(float boundary) {
	m_CameraBoundaryEnabled = TRUE;
	m_fCameraBoundary = boundary;
}
CDemoRecord::~CDemoRecord()
{
	if (s_editor == this)
		s_editor = nullptr;
	if (m_valid)
	{
		IR_Release(); // release input
		if (m_dirty)
			Save();
	}
	if (pDemoRecords) {
		pDemoRecords->erase(this);
	}
	g_bDisableRedText = stored_red_text;

	Device.seqRender.Remove(this);
}

// +X, -X, +Y, -Y, +Z, -Z
static Fvector cmNorm[6] = {
	{0.f, 1.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 0.f, -1.f}, {0.f, 0.f, 1.f}, {0.f, 1.f, 0.f}, {0.f, 1.f, 0.f}
};
static Fvector cmDir[6] = {
	{1.f, 0.f, 0.f}, {-1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, -1.f, 0.f}, {0.f, 0.f, 1.f}, {0.f, 0.f, -1.f}
};


void CDemoRecord::MakeScreenshotFace()
{
	switch (m_Stage)
	{
	case 0:
		s_hud_flag.assign(psHUD_Flags);
		psHUD_Flags.assign(0);
		break;
	case 1:
		Render->Screenshot();
		psHUD_Flags.assign(s_hud_flag);
		m_bMakeScreenshot = FALSE;
		break;
	}
	m_Stage++;
}


void GetLM_BBox(Fbox& bb, INT Step)
{
	float half_x = bb.min.x + (bb.max.x - bb.min.x) / 2;
	float half_z = bb.min.z + (bb.max.z - bb.min.z) / 2;
	switch (Step)
	{
	case 0:
		{
			bb.max.x = half_x;
			bb.min.z = half_z;
		}
		break;
	case 1:
		{
			bb.min.x = half_x;
			bb.min.z = half_z;
		}
		break;
	case 2:
		{
			bb.max.x = half_x;
			bb.max.z = half_z;
		}
		break;
	case 3:
		{
			bb.min.x = half_x;
			bb.max.z = half_z;
		}
		break;
	default:
		{
		}
		break;
	}
};

void CDemoRecord::MakeLevelMapProcess()
{
	switch (m_Stage)
	{
	case 0:
		{
			s_dev_flags = psDeviceFlags;
			s_hud_flag.assign(psHUD_Flags);
			psDeviceFlags.zero();
			psDeviceFlags.set(rsClearBB | rsDrawStatic, TRUE);
		}
		break;

	case DEVICE_RESET_PRECACHE_FRAME_COUNT + 30:
		{
			setup_lm_screenshot_matrices();

			string_path tmp;
			if (m_iLMScreenshotFragment == -1)
				xr_sprintf(tmp, sizeof(tmp), "map_%s", *g_pGameLevel->name());
			else
				xr_sprintf(tmp, sizeof(tmp), "map_%s#%d", *g_pGameLevel->name(), m_iLMScreenshotFragment);

			if (m_iLMScreenshotFragment != -1)
			{
				++m_iLMScreenshotFragment;

				if (m_iLMScreenshotFragment != 4)
				{
					curr_lm_fbox = get_level_screenshot_bound();
					GetLM_BBox(curr_lm_fbox, m_iLMScreenshotFragment);
					m_Stage -= 20;
				}
			}

			Render->Screenshot(IRender_interface::SM_FOR_LEVELMAP, tmp);

			if (m_iLMScreenshotFragment == -1 || m_iLMScreenshotFragment == 4)
			{
				psHUD_Flags.assign(s_hud_flag);

				BOOL bDevReset = !psDeviceFlags.equal(s_dev_flags, rsFullscreen);
				psDeviceFlags = s_dev_flags;
				m_bMakeLevelMap = FALSE;
				m_iLMScreenshotFragment = -1;
			}
		}
		break;
	default:
		{
			setup_lm_screenshot_matrices();
		}
		break;
	}
	m_Stage++;
}

void CDemoRecord::MakeCubeMapFace(Fvector& D, Fvector& N)
{
	string32 buf;
	switch (m_Stage)
	{
	case 0:
		N.set(cmNorm[m_Stage]);
		D.set(cmDir[m_Stage]);
		s_hud_flag.assign(psHUD_Flags);
		psHUD_Flags.assign(0);
		break;
	case 1:
	case 2:
	case 3:
	case 4:
	case 5:
		N.set(cmNorm[m_Stage]);
		D.set(cmDir[m_Stage]);
		Render->Screenshot(IRender_interface::SM_FOR_CUBEMAP, itoa(m_Stage, buf, 10));
		break;
	case 6:
		Render->Screenshot(IRender_interface::SM_FOR_CUBEMAP, itoa(m_Stage, buf, 10));
		N.set(m_Camera.j);
		D.set(m_Camera.k);
		psHUD_Flags.assign(s_hud_flag);
		m_bMakeCubeMap = FALSE;
		break;
	}
	m_Stage++;
}

BOOL CDemoRecord::ProcessCam(SCamEffectorInfo& info)
{
	info.dont_apply = false;
	if (!m_valid) return TRUE;

	m_Starting_Position.set(m_Position.x, m_Position.y, m_Position.z);

	if (m_bMakeScreenshot)
	{
		MakeScreenshotFace();
		// update camera
		info.n.set(m_Camera.j);
		info.d.set(m_Camera.k);
		info.p.set(m_Camera.c);
	}
	else if (m_bMakeLevelMap)
	{
		MakeLevelMapProcess();
		info.dont_apply = true;
	}
	else if (m_bMakeCubeMap)
	{
		MakeCubeMapFace(info.d, info.n);
		info.p.set(m_Camera.c);
		info.fAspect = 1.f;
	}
	else if (m_preview)
	{
		Fmatrix view;
		if (!PreviewView(view))
			StopPreview();
		else
		{
			Fmatrix cam;
			cam.invert(view);
			info.n.set(cam.j);
			info.d.set(cam.k);
			info.p.set(cam.c);
		}
		if (m_preview)
			return TRUE;
		info.n.set(m_Camera.j);
		info.d.set(m_Camera.k);
		info.p.set(m_Camera.c);
	}
	else
	{
		if (IR_GetKeyState(DIK_F1))
		{
			pApp->pFontSystem->SetColor(color_rgba(255, 0, 0, 255));
			pApp->pFontSystem->SetAligment(CGameFont::alCenter);
			pApp->pFontSystem->OutSetI(0, -.05f);
			pApp->pFontSystem->OutNext("%s", "RECORDING");
			pApp->pFontSystem->OutNext("Key frames count: %d", (int)m_points.size());
			pApp->pFontSystem->SetAligment(CGameFont::alLeft);
			pApp->pFontSystem->OutSetI(-0.2f, +.05f);
			pApp->pFontSystem->OutNext("SPACE");
			pApp->pFontSystem->OutNext("BACK");
			pApp->pFontSystem->OutNext("ESC");
			pApp->pFontSystem->OutNext("F11");
			pApp->pFontSystem->OutNext("LCONTROL+F11");
			pApp->pFontSystem->OutNext("F12");
			pApp->pFontSystem->OutNext("DELETE");
			pApp->pFontSystem->SetAligment(CGameFont::alLeft);
			pApp->pFontSystem->OutSetI(0, +.05f);
			pApp->pFontSystem->OutNext("= Append Key");
			pApp->pFontSystem->OutNext("= Cube Map");
			pApp->pFontSystem->OutNext("= Quit");
			pApp->pFontSystem->OutNext(m_editor ? "= Editor" : "= Level Map ScreenShot");
			pApp->pFontSystem->OutNext("= Level Map ScreenShot(High Quality)");
			pApp->pFontSystem->OutNext("= ScreenShot");
			pApp->pFontSystem->OutNext("= Undo Last Key");
		}

		m_vVelocity.lerp(m_vVelocity, m_vT, 0.3f);
		m_vAngularVelocity.lerp(m_vAngularVelocity, m_vR, 0.3f);

		float speed = m_fSpeed1, ang_speed = m_fAngSpeed1;

		if (IR_GetKeyState(DIK_LSHIFT))
		{
			speed = m_fSpeed0;
			ang_speed = m_fAngSpeed0;
		}
		else if (IR_GetKeyState(DIK_LALT))
		{
			speed = m_fSpeed2;
			ang_speed = m_fAngSpeed2;
		}
		else if (IR_GetKeyState(DIK_LCONTROL))
		{
			speed = m_fSpeed3;
			ang_speed = m_fAngSpeed3;
		}
		speed *= m_fly_scale;

		m_vT.mul(m_vVelocity, Device.fTimeDelta * speed);
		m_vR.mul(m_vAngularVelocity, Device.fTimeDelta * ang_speed);

		m_HPB.x -= m_vR.y;
		m_HPB.y -= m_vR.x;
		m_HPB.z += m_vR.z;
		if (g_position.set_position)
		{
			m_Position.set(g_position.p);
			g_position.set_position = false;
		}
		else
			g_position.p.set(m_Position);

		if (g_direction.set_direction)
		{
			m_HPB.set(g_direction.d);
			g_direction.set_direction = false;
		} else
			g_direction.d.set(m_Position);
		// move
		Fvector vmove;

		vmove.set(m_Camera.k);
		vmove.normalize_safe();
		vmove.mul(m_vT.z);
		m_Position.add(vmove);

		vmove.set(m_Camera.i);
		vmove.normalize_safe();
		vmove.mul(m_vT.x);
		m_Position.add(vmove);

		vmove.set(m_Camera.j);
		vmove.normalize_safe();
		vmove.mul(m_vT.y);
		m_Position.add(vmove);

		if (m_CameraBoundaryEnabled)
		{
			float x = m_Position.x;
			float y = m_Position.y;
			float z = m_Position.z;
			// let's check if we're out of bound
			if (_abs(m_Position.x - m_Actor_Position.x) > m_fCameraBoundary)
			{
				x = m_Starting_Position.x;
			}
			if (_abs(m_Position.y - m_Actor_Position.y) > m_fCameraBoundary)
			{
				y = m_Starting_Position.y;
			}
			if (_abs(m_Position.z - m_Actor_Position.z) > m_fCameraBoundary)
			{
				z = m_Starting_Position.z;
			}
			// fake ground collision check
			if (m_Position.y < m_fGroundPosition) {
				y = m_Starting_Position.y;
			}
			m_Position.set(x, y, z);
		}

		m_Camera.setHPB(m_HPB.x, m_HPB.y, m_HPB.z);
		m_Camera.translate_over(m_Position);
		// update camera
		info.n.set(m_Camera.j);
		info.d.set(m_Camera.k);
		info.p.set(m_Camera.c);

		fLifeTime -= Device.fTimeDelta;
		if (fLifeTime < 0) {
			StopDemo();
		}

		m_vT.set(0, 0, 0);
		m_vR.set(0, 0, 0);
	}
	return TRUE;
}

extern int mouse_button_2_key[];

void CDemoRecord::IR_OnMousePress(int btn)
{
	IR_OnKeyboardPress(mouse_button_2_key[btn]);
}

void CDemoRecord::IR_OnMouseRelease(int btn)
{
	IR_OnKeyboardRelease(mouse_button_2_key[btn]);
}

void CDemoRecord::IR_OnMouseWheel(int direction)
{
	if (m_b_redirect_input_to_level)
	{
		g_pGameLevel->IR_OnMouseWheel(direction);
		return;
	}
	if (!m_editor || Device.imgui_shown() || direction == 0)
		return;
	const float step = direction > 0 ? 1.1f : (1.f / 1.1f);
	const int notches = _abs(direction);
	float scale = m_fly_scale;
	for (int i = 0; i < notches; i++)
		scale *= step;
	m_fly_scale = clampr(scale, 0.05f, 20.f);
}

void CDemoRecord::IR_OnKeyboardPress(int dik)
{
	if (isInputBlocked) {
		if (dik == DIK_PAUSE)
			Device.Pause(!Device.Paused(), TRUE, TRUE, "demo_record");
		if (dik == DIK_GRAVE)
			Console->Show();
		if (dik == DIK_ESCAPE)
			Console->Execute("main_menu on");
	} else {
		// Added dik == DIK_RCONTROL as extra keybind to support keyboards with no numpad
		// Added dik == DIK_TAB as extra keybind that can also be used if return_ctrl_inputs is enabled. This key press event can be captured by the Demo Record invoker 
		if (dik == DIK_MULTIPLY || dik == DIK_RCONTROL || (dik == DIK_TAB && return_ctrl_inputs)) m_b_redirect_input_to_level = !m_b_redirect_input_to_level;

		if (m_b_redirect_input_to_level)
		{
			// control inputs are redirected to the invoker
			if (return_ctrl_inputs) {
				// if the invoker is a script that launched demo_record with return_ctrl_inputs enabled we show the cursor
				GetUICursor().Show();
			}
			g_pGameLevel->IR_OnKeyboardPress(dik);
			return;
		} else {
			if (GetUICursor().IsVisible()) {
				// mouse controls are back to the camera movements, so we hide the cursor
				GetUICursor().Hide();
			}
			// we end up here if controls have not been redirected to the invoker
			// if we launched demo_record_return_ctrl_inputs we return the event DIK_TAB key press also to the invoker 
			if (dik == DIK_TAB && return_ctrl_inputs) {
				// Sends upstream the DIK_TAB keyboard press event. This key toggles controls between demo_record and its launcher (game console or script)
				// upon relinquishing the controls (to gameconsole/scripts), if the DIK_TAB key is pressed (captured by DemoRecord regardless) we end up here 
				// but we like to let know the invoker that the DIK_TAB key was pressed and controls are back into DemoRecord hands
				g_pGameLevel->IR_OnKeyboardPress(dik);
				return;
			}
		}

		if (dik == DIK_GRAVE)
			Console->Show();
		if (dik == DIK_ESCAPE) {
			StopDemo();
			// if we launched demo_record_return_ctrl_inputs we return the event ESCAPE key press also to the launcher entity
			if (return_ctrl_inputs) {
				// we also show the cursor
				GetUICursor().Show();
				// sends upstream the DIK_ESCAPE keyboard press event. This key quit demo_record and returns controls to its launcher (game console or script)
				// This can help scripts that execute command demo_record_photomode to know when the demo_record has exited
				g_pGameLevel->IR_OnKeyboardPress(dik);
			}
		}
		//Alundaio: Teleport to demo cam
		//#ifndef MASTER_GOLD
		if (dik == DIK_RETURN)
		{
			if (Core.isDebug())
			{
				if (g_pGameLevel->CurrentEntity())
				{
					g_pGameLevel->CurrentEntity()->ForceTransform(m_Camera);
					StopDemo();
				}
			}
		}
		//#endif // #ifndef MASTER_GOLD
		//-Alundaio

		if (dik == DIK_PAUSE)
			Device.Pause(!Device.Paused(), TRUE, TRUE, "demo_record");

		if (Device.imgui_shown()) return;
		if (m_preview)
		{
			// Any action key ends the preview where it is.
			if (dik == DIK_SPACE || dik == DIK_DELETE) StopPreview();
			return;
		}
		if (dik == DIK_SPACE) RecordKey();
		if (dik == DIK_DELETE) UndoKey();
		if (dik == DIK_BACK) MakeCubemap();
		if (dik == DIK_F11)
		{
			if (IR_GetKeyState(DIK_LCONTROL))
				MakeLevelMapScreenshot(TRUE);
			else if (m_editor)
				Device.imgui().Show(true);
			else
				MakeLevelMapScreenshot(FALSE);
		}
		if (dik == DIK_F12) MakeScreenshot();
	}
}

void CDemoRecord::IR_OnKeyboardRelease(int dik)
{
	if (isInputBlocked) return;
	if (m_b_redirect_input_to_level) {
		g_pGameLevel->IR_OnKeyboardRelease(dik);
	} else {
		if (dik == DIK_F12 && return_ctrl_inputs) {
			// if demo_record_return_ctrl_inputs is enabled we return the event F12 key release also to the launcher entity
			g_pGameLevel->IR_OnKeyboardRelease(dik);
		}
	}
}

static void update_whith_timescale(Fvector& v, const Fvector& v_delta)
{
	VERIFY(!fis_zero(Device.time_factor()));
	float scale = 1.f / Device.time_factor();
	v.mad(v, v_delta, scale);
}


void CDemoRecord::IR_OnKeyboardHold(int dik)
{
	if (isInputBlocked) return;
	if (m_b_redirect_input_to_level)
	{
		g_pGameLevel->IR_OnKeyboardHold(dik);
		return;
	}
	Fvector vT_delta = Fvector().set(0, 0, 0);
	Fvector vR_delta = Fvector().set(0, 0, 0);

	switch (dik)
	{
	case DIK_A:
	case DIK_NUMPAD1:
	case DIK_LEFT:
		vT_delta.x -= 1.0f;
		break; // Slide Left
	case DIK_D:
	case DIK_NUMPAD3:
	case DIK_RIGHT:
		vT_delta.x += 1.0f;
		break; // Slide Right
	case DIK_S:
		vT_delta.y -= 1.0f;
		break; // Slide Down
	case DIK_W:
		vT_delta.y += 1.0f;
		break; // Slide Up
		// rotate
	case DIK_NUMPAD2:
		vR_delta.x -= 1.0f;
		break; // Pitch Down
	case DIK_NUMPAD8:
		vR_delta.x += 1.0f;
		break; // Pitch Up
	case DIK_E:
	case DIK_NUMPAD6:
		vR_delta.y += 1.0f;
		break; // Turn Left
	case DIK_Q:
	case DIK_NUMPAD4:
		vR_delta.y -= 1.0f;
		break; // Turn Right
	case DIK_C: // Added DIK_C as extra keybind to support keyboards with no numpad
	case DIK_NUMPAD9:
		vR_delta.z -= 2.0f;
		break; // tilt Right
	case DIK_Z: // Added DIK_Z as extra keybind to support keyboards with no numpad
	case DIK_NUMPAD7:
		vR_delta.z += 2.0f;
		break; // tilt left
	}

	update_whith_timescale(m_vT, vT_delta);
	update_whith_timescale(m_vR, vR_delta);
}

void CDemoRecord::IR_OnMouseMove(int dx, int dy)
{
	if (isInputBlocked) return;
	if (m_b_redirect_input_to_level)
	{
		g_pGameLevel->IR_OnMouseMove(dx, dy);
		return;
	}

	Fvector vR_delta = Fvector().set(0, 0, 0);

	float scale = .5f; //psMouseSens;
	if (dx || dy)
	{
		vR_delta.y += float(dx) * scale; // heading
		vR_delta.x += ((psMouseInvert.test(1)) ? -1 : 1) * float(dy) * scale * (3.f / 4.f); // pitch
	}
	update_whith_timescale(m_vR, vR_delta);
}

void CDemoRecord::IR_OnMouseHold(int btn)
{
	if (isInputBlocked) return;
	if (m_b_redirect_input_to_level)
	{
		g_pGameLevel->IR_OnMouseHold(btn);
		return;
	}
	Fvector vT_delta = Fvector().set(0, 0, 0);
	switch (btn)
	{
	case 0:
		vT_delta.z += 1.0f;
		break; // Move Backward
	case 1:
		vT_delta.z -= 1.0f;
		break; // Move Forward
	}
	update_whith_timescale(m_vT, vT_delta);
}

void CDemoRecord::CurrentView(Fmatrix& view) const
{
	view.invert(m_Camera);
}

void CDemoRecord::SetCameraFromView(const Fmatrix& view)
{
	m_Camera.invert(view);
	m_Position.set(m_Camera.c);
	m_Camera.getHPB(m_HPB.x, m_HPB.y, m_HPB.z);
	g_position.set_position = false;
	g_direction.set_direction = false;
	m_vVelocity.set(0, 0, 0);
	m_vAngularVelocity.set(0, 0, 0);
}

void CDemoRecord::RecordKey()
{
	Fmatrix view;
	CurrentView(view);
	m_points.push_back(view);
	m_selected = int(m_points.size()) - 1;
	m_dirty = true;
}

void CDemoRecord::UndoKey()
{
	if (m_points.empty()) return;
	m_points.pop_back();
	if (m_selected >= int(m_points.size()))
		m_selected = int(m_points.size()) - 1;
	m_dirty = true;
}

void CDemoRecord::Save()
{
	_unlink(xr_native_path(m_file_name));
	IWriter* w = FS.w_open(m_file_name);
	if (!w)
	{
		Msg("! Can't write demo [%s]", m_file_name);
		return;
	}
	if (!m_points.empty())
		w->w(m_points.data(), u32(m_points.size() * sizeof(Fmatrix)));
	FS.w_close(w);
	m_dirty = false;
	if (m_editor)
		WriteSidecar();
	Msg("* Demo saved: [%s], %u points", m_file_name, (u32)m_points.size());
}

void CDemoRecord::LoadSidecar()
{
	DemoSidecar side;
	if (!demo_read_sidecar(m_file_name, side))
		return;
	if (side.has_seconds)
		m_seconds_per_point = side.seconds;
}

void CDemoRecord::WriteSidecar() const
{
	string_path path;
	if (!demo_sidecar_path(m_file_name, path, sizeof(path)))
		return;
	IWriter* file = FS.w_open(path);
	if (!file)
	{
		Msg("! Can't write demo settings [%s]", path);
		return;
	}
	string64 seconds;
	xr_sprintf(seconds, "seconds %.4f", m_seconds_per_point);
	file->w_string(seconds);
	FS.w_close(file);
}

// Same timing and spline as CDemoPlay. One second per point unless the sidecar
// says otherwise. Playback starts between points 1 and 2, so starting "at" point s means s-1.

void spline1(float t, Fvector* p, Fvector* ret);

static void demo_spline_view(const xr_vector<Fmatrix>& seq, float p, Fmatrix& view)
{
	const int count = int(seq.size());
	float ip;
	const float t = modff(p, &ip);
	const int f1 = iFloor(ip) % count;
	const int f2 = (f1 + 1) % count;
	const int f3 = (f2 + 1) % count;
	const int f4 = (f3 + 1) % count;
	const Fmatrix* m[4] = {&seq[f1], &seq[f2], &seq[f3], &seq[f4]};
	view = seq[f1];
	for (int i = 0; i < 4; i++)
	{
		Fvector v[4];
		for (int k = 0; k < 4; k++)
			v[k].set(m[k]->m[i][0], m[k]->m[i][1], m[k]->m[i][2]);
		spline1(t, v, (Fvector*)&view.m[i][0]);
	}
}

void CDemoRecord::StartPreview(int from)
{
	if (m_points.size() < 2) return;
	from = _max(from, 0);
	m_preview_time = float(_max(from - 1, 0)) * m_seconds_per_point;
	m_preview = true;
}

bool CDemoRecord::PreviewView(Fmatrix& view)
{
	if (m_points.size() < 2) return false;
	m_preview_time += Device.fTimeDelta;
	const float p = m_preview_time / m_seconds_per_point;
	if (p >= float(m_points.size())) return false;
	demo_spline_view(m_points, p, view);
	m_selected = _min(iFloor(p) + 1, int(m_points.size()) - 1);
	return true;
}

void CDemoRecord::StopPreview()
{
	if (!m_preview) return;
	m_preview = false;
	const float p = _min(m_preview_time / m_seconds_per_point, float(m_points.size()) - 0.001f);
	Fmatrix view;
	demo_spline_view(m_points, p, view);
	SetCameraFromView(view);
}

static float demo_clip_w(const Fmatrix& full, const Fvector& p)
{
	return p.x * full._14 + p.y * full._24 + p.z * full._34 + full._44;
}

static bool demo_project(const Fmatrix& full, const Fvector& pos, ImVec2& out)
{
	if (demo_clip_w(full, pos) <= 0.05f) return false;
	Fvector4 h;
	full.transform(h, pos);
	const ImVec2 size = ImGui::GetIO().DisplaySize;
	out.x = (h.x * 0.5f + 0.5f) * size.x;
	out.y = (0.5f - h.y * 0.5f) * size.y;
	return true;
}

static bool demo_project_segment(const Fmatrix& full, Fvector a, Fvector b, ImVec2& out_a, ImVec2& out_b)
{
	constexpr float near_w = 0.05f;
	const float wa = demo_clip_w(full, a);
	const float wb = demo_clip_w(full, b);
	if (wa <= near_w && wb <= near_w) return false;
	if (wa < near_w)
		a.lerp(a, b, (near_w - wa) / (wb - wa));
	else if (wb < near_w)
		b.lerp(b, a, (near_w - wb) / (wa - wb));
	return demo_project(full, a, out_a) && demo_project(full, b, out_b);
}

void CDemoRecord::DrawOverlay()
{
	ImDrawList* draw = ImGui::GetForegroundDrawList();
	Fmatrix full;
	full.mul(Device.mProject, Device.mView);

	const ImU32 line_color = IM_COL32(255, 200, 40, 200);
	for (size_t i = 1; i < m_points.size(); i++)
	{
		Fmatrix cam_a, cam_b;
		cam_a.invert(m_points[i - 1]);
		cam_b.invert(m_points[i]);
		ImVec2 a, b;
		if (demo_project_segment(full, cam_a.c, cam_b.c, a, b))
			draw->AddLine(a, b, line_color, 2.f);
	}
	for (size_t i = 0; i < m_points.size(); i++)
	{
		Fmatrix cam;
		cam.invert(m_points[i]);
		ImVec2 pt;
		if (!demo_project(full, cam.c, pt)) continue;
		const bool selected = int(i) == m_selected;
		draw->AddCircleFilled(pt, selected ? 7.f : 5.f, selected ? IM_COL32(80, 220, 255, 255) : IM_COL32(255, 200, 40, 255));
		string16 label;
		xr_sprintf(label, "%u", (u32)i);
		draw->AddText(ImVec2(pt.x + 8.f, pt.y - 8.f), IM_COL32(255, 255, 255, 255), label);
	}

	const char* name = m_file_name;
	for (const char* c = m_file_name; *c; c++)
		if (*c == '/' || *c == '\\') name = c + 1;
	string256 status;
	xr_sprintf(status, "%s%s: %u points, %.1f s, fly %.2fx%s%s", m_preview ? "PREVIEW " : "",
	           name,
	           (u32)m_points.size(), float(m_points.size()) * m_seconds_per_point, m_fly_scale,
	           m_dirty ? " (unsaved)" : "", Device.imgui_shown() ? "" : "   F11: editor");
	draw->AddText(ImVec2(20.f, 20.f), IM_COL32(255, 255, 255, 255), status);
}

void CDemoRecord::DrawPanel()
{
	ImGui::SetNextWindowSize(ImVec2(320.f, 460.f), ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("Demo editor"))
	{
		ImGui::End();
		return;
	}
	const int count = int(m_points.size());
	if (m_selected >= count) m_selected = count - 1;
	ImGui::Text("%d points, %.1f s playback", count, float(count) * m_seconds_per_point);
	ImGui::SliderFloat("Fly speed", &m_fly_scale, 0.05f, 20.f, "%.2fx", ImGuiSliderFlags_Logarithmic);
	float seconds = m_seconds_per_point;
	if (ImGui::SliderFloat("Seconds / point", &seconds, 0.05f, 30.f, "%.2f"))
	{
		m_seconds_per_point = clampr(seconds, 0.05f, 30.f);
		m_dirty = true;
	}

	if (ImGui::BeginListBox("##points", ImVec2(-FLT_MIN, 200.f)))
	{
		for (int i = 0; i < count; i++)
		{
			Fmatrix cam;
			cam.invert(m_points[i]);
			string64 label;
			xr_sprintf(label, "%3d  %.1f %.1f %.1f", i, cam.c.x, cam.c.y, cam.c.z);
			if (ImGui::Selectable(label, i == m_selected))
				m_selected = i;
			if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
				SetCameraFromView(m_points[i]);
		}
		ImGui::EndListBox();
	}

	const bool has_sel = m_selected >= 0 && m_selected < count;
	ImGui::BeginDisabled(!has_sel || m_preview);
	if (ImGui::Button("Jump to")) SetCameraFromView(m_points[m_selected]);
	ImGui::SameLine();
	if (ImGui::Button("Replace"))
	{
		CurrentView(m_points[m_selected]);
		m_dirty = true;
	}
	ImGui::SameLine();
	if (ImGui::Button("Delete"))
	{
		m_points.erase(m_points.begin() + m_selected);
		m_selected = _min(m_selected, int(m_points.size()) - 1);
		m_dirty = true;
	}
	ImGui::EndDisabled();

	ImGui::BeginDisabled(m_preview);
	if (ImGui::Button(has_sel ? "Insert after" : "Add"))
	{
		Fmatrix view;
		CurrentView(view);
		const int at = has_sel ? m_selected + 1 : int(m_points.size());
		m_points.insert(m_points.begin() + at, view);
		m_selected = at;
		m_dirty = true;
	}
	ImGui::SameLine();
	ImGui::BeginDisabled(m_points.empty());
	if (ImGui::Button("Undo last")) UndoKey();
	ImGui::EndDisabled();
	ImGui::EndDisabled();

	if (!m_preview)
	{
		ImGui::BeginDisabled(m_points.size() < 2);
		if (ImGui::Button("Preview from selected")) StartPreview(has_sel ? m_selected : 0);
		ImGui::EndDisabled();
	}
	else if (ImGui::Button("Stop preview"))
		StopPreview();

	ImGui::SameLine();
	if (ImGui::Button(m_dirty ? "Save*" : "Save")) Save();
	ImGui::TextDisabled("Wheel sets fly speed. Close F11 to fly. Space adds, Delete undoes.");
	ImGui::End();
}

void CDemoRecord::ImGuiFrame(bool editor_shown)
{
	CDemoRecord* self = s_editor;
	if (!self || !self->m_valid || self->fLifeTime < 0) return;
	self->DrawOverlay();
	if (editor_shown)
		self->DrawPanel();
}

void CDemoRecord::MakeCubemap()
{
	m_bMakeCubeMap = TRUE;
	m_Stage = 0;
}

void CDemoRecord::MakeScreenshot()
{
	m_bMakeScreenshot = TRUE;
	m_Stage = 0;
}

void CDemoRecord::MakeLevelMapScreenshot(BOOL bHQ)
{
	//Console->Execute("run_string level.set_weather(\"map\",true)");

	if (!bHQ)
		m_iLMScreenshotFragment = -1;
	else
		m_iLMScreenshotFragment = 0;

	curr_lm_fbox = get_level_screenshot_bound();
	GetLM_BBox(curr_lm_fbox, m_iLMScreenshotFragment);

	m_bMakeLevelMap = TRUE;
	m_Stage = 0;
}

void CDemoRecord::OnRender()
{
	pApp->pFontSystem->OnRender();
}
