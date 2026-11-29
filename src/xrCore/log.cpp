#include "stdafx.h"

#include "resource.h"
#include "log.h"
#include "TimeUtils.h"
#include <cerrno>
#include <cstdio>
#ifdef __APPLE__
#include "darwin/mod_runtime.h"
#endif

#include "profiler.h"
#include "string_concatenations.h"

static xrLogger* theLogger = nullptr;
#ifdef __APPLE__
static HANDLE logWorker = nullptr;
static std::atomic_bool logStopping{false};
#endif
XRCORE_API xr_queue <xrLogger::LogRecord>* xrLogger::logData;

xr_string FormatString(LPCSTR fmt, ...)
{
	va_list mark;
	string2048 buf;
	va_start(mark, fmt);
	int sz = _vsnprintf(buf, sizeof(buf) - 1, fmt, mark);
	buf[sizeof(buf) - 1] = 0;
	va_end(mark);
	if (sz) return xr_string(buf);
	return xr_string("");
}

// Timestamp flag and helpers
BOOL logTimestamps = FALSE;
enum Console_mark : char
{
	no_mark = ' ',
	mark0 = '~',
	mark1 = '!',
	mark2 = '@',
	mark3 = '#',
	mark4 = '$',
	mark5 = '%',
	mark6 = '^',
	mark7 = '&',
	mark8 = '*',
	mark9 = '-',
	mark10 = '+',
	mark11 = '=',
	mark12 = '/'
};
#if defined(__APPLE__) && defined(XRAY_NO_DEVICE_MATH)
// Weak: the standalone Core build needs this copy, the engine (XR_IOConsole.cpp) supplies the real one.
__attribute__((weak)) bool is_console_mark(Console_mark type)
{
	switch (type)
	{
	case no_mark:
		return false;
	case mark0:
	case mark1:
	case mark2:
	case mark3:
	case mark4:
	case mark5:
	case mark6:
	case mark7:
	case mark8:
	case mark9:
	case mark10:
	case mark11:
	case mark12:
		return true;
	}
	return false;
}

#else
extern bool is_console_mark(Console_mark type);
#endif

void Log(const char* s)
{
    theLogger->SimpleMessage(s);
}

void Msg(const char *format, ...)
{
	if (!format)
		return;

	va_list		mark;
	va_start	(mark, format );
	theLogger->Msg(format, mark);
    va_end		(mark);
}

void Log(const char* msg, const char* dop)
{
	if (!msg)
		return;

	if (!dop)
	{
		Log(msg);
		return;
	}

	u32 buffer_size = (xr_strlen(msg) + 1 + xr_strlen(dop) + 1) * sizeof(char);
	PSTR buf = (PSTR)_alloca(buffer_size);
	strconcat(buffer_size, buf, msg, " ", dop);
	Log(buf);
}

void Log(const char* msg, u32 dop)
{
	if (!msg)
		return;

	u32 buffer_size = (xr_strlen(msg) + 1 + 10 + 1) * sizeof(char);
	PSTR buf = (PSTR)_alloca(buffer_size);

	xr_sprintf(buf, buffer_size, "%s %d", msg, dop);
	Log(buf);
}

void Log(const char* msg, int dop)
{
	if (!msg)
		return;

	u32 buffer_size = (xr_strlen(msg) + 1 + 11 + 1) * sizeof(char);
	PSTR buf = (PSTR)_alloca(buffer_size);

	xr_sprintf(buf, buffer_size, "%s %i", msg, dop);
	Log(buf);
}

void Log(const char* msg, float dop)
{
	if (!msg)
		return;

	// actually, float string representation should be no more, than 40 characters,
	// but we will count with slight overhead
	u32 buffer_size = (xr_strlen(msg) + 1 + 64 + 1) * sizeof(char);
	PSTR buf = (PSTR)_alloca(buffer_size);

	xr_sprintf(buf, buffer_size, "%s %f", msg, dop);
	Log(buf);
}

