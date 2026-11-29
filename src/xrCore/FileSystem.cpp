//----------------------------------------------------
// file: FileSystem.cpp
//----------------------------------------------------

#include "stdafx.h"
#pragma hdrstop

#ifndef _WIN32
#include "darwin/mod_runtime.h"
#include <algorithm>
#include <filesystem>
#endif

#ifdef _WIN32
#include "cderr.h"
#include "commdlg.h"
#include "vfw.h"
#else
extern "C" __attribute__((visibility("default"))) bool (*xr_darwin_get_open_name)(
	const char* initial_dir, const char* title, const char* def_ext,
	char* buffer, int buffer_size, bool multi) = nullptr;
extern "C" __attribute__((visibility("default"))) bool (*xr_darwin_get_save_name)(
	const char* initial_dir, const char* title, const char* def_ext,
	char* buffer, int buffer_size) = nullptr;
// Editor message boxes. `buttons` is a bit mask, bit 0 first; returns the bit
// of the pressed button. `style`: 0 information, 1 warning, 2 error, 3 question.
extern "C" __attribute__((visibility("default"))) int (*xr_darwin_message_box)(
	const char* text, int style, int buttons) = nullptr;

static bool DarwinQualify(FS_Path& P, char* buffer, int sz_buf, LPCSTR offset, string512& path)
{
	if (xr_strlen(buffer) && buffer[0] != '/' && buffer[0] != '\\')
	{
		string_path drive;
		_splitpath(buffer, drive, 0, 0, 0);
		if (0 == drive[0])
		{
			string_path updated;
			P._update(updated, buffer);
			xr_strcpy(buffer, sz_buf, updated);
		}
	}
	xr_strcpy(path, (offset && offset[0]) ? offset : (P.m_Path ? P.m_Path : ""));
	return true;
}

static void DarwinAcceptPath(char* buffer)
{
	for (char* p = buffer; *p; ++p)
		if (*p == '/')
			*p = '\\';
	strlwr(buffer);
}
#endif

EFS_Utils* xr_EFS = NULL;
//----------------------------------------------------
EFS_Utils::EFS_Utils()
{
}

EFS_Utils::~EFS_Utils()
{
}

xr_string EFS_Utils::ExtractFileName(LPCSTR src)
{
	string_path name;
	_splitpath(src, 0, 0, name, 0);
	return xr_string(name);
}

xr_string EFS_Utils::ExtractFileExt(LPCSTR src)
{
	string_path ext;
	_splitpath(src, 0, 0, 0, ext);
	return xr_string(ext);
}

xr_string EFS_Utils::ExtractFilePath(LPCSTR src)
{
	string_path drive, dir;
	_splitpath(src, drive, dir, 0, 0);
	return xr_string(drive) + dir;
}

xr_string EFS_Utils::ExcludeBasePath(LPCSTR full_path, LPCSTR excl_path)
{
	LPCSTR sub = strstr(full_path, excl_path);
	if (0 != sub) return xr_string(sub + xr_strlen(excl_path));
	else return xr_string(full_path);
}

xr_string EFS_Utils::ChangeFileExt(LPCSTR src, LPCSTR ext)
{
	xr_string tmp;
	LPSTR src_ext = strext(src);
	if (src_ext)
	{
		size_t ext_pos = src_ext - src;
		tmp.assign(src, 0, ext_pos);
	}
	else
	{
		tmp = src;
	}
	tmp += ext;
	return tmp;
}

xr_string EFS_Utils::ChangeFileExt(const xr_string& src, LPCSTR ext)
{
	return ChangeFileExt(src.c_str(), ext);
}

//----------------------------------------------------
void MakeFilter(string1024& dest, LPCSTR info, LPCSTR ext)
{
	xr_string res;

	if (ext)
	{
		res += info;
		res += "(";
		res += ext;
		res += ")|";
		res += ext;
		res += "|";
		int icnt = _GetItemCount(ext, ';');
		if (icnt > 1)
		{
			for (int idx = 0; idx < icnt; ++idx)
			{
				string64 buf;
				_GetItem(ext, idx, buf, ';');

				res += info;
				res += "(";
				res += buf;
				res += ")|";
				res += buf;
				res += "|";
			}
		}
		res += "|";
	}
	else
	{
		res = "All files(*.*)|*.*||";
	}
	xr_strcpy(dest, res.c_str());

	for (u32 i = 0; i < res.size(); ++i)
	{
		if (res[i] == '|')
			dest[i] = '\0';
	}
}

//------------------------------------------------------------------------------
// start_flt_ext = -1-all 0..n-indices
//------------------------------------------------------------------------------

