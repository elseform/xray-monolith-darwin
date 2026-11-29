//----------------------------------------------------
// file: NetDeviceELog.cpp
//----------------------------------------------------

#include "stdafx.h"

#include "ELog.h"

//----------------------------------------------------
CLog ELog;

void CLog::Msg(TMsgDlgType mt, LPCSTR _Format, ...)
{
	char buf[4096];
	va_list l;
	va_start(l, _Format);
	vsprintf(buf, _Format, l);

	xr_string OutString = buf;

	switch (mt)
	{
		case mtError: OutString = "! " + OutString; break;
	}

	::Msg(OutString.c_str());
}

extern "C" int (*xr_darwin_message_box)(const char* text, int style, int buttons);

static TMsgDlgButtons MessageDlg(const char* text, TMsgDlgType mt, int btn)
{
	Msg("%s: %s", mt == mtError ? "Error" : "Editor", text);
	int pressed = 0;
	if (xr_darwin_message_box)
	{
		const int style = mt == mtError ? 2 : mt == mtWarning ? 1 : mt == mtConfirmation ? 3 : 0;
		pressed = xr_darwin_message_box(text, style, btn);
	}
	else
		pressed = (btn & mbYes) ? mbYes : (btn & mbOK) ? mbOK : 0;
	switch (pressed)
	{
	case mbYes: return mrYes;
	case mbNo: return mrNo;
	case mbCancel: return mrCancel;
	case mbOK: return mrOK;
	case mbSkip: return mrSkip;
	}
	return mrNone;
}

int CLog::DlgMsg (TMsgDlgType mt, int btn, LPCSTR _Format, ...)
{
    in_use = true;
	char buf[4096];
	va_list l;
	va_start( l, _Format );
	vsprintf( buf, _Format, l );

	int res=MessageDlg(buf, mt, btn);
    if (mtConfirmation==mt){
        switch (res){
        case mrYes: 	strcat(buf," - Yes."); 	break;
        case mrNo: 		strcat(buf," - No."); 	break;
        case mrCancel:  strcat(buf," - Cancel.");	break;
        default: strcat(buf," - Something.");
        }
    }

    Msg(mt, buf);

    in_use = false;

    return res;
}

int CLog::DlgMsg (TMsgDlgType mt, LPCSTR _Format, ...)
{
    in_use = true;
	char buf[4096];
	va_list l;
	va_start( l, _Format );
	vsprintf( buf, _Format, l );

    int res=0;
    if (mtConfirmation==mt)	res = MessageDlg(buf, mt,  mbYes | mbNo | mbCancel);
	else if (mtSkip == mt)	res = MessageDlg(buf, mtConfirmation, mbOK | mbSkip);
    else                   	res = MessageDlg(buf, mt,  mbOK);

    if (mtConfirmation==mt){
        switch (res){
        case mrYes: 	strcat(buf," - Yes."); 	break;
        case mrNo: 		strcat(buf," - No."); 	break;
        case mrCancel:  strcat(buf," - Cancel.");	break;
        default: strcat(buf," - Something.");
        }
    }

    Msg(mt,buf);

    in_use = false;
    
    return res;
}
//----------------------------------------------------