void Log (const char *msg, const Fvector &dop)
{
	if (!msg)
		return;

	u32 buffer_size = (xr_strlen(msg) + 2 + 3 * (64 + 1) + 1) * sizeof(char);
	char* buf = (char*)_alloca(buffer_size);

	xr_sprintf(buf, buffer_size, "%s (%f,%f,%f)", msg, VPUSH(dop));
	Log(buf);
}

void Log(const char* msg, const Fmatrix& dop)
{
	if (!msg)
		return;

	u32	buffer_size = (xr_strlen(msg) + 2 + 4 * (4 * (64 + 1) + 1) + 1) * sizeof(char);
	char* buf = (char*)_alloca(buffer_size);

	xr_sprintf(buf, buffer_size, "%s:\n%f,%f,%f,%f\n%f,%f,%f,%f\n%f,%f,%f,%f\n%f,%f,%f,%f\n",
		msg,
		dop.i.x, dop.i.y, dop.i.z, dop._14_,
		dop.j.x, dop.j.y, dop.j.z, dop._24_,
		dop.k.x, dop.k.y, dop.k.z, dop._34_,
		dop.c.x, dop.c.y, dop.c.z, dop._44_
	);
	Log(buf);
}

void LogWinErr(const char* msg, long err_code)
{
	if (!msg)
		return;

	Msg("%s: %s", msg, Debug.error2string(err_code));
}

void xrLogger::Msg(LPCSTR Msg, va_list argList)
{
	if (!Msg)
		return;

	string4096	formattedMessage;
	int MsgSize = _vsnprintf(formattedMessage, sizeof(formattedMessage) - 1, Msg, argList);

	if (MsgSize < 0)
		return;

	// MSVC's _vsnprintf returns -1 when the output is truncated, while the
	// Darwin C99-compatible implementation returns the length that would have
	// been written.  Clamp the reported length before terminating the fixed
	// stack buffer; otherwise a long diagnostic writes past formattedMessage
	// and trips the stack canary in the caller.
	MsgSize = std::min(MsgSize, int(sizeof(formattedMessage) - 1));
	formattedMessage[MsgSize] = 0;

	{
		OutputDebugStringA(formattedMessage);
		OutputDebugStringA("\n");
	}

	SimpleMessage(formattedMessage, MsgSize);
}

void xrLogger::PauseLogging()
{
	ResetEvent(hLogThread);
}

void xrLogger::UnpauseLogging()
{
    if (bImmediateMode)
        InternalPrintAllRecords();
    else
	    SetEvent(hLogThread);
}

void xrLogger::SimpleMessage(LPCSTR Message, u32 MessageSize /*= 0*/)
{
	if (!Message)
		return;

	switch (MessageSize)
	{
	case (u32(-1)): return;
	case 0:			MessageSize = xr_strlen(Message); break;
	default:		break;
	}

	xr_string msgToLog = Message;
	if (logTimestamps)
	{
		xr_string t = msgToLog;
		xr_string c = "";
		if (!t.empty() && is_console_mark((Console_mark)t[0]))
		{
            c += t[0];
			c += " ";
			t.erase(0, 1);
		}
		msgToLog = c + "[" + timeInHMSMMM() + "] " + t;
	}

	{
		xrCriticalSectionGuard guard(&logDataGuard);
		if (!bIsAlive)
			return;
		logData->emplace(LogRecord(msgToLog.c_str(), (u32)msgToLog.size()));
#ifndef __APPLE__
		UnpauseLogging();
#endif
	}
#ifdef __APPLE__
	// Immediate logging takes logFlushGuard before logDataGuard; do not invert it.
	UnpauseLogging();
#endif
	
}

void xrLogger::OpenLogFile()
{
	static bool isLogOpened = false;
	if (!isLogOpened) {
		theLogger->InternalOpenLogFile();
		isLogOpened = true;
	}
}

const string_path& xrLogger::GetLogPath()
{
	return theLogger->logFileName;
}

void xrLogger::EnableFastDebugLog()
{
	theLogger->bFastDebugLog = true;
}

