#include "stdafx.h"

#include <spawn.h>
#include <sys/wait.h>
#include <signal.h>
#include <cerrno>
extern char** environ;

static void PollEditorChild(pid_t& child)
{
 if (!child) return;
 int status;
 const pid_t result = waitpid(child, &status, WNOHANG);
 if (result == child || (result < 0 && errno == ECHILD)) child = 0;
}
static void StopEditorChild(pid_t& child)
{
 PollEditorChild(child);
 if (!child) return;
 kill(child, SIGTERM);
 // Leave reaping to subsequent frames; teardown explicitly waits below.
}
static void SpawnEditorCompiler(pid_t& child, const xr_string& configured,
 const char* fallback, std::initializer_list<const char*> arguments)
{
 const char* executable = configured.empty() ? fallback : configured.c_str();
 std::vector<char*> argv{const_cast<char*>(executable)};
 for (const char* arg : arguments) argv.push_back(const_cast<char*>(arg));
 argv.push_back(nullptr);
 const int result = posix_spawnp(&child, executable, nullptr, nullptr, argv.data(), environ);
 if (result) { child = 0; Msg("! Cannot start %s: %s", executable, strerror(result)); }
}

#include "Utils/Cursor3D.h"
#include "UI/UIEditLibrary.h"
#include "Scene/LEPhysics.h"
#include "../Viewports/ViewportMesh.h"

#define DETACH_FRAME(a) 	if (a){ a=0; }
#define ATTACH_FRAME(a,b)	if (a){b=a;}

CLevelTool*	LTools=(CLevelTool*)Tools;

TShiftState ssRBOnly;

int CLevelTool::AddViewport(IViewport* VP)
{
	Viewlist.push_back(VP);
	return Viewlist.size() - 1;
}

void CLevelTool::RemoveViewport(IViewport* VP)
{
	auto Iter = std::find(Viewlist.begin(), Viewlist.end(), VP);
	if (Iter != Viewlist.end())
	{
		Viewlist.erase(Iter);
	}
}

CLevelTool::CLevelTool()
{
	fFogness	= 0.9f;
	dwFogColor	= 0xffffffff;
	m_Flags.zero();
	m_ToolForm = 0;
	m_CompilerProcess = 0;

	pCurTool = nullptr;

}

CLevelTool::~CLevelTool()
{
	
}

bool CLevelTool::OnCreate()
{
	inherited::OnCreate();
	target = OBJCLASS_DUMMY;
	sub_target = -1;
	pCurTool = 0;
	ssRBOnly = ssRight;
	m_Flags.set(flChangeAction, FALSE);
	m_Flags.set(flChangeTarget, FALSE);
	Scene->OnCreate();
	ExecCommand(COMMAND_CHANGE_TARGET, OBJCLASS_SCENEOBJECT);
	m_Props = new UIPropertiesForm();
	m_Props->SetModifiedEvent(TOnCloseEvent(this, &CLevelTool::OnPropsModified));
	m_WorldProps = new UIPropertiesForm();
	m_WorldProps->SetModifiedEvent(TOnCloseEvent(this, &CLevelTool::OnPropsModified));

	return true;
}


void CLevelTool::OnDestroy()
{
	inherited::OnDestroy();
	xr_delete(m_Props);
	xr_delete(m_WorldProps);
	/*TfrmObjectList::DestroyForm(pObjectListForm);
	TProperties::DestroyForm(m_Props);*/
	// scene destroing
	if (pCurTool)
		pCurTool->OnDeactivate();
	Scene->OnDestroy		();
}

void CLevelTool::Reset()
{
	RealSetTarget(GetTarget(),estDefault,true);
}


bool  CLevelTool::MouseStart(TShiftState Shift)
{
	if (Scene->IsPlayInEditor())
		return false;

	inherited::MouseStart(Shift);
	if(pCurTool && pCurTool->pCurControl)
	{
		if ((pCurTool->pCurControl->Action()!=etaSelect)&&
			(!pCurTool->IsEditable() || !pCurTool->AllowMouseStart() || (pCurTool->FClassID==OBJCLASS_DUMMY)))
			return false;

		return pCurTool->pCurControl->Start(Shift);
	}
	return false;
}

void  CLevelTool::MouseMove(TShiftState Shift)
{
	inherited::MouseMove(Shift);
	if(pCurTool&&pCurTool->pCurControl)
	{
		if (HiddenMode())
			ExecCommand(COMMAND_UPDATE_PROPERTIES);

		pCurTool->pCurControl->Move(Shift);
	}
}

