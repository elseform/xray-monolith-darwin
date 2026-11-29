#pragma once
// macOS: DirectPlay is not available. This header carries the constants and
// value types that engine and game headers refer to, plus opaque interface
// names. The transport that replaces DirectPlay (xrNetServer port) defines the
// behaviour; nothing here implements networking.
#include <cstdint>
#include <d3d9.h> // GUID (engine darwin shim)

typedef uint32_t DPNID;
typedef const GUID& REFIID;

#define DPNSEND_NOCOMPLETE 0x0001
#define DPNSEND_GUARANTEED 0x0008
#define DPNSEND_NONSEQUENTIAL 0x0010
#define DPNSEND_PRIORITY_HIGH 0x0080

struct DPN_CONNECTION_INFO
{
	uint32_t dwSize;
	uint32_t dwRoundTripLatencyMS;
	uint32_t dwThroughputBPS;
	uint32_t dwPeakThroughputBPS;
	uint32_t dwBytesSentGuaranteed;
	uint32_t dwPacketsSentGuaranteed;
	uint32_t dwBytesSentNonGuaranteed;
	uint32_t dwPacketsSentNonGuaranteed;
	uint32_t dwBytesRetried;
	uint32_t dwPacketsRetried;
	uint32_t dwBytesDropped;
	uint32_t dwPacketsDropped;
	uint32_t dwMessagesTransmittedHighPriority;
	uint32_t dwMessagesTimedOutHighPriority;
	uint32_t dwMessagesTransmittedNormalPriority;
	uint32_t dwMessagesTimedOutNormalPriority;
	uint32_t dwMessagesTransmittedLowPriority;
	uint32_t dwMessagesTimedOutLowPriority;
	uint32_t dwBytesReceivedGuaranteed;
	uint32_t dwPacketsReceivedGuaranteed;
	uint32_t dwBytesReceivedNonGuaranteed;
	uint32_t dwPacketsReceivedNonGuaranteed;
	uint32_t dwMessagesReceived;
};

struct DPN_APPLICATION_DESC
{
	uint32_t dwSize;
	uint32_t dwFlags;
	GUID guidInstance;
	GUID guidApplication;
	uint32_t dwMaxPlayers;
	uint32_t dwCurrentPlayers;
	wchar_t* pwszSessionName;
	wchar_t* pwszPassword;
	void* pvReservedData;
	uint32_t dwReservedDataSize;
	void* pvApplicationReservedData;
	uint32_t dwApplicationReservedDataSize;
};

struct IDirectPlay8Address;
struct IDirectPlay8Client;
struct IDirectPlay8Server;