void LogThreadEntryStartup(void* nullParam)
{
	PROF_THREAD("Logger Thread");
	theLogger->UnpauseLogging();
	theLogger->LogThreadEntry();
}

void xrLogger::InitLog()
{
	if (theLogger == nullptr)
	{
		theLogger = new xrLogger;
		xrLogger::logData = new xr_queue <xrLogger::LogRecord>;
#ifdef __APPLE__
		logStopping = false;
		logWorker = thread_spawn_ex(LogThreadEntryStartup, "X-Ray Log Thread", 0, nullptr);
#else
		thread_spawn(LogThreadEntryStartup, "X-Ray Log Thread", 0, nullptr);
#endif
	}	
}

void xrLogger::InternalFlushLog()
{
	xrCriticalSectionGuard g(logFlushGuard);
	PROF_EVENT("Log Flush", PROF_CAT(IO))
	if (logFile != nullptr)
	{
		IWriter* mutableWritter = (IWriter*)logFile;
		mutableWritter->flush();
	}
}

void xrLogger::FlushLog()
{
	theLogger->bFlushRequested = true;
	theLogger->UnpauseLogging();
}

#ifdef __APPLE__
void xrLogger::FlushLogForExit()
{
	if (theLogger == nullptr)
		return;
	// Serialize with the worker, including records it has popped but not written.
	// The critical section is recursive, so a fatal log callback can flush too.
	xrCriticalSectionGuard guard(&theLogger->logFlushGuard);
	theLogger->InternalPrintAllRecords();
	theLogger->InternalFlushLog();
}
#endif

void xrLogger::SetImmediateMode(bool enable)
{
	if (theLogger == nullptr)
		return;

	theLogger->bImmediateMode = enable;		
}

void xrLogger::CloseLog()
{
	theLogger->InternalCloseLog();
}

void xrLogger::AddLogCallback(LogCallback logCb)
{
	if (logCb == nullptr)
		return;

	xrCriticalSectionGuard guard(&theLogger->logCallbackGuard);
	theLogger->logCallbackList.push_back(logCb);
}

void xrLogger::RemoveLogCallback(LogCallback logCb)
{
	xrCriticalSectionGuard guard(&theLogger->logCallbackGuard);
	theLogger->logCallbackList.remove(logCb);
}

void xrLogger::InternalCloseLog()
{
#ifdef __APPLE__
	if (logStopping.exchange(true))
		return;
	// Keep the event and writer alive until the worker has finished using them.
	{
		xrCriticalSectionGuard guard(&logDataGuard);
		bIsAlive = false;
	}
	SetEvent(hLogThread);
	WaitForSingleObject(logWorker, INFINITE);
	CloseHandle(logWorker);
	logWorker = nullptr;
#else
	SimpleMessage("[xrLogger] InternalCloseLog called, terminating thread");
	bIsAlive = false;
#endif

	InternalPrintAllRecords();
	InternalFlushLog();

	IWriter* tempCopy = (IWriter*)logFile;
	logFile = nullptr;

	if (tempCopy != nullptr)
		FS.w_close(tempCopy);

#ifdef __APPLE__
	CloseHandle(hLogThread);
	hLogThread = nullptr;
#else
	UnpauseLogging();
#endif
}

xrLogger::xrLogger()
	: logFile(nullptr), bFastDebugLog(false), 
	bIsAlive(true),
	bFlushRequested(false),
	bImmediateMode(false)
{
	hLogThread = CreateEvent(nullptr, TRUE, FALSE, nullptr);
}

xrLogger::~xrLogger()
{
	InternalCloseLog();
}