bool  CLevelTool::MouseEnd(TShiftState Shift)
{
	inherited::MouseEnd(Shift);
	if(pCurTool&&pCurTool->pCurControl)
	{
		if (HiddenMode())
			ExecCommand(COMMAND_UPDATE_PROPERTIES);

		return pCurTool->pCurControl->End(Shift);
	}
	return false;
}

void  CLevelTool::OnObjectsUpdate()
{
	UpdateProperties(false);
	if(pCurTool&&pCurTool->pCurControl)
		return pCurTool->OnObjectsUpdate();
}

bool  CLevelTool::HiddenMode()
{
	if(pCurTool&&pCurTool->pCurControl)
		return pCurTool->pCurControl->HiddenMode();
	return false;
}

bool  CLevelTool::KeyDown   (WORD Key, TShiftState Shift)
{
	if(pCurTool&&pCurTool->pCurControl)
		return pCurTool->pCurControl->KeyDown(Key,Shift);

	return false;
}

bool  CLevelTool::KeyUp     (WORD Key, TShiftState Shift)
{
	if(pCurTool&&pCurTool->pCurControl)
		return pCurTool->pCurControl->KeyUp(Key,Shift);

	return false;
}

bool  CLevelTool::KeyPress  (WORD Key, TShiftState Shift)
{
	if(pCurTool&&pCurTool->pCurControl)
		return pCurTool->pCurControl->KeyPress(Key,Shift);

	return false;
}


void CLevelTool::RealSetAction   (ETAction act)
{
	inherited::SetAction(act);
	if (pCurTool)
		pCurTool->SetAction(act);

	ExecCommand(COMMAND_UPDATE_TOOLBAR);
	m_Flags.set	(flChangeAction,FALSE);
}

void  CLevelTool::SetAction(ETAction act)
{
	// если мышь захвачена - изменим action после того как она освободится
	if (UI->IsMouseCaptured() || UI->IsMouseInUse())
	{
		m_Flags.set(flChangeAction, TRUE);
		iNeedAction = act;
	}
	else
		RealSetAction(act);
}

void  CLevelTool::RealSetTarget   (ObjClassID tgt,int sub_tgt,bool bForced)
{
	if(bForced||(target!=tgt)||(sub_target!=sub_tgt)){
		target 					= tgt;
		sub_target 				= sub_tgt;
		if (pCurTool){
			DETACH_FRAME(m_ToolForm);
			pCurTool->OnDeactivate();
		}
		pCurTool				= Scene->GetTool(tgt);
		VERIFY					(pCurTool);
		pCurTool->SetSubTarget	(sub_target);

		pCurTool->OnActivate	();

		pCurTool->SetAction		(GetAction());

		if (pCurTool->IsEditable())
			ATTACH_FRAME(pCurTool->pForm, m_ToolForm);
	}
	UI->RedrawScene();
	//fraLeftBar->ChangeTarget(tgt);
	//fraLeftBar->UpdateSnapList();
	ExecCommand(COMMAND_UPDATE_TOOLBAR);
	m_Flags.set(flChangeTarget,FALSE);
}

void  CLevelTool::ResetSubTarget()
{
	VERIFY(pCurTool);
	pCurTool->ResetSubTarget();
}

void  CLevelTool::SetTarget(ObjClassID tgt, int sub_tgt)
{
	// если мышь захвачена - изменим target после того как она освободится
	if (UI->IsMouseCaptured()||UI->IsMouseInUse()||!false){
		m_Flags.set(flChangeTarget,TRUE);
		if(tgt == OBJCLASS_WAY && sub_tgt==2 && target==tgt)
		{
			iNeedTarget		= tgt;
			iNeedSubTarget  = (sub_target)?0:1;
		}else
		{
			iNeedTarget		= tgt;
			iNeedSubTarget  = sub_tgt;
		}
	}else
		RealSetTarget(tgt,sub_tgt,false);
}


ObjClassID CLevelTool::CurrentClassID()
{
	return GetTarget();
}


void CLevelTool::OnShowHint(AStringVec& ss)
{
	Scene->OnShowHint(ss);
}