#ifdef _WIN32
// Vista uses this hook for old-style save dialog
UINT_PTR CALLBACK OFNHookProcOldStyle(HWND, UINT, WPARAM, LPARAM)
{
	// let default hook work on this message
	return 0;
}
#endif

bool EFS_Utils::GetOpenNameInternal(LPCSTR initial, LPSTR buffer, int sz_buf, bool bMulti, LPCSTR offset,
                                    int start_flt_ext)
{
#ifdef _WIN32
	VERIFY(buffer && (sz_buf > 0));
	FS_Path& P = *FS.get_path(initial);
	string1024 flt;
	MakeFilter(flt, P.m_FilterCaption ? P.m_FilterCaption : "", P.m_DefExt);

	OPENFILENAME ofn;
	Memory.mem_fill(&ofn, 0, sizeof(ofn));

	if (xr_strlen(buffer))
	{
		string_path dr;
		if (!(buffer[0] == '\\' && buffer[1] == '\\')) // if !network
		{
			_splitpath(buffer, dr, 0, 0, 0);

			if (0 == dr[0])
			{
				string_path bb;
				P._update(bb, buffer);
				xr_strcpy(buffer, sz_buf, bb);
			}
		}
	}
	ofn.lStructSize = sizeof(OPENFILENAME);
	ofn.hwndOwner = GetForegroundWindow();
	ofn.lpstrDefExt = P.m_DefExt;
	ofn.lpstrFile = buffer;
	ofn.nMaxFile = sz_buf;
	ofn.lpstrFilter = flt;
	ofn.nFilterIndex = start_flt_ext + 2;
	ofn.lpstrTitle = "Open a File";
	string512 path;
	xr_strcpy(path, (offset && offset[0]) ? offset : P.m_Path);
	ofn.lpstrInitialDir = path;
	ofn.Flags = OFN_PATHMUSTEXIST |
		OFN_FILEMUSTEXIST |
		OFN_HIDEREADONLY |
		OFN_FILEMUSTEXIST |
		OFN_NOCHANGEDIR |
		(bMulti ? OFN_ALLOWMULTISELECT | OFN_EXPLORER : 0);

	ofn.FlagsEx = OFN_EX_NOPLACESBAR;

	bool bRes = !!GetOpenFileName(&ofn);
	if (!bRes)
	{
		u32 err = CommDlgExtendedError();
		switch (err)
		{
		case FNERR_BUFFERTOOSMALL:
			Log("Too many files selected.");
			break;
		}
	}
	if (bRes && bMulti)
	{
		Log("buff=", buffer);
		int cnt = _GetItemCount(buffer, 0x0);
		if (cnt > 1)
		{
			char dir[255 * 255];
			char buf[255 * 255];
			char fns[255 * 255];

			xr_strcpy(dir, buffer);
			xr_strcpy(fns, dir);
			xr_strcat(fns, "\\");
			xr_strcat(fns, _GetItem(buffer, 1, buf, 0x0));

			for (int i = 2; i < cnt; i++)
			{
				xr_strcat(fns, ",");
				xr_strcat(fns, dir);
				xr_strcat(fns, "\\");
				xr_strcat(fns, _GetItem(buffer, i, buf, 0x0));
			}
			xr_strcpy(buffer, sz_buf, fns);
		}
	}
	strlwr(buffer);
	return bRes;
#else
	(void)start_flt_ext;
	VERIFY(buffer && (sz_buf > 0));
	FS_Path& P = *FS.get_path(initial);
	string512 path;
	DarwinQualify(P, buffer, sz_buf, offset, path);
	if (xr_editor_output_active())
	{
		// Logical folders may exist only in a project layer; start where the files are.
		const std::string physical = xr_mod_read_path(path);
		std::error_code exists_error;
		if (!physical.empty() && physical.size() < sizeof(path) && std::filesystem::is_directory(physical, exists_error))
			xr_strcpy(path, physical.c_str());
	}
	if (!xr_darwin_get_open_name || !xr_darwin_get_open_name(path, "Open a File", P.m_DefExt, buffer, sz_buf, bMulti))
		return false;
	if (xr_editor_output_active() && !bMulti)
	{
		// The index knows layer files by their logical game path.
		std::string relative = xr_editor_game_relative(buffer);
		if (!relative.empty())
		{
			std::replace(relative.begin(), relative.end(), '/', '\\');
			string_path logical;
			FS.update_path(logical, "$fs_root$", relative.c_str());
			xr_strcpy(buffer, sz_buf, logical);
			strlwr(buffer);
			return true;
		}
	}
	DarwinAcceptPath(buffer);
	return true;
#endif
}

