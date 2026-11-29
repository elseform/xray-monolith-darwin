#pragma once
class UIMainForm :public IEditorWnd
{
public:
	UIMainForm();
	virtual ~UIMainForm();
	virtual void Draw();
	bool Frame();
	void ResetLayout() { m_ResetLayout = true; }
	IC UILeftBarForm* GetLeftBarForm() {return m_LeftBar;}
	IC UITopBarForm* GetTopBarForm() { return m_TopBar; }
private:
	void ApplyDefaultLayout();
	bool m_LayoutInitialized = false;
	bool m_ResetLayout = false;
	UITopBarForm *m_TopBar;
	UIRenderForm* m_Render;
	UIMainMenuForm* m_MainMenu;
	UILeftBarForm* m_LeftBar;
	UIRightBarForm* m_RightBar;
};
extern UIMainForm* MainForm;