bool CLevelTool::Pick(TShiftState Shift)
{
	if( Scene->locked() && (esEditLibrary==UI->GetEState())){
		UI->m_CurrentCp = MainForm->GetRenderForm()->GetMousePos();
		UI->m_StartCp = UI->m_CurrentCp;
		UI->CurrentView().m_Camera.MouseRayFromPoint(UI->m_CurrentRStart, UI->m_CurrentRDir, UI->m_CurrentCp );
		SRayPickInfo pinf;
		//TfrmEditLibrary::RayPick(UI->m_CurrentRStart,UI->m_CurrentRDir,&pinf);
		return true;
	}
	return false;
}


void CLevelTool::RefreshProperties()
{
	//m_Props->RefreshForm();
}

bool CLevelTool::UpdateCamera()
{
 return false;
}

void CLevelTool::ShowProperties(LPCSTR focus_to_item)
{
	RealUpdateProperties	();
	if(MainForm)
		MainForm->GetPropertiesForm()->Open();
   
	/*
	if(focus_to_item)
		m_Props->SelectFolder	(focus_to_item);
	else
	{
		if(pCurTool && pCurTool->ClassID!=OBJCLASS_DUMMY)
		{
			LPCSTR cn = pCurTool->ClassDesc();
			m_Props->SelectFolder	(cn);
		}
	}
	*/
	UI->RedrawScene			();
}


void CLevelTool::RealUpdateProperties()
{
		m_WorldProps->ClearProperties();
		m_Props->ClearProperties();

		if (m_WorldProps->IsModified()) Scene->UndoSave();

		PropItemVec itemsworld;

		// scene common props
		Scene->FillProp("", itemsworld, CurrentClassID());
		m_WorldProps->AssignItems(itemsworld);

		if (m_Props->IsModified())
			Scene->UndoSave();

		PropItemVec items;
		Scene->FillPropObjects("", items, CurrentClassID());
		m_Props->AssignItems(items);

		PropUpdateIsCompleted = true;

	m_Flags.set(flUpdateProperties, FALSE);
	m_Props->setModified(FALSE);
}

void CLevelTool::OnPropsClose()
{
	/*if (m_Props->IsModified()) Scene->UndoSave();*/
}


void  CLevelTool::OnPropsModified()
{
	Scene->Modified();
//	Scene->UndoSave();
	UI->RedrawScene();
}



bool CLevelTool::IfModified()
{
  /*  EEditorState est 		= UI->GetEState();
	switch(est){
	case esEditLightAnim: 	return TfrmEditLightAnim::FinalClose();
	case esEditLibrary: 	return TfrmEditLibrary::FinalClose();
	case esEditScene:		return Scene->IfModified();
	default: THROW;
	}*/
	return false;
}


void CLevelTool::ZoomObject(BOOL bSelectedOnly)
{
	if( !Scene->locked() ){
		Scene->ZoomExtents(CurrentClassID(),bSelectedOnly);
	} else {
		if (UI->GetEState()==esEditLibrary){
		   //   TfrmEditLibrary::ZoomObject();
		}
	}
}


void CLevelTool::GetCurrentFog(u32& fog_color, float& s_fog, float& e_fog)
{
	if (psDeviceFlags.is(rsEnvironment) && psDeviceFlags.is(rsFog) || UI->IsPlayInEditor())
	{
		s_fog = g_pGamePersistent->Environment().CurrentEnv->fog_near;
		e_fog = g_pGamePersistent->Environment().CurrentEnv->fog_far;
		Fvector& f_clr = g_pGamePersistent->Environment().CurrentEnv->fog_color;
		fog_color = color_rgba_f(f_clr.x, f_clr.y, f_clr.z, 1.f);
	}
	else
	{
		s_fog = psDeviceFlags.is(rsFog) ? (1.0f - fFogness) * 0.85f * UI->ZFar() : 0.99f * UI->ZFar();
		e_fog = psDeviceFlags.is(rsFog) ? 0.91f * UI->ZFar() : UI->ZFar();
	}
}


LPCSTR CLevelTool::GetInfo()
{
	static xr_string sel;
	int cnt = Scene->SelectionCount(true,CurrentClassID());
	sel = " Sel: " + xr_string::ToString(cnt);

	return sel.c_str();
}


