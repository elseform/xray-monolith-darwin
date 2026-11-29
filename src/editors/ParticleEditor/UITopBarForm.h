#pragma once
class UITopBarForm :public IEditorWnd
{
public:
    UITopBarForm() = default;
    virtual ~UITopBarForm() = default;
    virtual void Draw();

private:
    void        ClickUndo();
    void        ClickRedo();

    void        ClickSaveParticles();
    void        ClickReloadParticles();

    void        ClickOpen();
    void        ClickSaveXr();

    void        ClickOpenGameData();

    void        ClickValidate();
};
