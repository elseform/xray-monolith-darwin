#include "stdafx.h"

#include "ELog.h"
#include "UILogForm.h"

void  ELogCallback(LPCSTR txt)
{
	if (0 == txt[0])
		return;

	TMsgDlgType mt = TMsgDlgType::mtCustom;
	if (strncmp(txt, "! ", 2) == 0 || strncmp(txt, "ERROR: ", 8) == 0)
	{
		mt = mtError;
		UILogForm::SetActive();
	
	}
	else if (strncmp(txt, "~ ", 2) == 0)
	{
		mt = mtConfirmation;
	}
	else if (strncmp(txt, "* ", 2) == 0)
	{
		mt = mtInformation;
	}

	UILogForm::AddMessage(txt);
}

void CLog::Close()
{
	UILogForm::Destroy();
}