void  CLevelTool::OnFrame()
{

	if (psDeviceFlags.is(rsEnvironment) &&! UI->IsPlayInEditor()&& g_pGamePersistent&&g_pGamePersistent->pEnvironment)
	{
		g_pGamePersistent->Environment().SetGameTime(g_pGamePersistent->Environment().GetGameTime() + Device.fTimeDelta * g_pGamePersistent->Environment().fTimeFactor, g_pGamePersistent->Environment().fTimeFactor);
	}
	Scene->OnFrame		(EDevice->fTimeDelta);
	EEditorState est 	= UI->GetEState();
	if ((est==esEditScene)||(est==esEditLibrary)||(est==esEditLightAnim)){
		if (true/*!UI->IsMouseCaptured()*/)
		{
			// если нужно изменить target выполняем после того как мышь освободится
			if(m_Flags.is(flChangeTarget)) 		RealSetTarget(iNeedTarget,iNeedSubTarget,false);
			// если нужно изменить action выполняем после того как мышь освободится
			if(m_Flags.is(flChangeAction)) 		RealSetAction(ETAction(iNeedAction));
		}
		if (m_Flags.is(flUpdateProperties)) 	RealUpdateProperties();
		if (m_Flags.is(flUpdateObjectList)) 	RealUpdateObjectList();
		//TfrmEditLightAnim::OnIdle();
	}

	PollEditorChild(m_CompilerProcess);
	PollEditorChild(m_GameProcess);
}


void  CLevelTool::RenderEnvironment()
{
	// draw sky
	EEditorState est 		= UI->GetEState();
	switch(est){
	case esEditLightAnim:
	case esEditScene:		
		if (psDeviceFlags.is(rsEnvironment)|| UI->IsPlayInEditor())
		{ 
			g_pGamePersistent->Environment().RenderSky	();
			g_pGamePersistent->Environment().RenderClouds	();
		}
	}
}

void  CLevelTool::Render()
{
	// Render update
	if(!Scene->IsPlayInEditor()) {
		::Render->Calculate();
		::Render->Render();
	}

	EEditorState est = UI->GetEState();
	// draw scene
	switch(est)
	{
	case esEditLibrary:
		UIEditLibrary::OnRender(); 
		break;

	case esEditLightAnim:
	case esEditScene:
		Scene->Render(UI->CurrentView().m_Camera.GetTransform());
        if (psDeviceFlags.is(rsEnvironment) || UI->IsPlayInEditor())
        {
            g_pGamePersistent->Environment().RenderFlares();
            g_pGamePersistent->Environment().RenderLast();
        }
	break;
	case esBuildLevel: Builder.OnRender(); break;
	case esEditCustom:
	{
		for (IViewport* VP : Viewlist)
		{
			VP->Render();
		}
	}
	}

	// draw cursor
	LUI->m_Cursor->Render();
    inherited::Render();
}

void CLevelTool::ShowObjectList()
{
 //if (pObjectListForm) pObjectListForm->ShowObjectList();
}

void CLevelTool::RealUpdateObjectList()
{
   //if (pObjectListForm) pObjectListForm->UpdateObjectList();
	m_Flags.set(flUpdateObjectList,FALSE);
}

bool CLevelTool::IsModified()
{
	return Scene->IsUnsaved();
}

#include "../XrECore/Editor/EditMesh.h"
bool CLevelTool::RayPick(const Fvector& start, const Fvector& dir, float& dist, Fvector* pt, Fvector* n)
{
	if (Scene->ObjCount()&&(UI->GetEState()==esEditScene)){
		SRayPickInfo pinf;
		pinf.inf.range	= dist;
		if (Scene->RayPickObject(dist, start,dir,OBJCLASS_SCENEOBJECT,&pinf,0)){ 
			dist		= pinf.inf.range;
			if (pt) 	pt->set(pinf.pt); 
			if (n){	
				const Fvector* PT[3];
				pinf.e_mesh->GetFacePT(pinf.inf.id, PT);
				n->mknormal(*PT[0],*PT[1],*PT[2]);
			}
			return true;
		}
	}
	Fvector N={0.f,-1.f,0.f};
	Fvector P={0.f,0.f,0.f};
	Fplane PL; PL.build(P,N);
	float d;
	if (PL.intersectRayDist(start,dir,d)&&(d<=dist)){
		dist = d;
		if (pt) pt->mad(start,dir,dist); 
		if (n)	n->set(N);
		return true;
	}else return false;
}