bool EFS_Utils::GetSaveName(LPCSTR initial, string_path& buffer, LPCSTR offset, int start_flt_ext)
{
#ifdef _WIN32
	FS_Path& P = *FS.get_path(initial);
	string1024 flt;

	LPCSTR def_ext = P.m_DefExt;

	MakeFilter(flt, P.m_FilterCaption ? P.m_FilterCaption : "", def_ext);
	OPENFILENAME ofn;
	Memory.mem_fill(&ofn, 0, sizeof(ofn));
	if (xr_strlen(buffer))
	{
		string_path dr;
		if (!(buffer[0] == '\\' && buffer[1] == '\\')) // if !network
		{
			_splitpath(buffer, dr, 0, 0, 0);
			if (0 == dr[0]) P._update(buffer, buffer);
		}
	}
	ofn.hwndOwner = GetForegroundWindow();
	ofn.lpstrDefExt = def_ext;
	ofn.lpstrFile = buffer;
	ofn.lpstrFilter = flt;
	ofn.lStructSize = sizeof(ofn);
	ofn.nMaxFile = sizeof(buffer);
	ofn.nFilterIndex = start_flt_ext + 2;
	ofn.lpstrTitle = "Save a File";
	string512 path;
	xr_strcpy(path, (offset && offset[0]) ? offset : P.m_Path);
	ofn.lpstrInitialDir = path;
	ofn.Flags = OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
	ofn.FlagsEx = OFN_EX_NOPLACESBAR;

	bool bRes = !!GetSaveFileName(&ofn);
	if (!bRes)
	{
		u32 err = CommDlgExtendedError();
		switch (err)
		{
		case FNERR_BUFFERTOOSMALL:
			Log("Too many file selected.");
			break;
		}
	}
	strlwr(buffer);
	return bRes;
#else
	(void)start_flt_ext;
	FS_Path& P = *FS.get_path(initial);
	string512 path;
	DarwinQualify(P, buffer, sizeof(buffer), offset, path);
	const std::string editor_dir = xr_editor_mapped_path(path);
	if (!editor_dir.empty() && editor_dir.size() < sizeof(path))
	{
		std::error_code editor_dir_error;
		std::filesystem::create_directories(editor_dir, editor_dir_error);
		xr_strcpy(path, editor_dir.c_str());
	}
	if (!xr_darwin_get_save_name || !xr_darwin_get_save_name(path, "Save a File", P.m_DefExt, buffer, sizeof(buffer)))
		return false;
	DarwinAcceptPath(buffer);
	return true;
#endif
}

//----------------------------------------------------
LPCSTR EFS_Utils::AppendFolderToName(LPSTR tex_name, u32 const tex_name_size, int depth, BOOL full_name)
{
	string256 _fn;
	xr_strcpy(tex_name, tex_name_size, AppendFolderToName(tex_name, _fn, sizeof(_fn), depth, full_name));
	return tex_name;
}

LPCSTR EFS_Utils::AppendFolderToName(LPCSTR src_name, LPSTR dest_name, u32 const dest_name_size, int depth,
                                     BOOL full_name)
{
	shared_str tmp = src_name;
	LPCSTR s = src_name;
	LPSTR d = dest_name;
	int sv_depth = depth;
	for (; *s && depth; s++, d++)
	{
		if (*s == '_')
		{
			depth--;
			*d = '\\';
		}
		else { *d = *s; }
	}
	if (full_name)
	{
		*d = 0;
		if (depth < sv_depth) xr_strcat(dest_name, dest_name_size, *tmp);
	}
	else
	{
		for (; *s; s++, d++) *d = *s;
		*d = 0;
	}
	return dest_name;
}

LPCSTR EFS_Utils::GenerateName(LPCSTR base_path, LPCSTR base_name, LPCSTR def_ext, LPSTR out_name,
                               u32 const out_name_size)
{
	int cnt = 0;
	string_path fn;
	if (base_name)
		strconcat(sizeof(fn), fn, base_path, base_name, def_ext);
	else
		xr_sprintf(fn, sizeof(fn), "%s%02d%s", base_path, cnt++, def_ext);

	while (FS.exist(fn))
		if (base_name)
			xr_sprintf(fn, sizeof(fn), "%s%s%02d%s", base_path, base_name, cnt++, def_ext);
		else
			xr_sprintf(fn, sizeof(fn), "%s%02d%s", base_path, cnt++, def_ext);
	xr_strcpy(out_name, out_name_size, fn);
	return out_name;
}

//#endif