void xrLogger::InternalOpenLogFile()
{
#ifdef __APPLE__
	const char* platform = "darwin";
#else
	const char* platform = "wine";
#endif
	const xr_string timestamp = getCurrentTimeStamp("%Y-%m-%d_%H-%M-%S");
	for (unsigned int collision = 0; ; ++collision)
	{
		const xr_string suffix = collision ? FormatString("-%u", collision) : xr_string();
		xr_sprintf(logFileName, "%s-%s%s-%s_%s.log", platform, timestamp.c_str(),
			suffix.c_str(), Core.ApplicationName, Core.UserName);
		if (FS.path_exist("$logs$"))
			FS.update_path(logFileName, "$logs$", logFileName);
		// Match w_open's spelling before reserving the path, even on case-sensitive volumes.
		xr_strlwr(logFileName);
#ifdef __APPLE__
		const std::string output = xr_mod_write_path(logFileName);
		const char* outputName = output.c_str();
#else
		const char* outputName = logFileName;
#endif
		VerifyPath(outputName);
		// Exclusive creation also protects simultaneous launches sharing the logs directory.
		FILE* reservation = fopen(xr_native_path(outputName), "wbx");
		if (reservation)
		{
			CHECK_OR_EXIT(fclose(reservation) == 0, "Can't close reserved log file");
			break;
		}
		CHECK_OR_EXIT(errno == EEXIST, "Can't create log file");
	}

	logFile = FS.w_open(logFileName);
	CHECK_OR_EXIT(logFile, "Can't create log file");
}

void xrLogger::InternalPrintRecord()
{
	LogRecord theRecord;

	{
		xrCriticalSectionGuard g(&logDataGuard);
		theRecord = logData->front();
		logData->pop();
	}

	xr_vector<xr_string> LogLines = theRecord.Message.Split('\n');

	string256 TimeOfDay = {};

	PROF_EVENT("Log: Apply Messages", PROF_CAT(IO))
		int TimeOfDaySize = 0;
	for (const xr_string& line : LogLines)
	{
		string4096 finalLine;
		xr_strconcat(finalLine, TimeOfDay, line.c_str());

		int FinalSize = TimeOfDaySize + (int)line.size();
		// line is ready, ready up everything

		// Output to MSVC debug output
		if (IsDebuggerPresent() && !bFastDebugLog)
		{
			OutputDebugStringA(finalLine);
			OutputDebugStringA("\n");
		}

		// demonized: add tempLogData in case the logFile initialization takes time
		if (logFile != nullptr)
		{
			IWriter* mutableWritter = (IWriter*)logFile;

			while (!tempLogData.empty())
			{
				auto line = tempLogData.front();
				tempLogData.pop();
				mutableWritter->w(line.c_str(), line.size());
				mutableWritter->w("\r\n", 2);
			}

			// write to file
			mutableWritter->w(finalLine, FinalSize);
			mutableWritter->w("\r\n", 2);
			if (bImmediateMode)
                InternalFlushLog();
		}
		else
		{
			tempLogData.push(finalLine);
		}

		xrCriticalSectionGuard guard(&logCallbackGuard);
		for (const LogCallback& FnCallback : logCallbackList)
		{
			FnCallback(finalLine);
		}
	}
}

void xrLogger::InternalPrintAllRecords()
{
#ifdef __APPLE__
	xrCriticalSectionGuard writerGuard(&logFlushGuard);
#endif
	while (true)
	{
		{
			xrCriticalSectionGuard g(&logDataGuard);
			if (logData->empty())
				break;
		}
		InternalPrintRecord();
	}
}

void xrLogger::LogThreadEntry()
{
	auto FlushLogIfRequestedLambda = [this]()
		{
			if (bFlushRequested)
			{
				InternalFlushLog();
				bFlushRequested = false;
			}
		};

	while (true)
	{
#ifdef __APPLE__
		if (logStopping)
			return;
#else
		if (!bIsAlive)
		{
			CloseHandle(hLogThread);
			return;
		}
#endif
		
		WaitForSingleObject(hLogThread, INFINITE);
		{
			PROF_EVENT("Log Frame", PROF_CAT(IO));
			InternalPrintAllRecords();
			PauseLogging();
			FlushLogIfRequestedLambda();
		}
	}
}

xrLogger::LogRecord::LogRecord(LPCSTR Msg, u32 sizeMsg)
	: Message(Msg, sizeMsg)
{}
