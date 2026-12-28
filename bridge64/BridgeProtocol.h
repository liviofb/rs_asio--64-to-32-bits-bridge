#pragma once

#include <cstdint>
#include <cstring>
#include <string>

#pragma pack(push, 8)

namespace bridge64
{
	constexpr uint32_t kProtocolVersion = 1;
	constexpr uint32_t kShmMagic = 0x36415352u; // "RSA6"
	constexpr uint32_t kMaxChannels = 64;
	constexpr uint32_t kMaxBufferDescs = kMaxChannels * 2;
	constexpr uint32_t kMaxClockSources = 16;

	enum Command : uint32_t
	{
		CMD_PING = 1,
		CMD_OPEN_DRIVER = 2,
		CMD_CLOSE_DRIVER = 3,
		CMD_GET_DRIVER_NAME = 4,
		CMD_GET_DRIVER_VERSION = 5,
		CMD_GET_ERROR_MESSAGE = 6,
		CMD_GET_CHANNELS = 7,
		CMD_GET_CHANNEL_INFO = 8,
		CMD_GET_BUFFER_SIZE = 9,
		CMD_CAN_SAMPLE_RATE = 10,
		CMD_GET_SAMPLE_RATE = 11,
		CMD_SET_SAMPLE_RATE = 12,
		CMD_GET_LATENCIES = 13,
		CMD_GET_CLOCK_SOURCES = 14,
		CMD_SET_CLOCK_SOURCE = 15,
		CMD_GET_SAMPLE_POSITION = 16,
		CMD_CREATE_BUFFERS = 17,
		CMD_DISPOSE_BUFFERS = 18,
		CMD_START = 19,
		CMD_STOP = 20,
		CMD_CONTROL_PANEL = 21,
		CMD_OUTPUT_READY = 22,
		CMD_FUTURE = 23,
		CMD_SHUTDOWN = 24,
	};

	struct BufferChannelSpec
	{
		int32_t isInput;
		int32_t channelNum;
	};

	struct BufferChannelLayout
	{
		int32_t isInput;
		int32_t channelNum;
		int32_t sampleType;
		uint32_t bytesPerBuffer;
		uint32_t offsetBuf0;
		uint32_t offsetBuf1;
	};

	struct ClockSourceWire
	{
		int32_t index;
		int32_t associatedChannel;
		int32_t associatedGroup;
		int32_t isCurrentSource;
		char name[32];
	};

	struct BridgeRequest
	{
		uint32_t version = kProtocolVersion;
		uint32_t command = 0;

		// Generic scalar parameters
		int32_t intArg0 = 0;
		int32_t intArg1 = 0;
		int32_t intArg2 = 0;
		int32_t intArg3 = 0;
		uint64_t u64Arg0 = 0;
		double doubleArg0 = 0.0;

		// Driver open parameters (CLSID string + optional DLL path)
		char clsidStr[64] = {};
		char dllPath[520] = {};

		// Buffer creation specs
		uint32_t numBufferSpecs = 0;
		uint32_t reserved0 = 0;
		BufferChannelSpec bufferSpecs[kMaxBufferDescs] = {};
	};

	struct BridgeResponse
	{
		uint32_t version = kProtocolVersion;
		uint32_t command = 0;
		int32_t status = 0; // ASIOError or ASIOBool depending on command
		int32_t intOut0 = 0;
		int32_t intOut1 = 0;
		int32_t intOut2 = 0;
		int32_t intOut3 = 0;
		uint32_t u32Out0 = 0;
		uint32_t u32Out1 = 0;
		uint32_t u32Out2 = 0;
		uint32_t u32Out3 = 0;
		double doubleOut0 = 0.0;

		char textOut[128] = {};

		// Clock sources response
		uint32_t numClockSources = 0;
		uint32_t reserved0 = 0;
		ClockSourceWire clockSources[kMaxClockSources] = {};

		// Shared memory info for CMD_CREATE_BUFFERS
		uint32_t shmTotalBytes = 0;
		uint32_t numBufferLayouts = 0;
		BufferChannelLayout bufferLayouts[kMaxBufferDescs] = {};
	};

	// Cache-line aligned shared memory header for real-time audio exchange
	struct alignas(64) BridgeShmHeader
	{
		uint32_t magic;
		uint32_t version;
		uint32_t bufferSizeFrames;
		uint32_t numBufferLayouts;
		uint32_t totalBytes;
		uint32_t reservedHeader[11];

		// Real-time synchronization fields (separate 64-byte cache line)
		alignas(64) volatile int32_t currentDoubleBufferIndex;
		volatile int32_t directProcess;
		volatile uint32_t callbackSeq;
		volatile int32_t shutdownFlag;
		volatile int32_t postOutputReady;
		volatile int32_t sampleRateChangedFlag;
		volatile double newSampleRate;
		uint32_t reservedRt[8];

		// Channel layouts describing byte offsets in this shared memory mapping
		BufferChannelLayout layouts[kMaxBufferDescs];
	};

	static_assert(sizeof(BufferChannelSpec) == 8, "BufferChannelSpec ABI mismatch");
	static_assert(sizeof(BufferChannelLayout) == 24, "BufferChannelLayout ABI mismatch");
	static_assert(sizeof(ClockSourceWire) == 48, "ClockSourceWire ABI mismatch");

	inline uint32_t AlignUp64(uint32_t value)
	{
		return (value + 63u) & ~63u;
	}

	inline uint32_t SampleTypeNumBytes(int32_t sampleType)
	{
		switch (sampleType)
		{
			case 0:  // ASIOSTInt16MSB
			case 16: // ASIOSTInt16LSB
				return 2;
			case 1:  // ASIOSTInt24MSB
			case 17: // ASIOSTInt24LSB
				return 3;
			case 2:  // ASIOSTInt32MSB
			case 3:  // ASIOSTFloat32MSB
			case 8:  // ASIOSTInt32MSB16
			case 9:  // ASIOSTInt32MSB18
			case 10: // ASIOSTInt32MSB20
			case 11: // ASIOSTInt32MSB24
			case 18: // ASIOSTInt32LSB
			case 19: // ASIOSTFloat32LSB
			case 24: // ASIOSTInt32LSB16
			case 25: // ASIOSTInt32LSB18
			case 26: // ASIOSTInt32LSB20
			case 27: // ASIOSTInt32LSB24
				return 4;
			case 4:  // ASIOSTFloat64MSB
			case 20: // ASIOSTFloat64LSB
				return 8;
			case 32: // ASIOSTDSDInt8LSB1
			case 33: // ASIOSTDSDInt8MSB1
			case 40: // ASIOSTDSDInt8NER8
				return 1;
			default:
				return 4;
		}
	}

	inline std::wstring MakePipeName(const std::wstring& sessionId)
	{
		return L"\\\\.\\pipe\\RS_ASIO_Bridge64_" + sessionId;
	}

	inline std::wstring MakeShmName(const std::wstring& sessionId)
	{
		return L"Local\\RS_ASIO_Bridge64_Shm_" + sessionId;
	}

	inline std::wstring MakeHostReadyEventName(const std::wstring& sessionId)
	{
		return L"Local\\RS_ASIO_Bridge64_HostReady_" + sessionId;
	}

	inline std::wstring MakeClientDoneEventName(const std::wstring& sessionId)
	{
		return L"Local\\RS_ASIO_Bridge64_ClientDone_" + sessionId;
	}
}

#pragma pack(pop)