bool CLevelTool::GetSelectionPosition(Fmatrix& result)
{
	if(pCurTool)
	{
		Fvector 			center;
		Fbox 				BB;
		BB.invalidate		();
//    	pCurTool->GetBBox	(BB, true);

		const CCustomObject* object = pCurTool->LastSelected();
		if(!object)
			return false;
			
		const_cast<CCustomObject*>(object)->GetBox		(BB);
		
		BB.getcenter		(center);
		center.y			= BB.max.y;

		Fvector2			pt_ss;
		pt_ss.set			(10000,-10000);
		Fvector				pt_ss_3d;
		BB.setb				(center, Fvector().set(1.0f,1.0f,1.0f));
		for(int k=0;k<8;++k)
		{
			Fvector pt;
			BB.getpoint(k,pt);
			EDevice->mFullTransform.transform(pt_ss_3d, pt);
			
			pt_ss.x = _min(pt_ss.x, pt_ss_3d.y);
			pt_ss.y = _max(pt_ss.y, pt_ss_3d.y);
		}

		float r_bb_ss	 = pt_ss.y - pt_ss.x;
		clamp(r_bb_ss, 0.0f,0.10f);
		float des_radius = 0.2f; 
		float csale 	 = des_radius/r_bb_ss;
		
		result.scale	(csale,csale,csale);
		result.c 		= center;
		return 			true;
	}else
		return 			false;
}

void CLevelTool::Simulate()
{
    if (!g_scene_physics.Simulating())
        g_scene_physics.CreateShellsSelected();
    else
        g_scene_physics.DestroyAll();
    UI->RedrawScene();
}

void CLevelTool::UseSimulatePositions()
{
    g_scene_physics.UseSimulatePoses();
}

void CLevelTool::RunGame(const char*)
{
 Msg("! Running the game from Level Editor is not available in this port");
}

void CLevelTool::RunXrLC()
{
 if (IsGameRunning() || IsCompilerRunning()) return;
 SpawnEditorCompiler(m_CompilerProcess, static_cast<CLevelPreferences*>(EPrefs)->Compiler_xrLC,
  "xrLC", {"-f", Scene->m_LevelOp.m_FNLevelPath.c_str()});
}
void CLevelTool::RunXrDO()
{
 if (IsGameRunning() || IsCompilerRunning()) return;
 SpawnEditorCompiler(m_CompilerProcess, static_cast<CLevelPreferences*>(EPrefs)->Compiler_xrDO,
  "xrDO_light", {"-f", Scene->m_LevelOp.m_FNLevelPath.c_str()});
}
void CLevelTool::RunXrAI_Spawn(bool current_level)
{
 if (IsGameRunning() || IsCompilerRunning()) return;
 SpawnEditorCompiler(m_CompilerProcess, static_cast<CLevelPreferences*>(EPrefs)->Compiler_xrAI,
  "xrAI", {"-no_separator_check", "-s", current_level ? Scene->m_LevelOp.m_FNLevelPath.c_str() : "", "-out", "all"});
}
void CLevelTool::RunXrAI_AIMap(bool draw)
{
 if (IsGameRunning() || IsCompilerRunning()) return;
 if (draw)
  SpawnEditorCompiler(m_CompilerProcess, static_cast<CLevelPreferences*>(EPrefs)->Compiler_xrAI,
   "xrAI", {"-f", Scene->m_LevelOp.m_FNLevelPath.c_str(), "-draft"});
 else
  SpawnEditorCompiler(m_CompilerProcess, static_cast<CLevelPreferences*>(EPrefs)->Compiler_xrAI,
   "xrAI", {"-f", Scene->m_LevelOp.m_FNLevelPath.c_str()});
}
void CLevelTool::RunXrAI_Verify()
{
 if (IsGameRunning() || IsCompilerRunning()) return;
 SpawnEditorCompiler(m_CompilerProcess, static_cast<CLevelPreferences*>(EPrefs)->Compiler_xrAI,
  "xrAI", {"-verify", Scene->m_LevelOp.m_FNLevelPath.c_str()});
}

bool CLevelTool::IsCompilerRunning()
{
	return m_CompilerProcess;
}

bool CLevelTool::IsGameRunning()
{
	return m_GameProcess;
}

void CLevelTool::Terminated()
{
	if (IsGameRunning())
	{
		StopEditorChild(m_GameProcess);
	}
	if (IsCompilerRunning())
	{
		StopEditorChild(m_CompilerProcess);
	}
}
