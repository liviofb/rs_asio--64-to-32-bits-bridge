#include "stdafx.h"
#include "Bridge64AsioDriver.h"

namespace
{
	std::atomic<uint32_t> g_SessionCounter{ 0 };

	typedef HANDLE(WINAPI* FnAvSetMmThreadCharacteristicsW)(LPCWSTR TaskName, LPDWORD TaskIndex);
	typedef BOOL(WINAPI* FnAvRevertMmThreadCharacteristics)(HANDLE AvrtHandle);

	struct SystemAvrt
	{
		HMODULE hMod = nullptr;
		FnAvSetMmThreadCharacteristicsW setChars = nullptr;
		FnAvRevertMmThreadCharacteristics revertChars = nullptr;

		SystemAvrt()
		{
			// Load the real Windows system avrt.dll directly so we never recurse into RS_ASIO's proxy avrt.dll
			wchar_t sysDir[MAX_PATH] = {};
			if (GetSystemDirectoryW(sysDir, MAX_PATH) > 0)
			{
				std::wstring avrtPath = std::wstring(sysDir) + L"\\avrt.dll";
				hMod = LoadLibraryW(avrtPath.c_str());
				if (hMod)
				{
					setChars = reinterpret_cast<FnAvSetMmThreadCharacteristicsW>(GetProcAddress(hMod, "AvSetMmThreadCharacteristicsW"));
					revertChars = reinterpret_cast<FnAvRevertMmThreadCharacteristics>(GetProcAddress(hMod, "AvRevertMmThreadCharacteristics"));
				}
			}
		}
	};

	const SystemAvrt& GetSystemAvrt()
	{
		static SystemAvrt instance;
		return instance;
	}

	bool PipeReadExact(HANDLE hPipe, void* buffer, DWORD numBytes)
	{
		BYTE* ptr = static_cast<BYTE*>(buffer);
		DWORD remaining = numBytes;
		while (remaining > 0)
		{
			DWORD read = 0;
			if (!ReadFile(hPipe, ptr, remaining, &read, nullptr) || read == 0)
				return false;
			ptr += read;
			remaining -= read;
		}
		return true;
	}

	bool PipeWriteExact(HANDLE hPipe, const void* buffer, DWORD numBytes)
	{
		const BYTE* ptr = static_cast<const BYTE*>(buffer);
		DWORD remaining = numBytes;
		while (remaining > 0)
		{
			DWORD written = 0;
			if (!WriteFile(hPipe, ptr, remaining, &written, nullptr) || written == 0)
				return false;
			ptr += written;
			remaining -= written;
		}
		return true;
	}

	bool FileExistsW(const std::wstring& path)
	{
		DWORD attrs = GetFileAttributesW(path.c_str());
		return (attrs != INVALID_FILE_ATTRIBUTES) && ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0);
	}
}

Bridge64AsioDriver::Bridge64AsioDriver(const CLSID& clsid, const std::string& dllPath, const std::wstring& bridgeExePath)
	: m_Clsid(clsid)
	, m_DllPath(dllPath)
{
	const uint32_t seq = ++g_SessionCounter;
	m_SessionId = std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(seq);

	LaunchAndConnect(bridgeExePath);
}

Bridge64AsioDriver::~Bridge64AsioDriver()
{
	ShutdownBridge();
}

std::wstring Bridge64AsioDriver::ResolveBridgeExePath(const std::wstring& configuredPath) const
{
	if (!configuredPath.empty())
	{
		if (FileExistsW(configuredPath))
			return configuredPath;

		std::wstring relativeToGame = GetGamePath() + configuredPath;
		if (FileExistsW(relativeToGame))
			return relativeToGame;
	}

	// 1. Next to Rocksmith / RS_ASIO.ini
	std::wstring candidate = GetGamePath() + L"bridge64.exe";
	if (FileExistsW(candidate))
		return candidate;

	// 2. Next to RS_ASIO.dll itself
	HMODULE hSelf = nullptr;
	if (GetModuleHandleExW(
		GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		reinterpret_cast<LPCWSTR>(&GetSystemAvrt),
		&hSelf))
	{
		wchar_t dllBuf[MAX_PATH] = {};
		if (GetModuleFileNameW(hSelf, dllBuf, MAX_PATH) > 0)
		{
			std::wstring dir = dllBuf;
			size_t slash = dir.find_last_of(L"\\/");
			if (slash != std::wstring::npos)
			{
				dir.resize(slash + 1);
				candidate = dir + L"bridge64.exe";
				if (FileExistsW(candidate))
					return candidate;
			}
		}
	}

	return GetGamePath() + L"bridge64.exe";
}

bool Bridge64AsioDriver::LaunchAndConnect(const std::wstring& bridgeExePath)
{
	const std::wstring exePath = ResolveBridgeExePath(bridgeExePath);
	if (!FileExistsW(exePath))
	{
		rslog::error_ts() << "Bridge64AsioDriver: bridge64.exe not found at \"" << exePath << "\"" << std::endl;
		return false;
	}

	// Create Job Object so bridge64.exe always terminates if the game exits or crashes
	m_hJob = CreateJobObjectW(nullptr, nullptr);
	if (m_hJob)
	{
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
		jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
		if (!SetInformationJobObject(m_hJob, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli)))
		{
			rslog::info_ts() << "Bridge64AsioDriver: SetInformationJobObject failed (err=" << GetLastError() << "), relying on parent-pid watchdog" << std::endl;
			CloseHandle(m_hJob);
			m_hJob = nullptr;
		}
	}

	std::wstring cmdLine = L"\"" + exePath + L"\" --session " + m_SessionId + L" --parent-pid " + std::to_wstring(GetCurrentProcessId());
	std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
	cmdBuf.push_back(L'\0');

	STARTUPINFOW si{};
	si.cb = sizeof(si);
	PROCESS_INFORMATION pi{};

	rslog::info_ts() << "Bridge64AsioDriver: launching \"" << exePath << "\" (session=" << m_SessionId << ")" << std::endl;

	BOOL created = CreateProcessW(
		exePath.c_str(),
		cmdBuf.data(),
		nullptr,
		nullptr,
		FALSE,
		CREATE_NO_WINDOW | CREATE_SUSPENDED,
		nullptr,
		nullptr,
		&si,
		&pi);

	if (!created)
	{
		rslog::error_ts() << "Bridge64AsioDriver: CreateProcessW failed (err=" << GetLastError() << ")" << std::endl;
		return false;
	}

	if (m_hJob)
	{
		if (!AssignProcessToJobObject(m_hJob, pi.hProcess))
		{
			rslog::info_ts() << "Bridge64AsioDriver: AssignProcessToJobObject failed (err=" << GetLastError() << "), parent-pid watchdog remains active" << std::endl;
		}
	}

	ResumeThread(pi.hThread);
	CloseHandle(pi.hThread);
	m_hProcess = pi.hProcess;

	// Connect to the Named Pipe created by bridge64.exe
	const std::wstring pipeName = bridge64::MakePipeName(m_SessionId);
	const DWORD deadline = GetTickCount() + 5000;

	while (GetTickCount() < deadline)
	{
		HANDLE hPipe = CreateFileW(
			pipeName.c_str(),
			GENERIC_READ | GENERIC_WRITE,
			0,
			nullptr,
			OPEN_EXISTING,
			0,
			nullptr);

		if (hPipe != INVALID_HANDLE_VALUE)
		{
			m_hPipe = hPipe;
			rslog::info_ts() << "Bridge64AsioDriver: connected to bridge64 pipe." << std::endl;
			return true;
		}

		DWORD err = GetLastError();
		if (err == ERROR_PIPE_BUSY)
		{
			WaitNamedPipeW(pipeName.c_str(), 100);
		}
		else
		{
			// Check if bridge64.exe exited early
			if (WaitForSingleObject(m_hProcess, 10) == WAIT_OBJECT_0)
			{
				DWORD exitCode = 0;
				GetExitCodeProcess(m_hProcess, &exitCode);
				rslog::error_ts() << "Bridge64AsioDriver: bridge64.exe exited prematurely (code=" << exitCode << ")" << std::endl;
				return false;
			}
			Sleep(15);
		}
	}

	rslog::error_ts() << "Bridge64AsioDriver: timed out connecting to bridge64 pipe." << std::endl;
	return false;
}

bool Bridge64AsioDriver::SendRpc(const bridge64::BridgeRequest& req, bridge64::BridgeResponse& resp)
{
	std::lock_guard<std::mutex> lock(m_PipeMutex);
	if (m_hPipe == INVALID_HANDLE_VALUE)
		return false;

	if (!PipeWriteExact(m_hPipe, &req, sizeof(req)))
		return false;

	if (!PipeReadExact(m_hPipe, &resp, sizeof(resp)))
		return false;

	return resp.version == bridge64::kProtocolVersion && resp.command == req.command;
}

void Bridge64AsioDriver::StopAudioThread()
{
	m_StopAudioThread.store(true, std::memory_order_release);
	m_Streaming.store(false, std::memory_order_release);

	if (m_ShmHeader)
	{
		m_ShmHeader->shutdownFlag = 1;
		MemoryBarrier();
	}
	if (m_hEventHostReady)
		SetEvent(m_hEventHostReady);
	if (m_hEventClientDone)
		SetEvent(m_hEventClientDone);

	if (m_AudioThread.joinable())
		m_AudioThread.join();
}

void Bridge64AsioDriver::UnmapSharedMemory()
{
	if (m_ShmBase)
	{
		UnmapViewOfFile(m_ShmBase);
		m_ShmBase = nullptr;
		m_ShmHeader = nullptr;
	}
	if (m_hShm)
	{
		CloseHandle(m_hShm);
		m_hShm = nullptr;
	}
	if (m_hEventHostReady)
	{
		CloseHandle(m_hEventHostReady);
		m_hEventHostReady = nullptr;
	}
	if (m_hEventClientDone)
	{
		CloseHandle(m_hEventClientDone);
		m_hEventClientDone = nullptr;
	}
}

void Bridge64AsioDriver::AudioThreadMain()
{
	// Elevate 32-bit audio thread using Windows MMCSS "Pro Audio"
	HANDLE hAvrtTask = nullptr;
	const SystemAvrt& avrt = GetSystemAvrt();
	if (avrt.setChars)
	{
		DWORD taskIndex = 0;
		hAvrtTask = avrt.setChars(L"Pro Audio", &taskIndex);
	}
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);

	while (!m_StopAudioThread.load(std::memory_order_acquire))
	{
		DWORD waitRes = WaitForSingleObject(m_hEventHostReady, 50);
		if (waitRes != WAIT_OBJECT_0)
			continue;

		if (m_StopAudioThread.load(std::memory_order_acquire))
			break;

		if (!m_ShmHeader || m_ShmHeader->shutdownFlag != 0)
			break;

		MemoryBarrier();

		if (m_ShmHeader->sampleRateChangedFlag != 0)
		{
			ASIOSampleRate newRate = m_ShmHeader->newSampleRate;
			m_ShmHeader->sampleRateChangedFlag = 0;
			if (m_Callbacks.sampleRateDidChange)
				m_Callbacks.sampleRateDidChange(newRate);
		}

		const long doubleBufIdx = m_ShmHeader->currentDoubleBufferIndex;
		const ASIOBool directProc = m_ShmHeader->directProcess ? ASIOTrue : ASIOFalse;

		if (m_Callbacks.bufferSwitch)
		{
			m_Callbacks.bufferSwitch(doubleBufIdx, directProc);
		}

		MemoryBarrier();
		SetEvent(m_hEventClientDone);
	}

	if (hAvrtTask && avrt.revertChars)
	{
		avrt.revertChars(hAvrtTask);
	}
}

void Bridge64AsioDriver::ShutdownBridge()
{
	StopAudioThread();

	if (m_hPipe != INVALID_HANDLE_VALUE)
	{
		bridge64::BridgeRequest req{};
		req.command = bridge64::CMD_SHUTDOWN;
		bridge64::BridgeResponse resp{};
		SendRpc(req, resp);

		CloseHandle(m_hPipe);
		m_hPipe = INVALID_HANDLE_VALUE;
	}

	UnmapSharedMemory();

	if (m_hProcess)
	{
		if (WaitForSingleObject(m_hProcess, 1500) == WAIT_TIMEOUT)
		{
			TerminateProcess(m_hProcess, 0);
		}
		CloseHandle(m_hProcess);
		m_hProcess = nullptr;
	}

	if (m_hJob)
	{
		CloseHandle(m_hJob);
		m_hJob = nullptr;
	}
}

ASIOBool Bridge64AsioDriver::init(void* sysHandle)
{
	if (!IsConnected())
		return ASIOFalse;

	LPOLESTR clsidW = nullptr;
	if (FAILED(StringFromCLSID(m_Clsid, &clsidW)))
		return ASIOFalse;

	std::string clsidAnsi = ConvertWStrToStr(clsidW);
	CoTaskMemFree(clsidW);

	bridge64::BridgeRequest req{};
	req.command = bridge64::CMD_OPEN_DRIVER;
	req.u64Arg0 = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(sysHandle));
	strncpy_s(req.clsidStr, clsidAnsi.c_str(), _TRUNCATE);
	strncpy_s(req.dllPath, m_DllPath.c_str(), _TRUNCATE);

	bridge64::BridgeResponse resp{};
	if (!SendRpc(req, resp))
		return ASIOFalse;

	m_Initialized = (resp.status == ASIOTrue);
	return m_Initialized ? ASIOTrue : ASIOFalse;
}

void Bridge64AsioDriver::getDriverName(char* name)
{
	if (!name)
		return;
	name[0] = '\0';

	bridge64::BridgeRequest req{};
	req.command = bridge64::CMD_GET_DRIVER_NAME;
	bridge64::BridgeResponse resp{};
	if (SendRpc(req, resp) && resp.status == ASE_OK)
	{
		strncpy(name, resp.textOut, 32);
		name[31] = '\0';
	}
}

long Bridge64AsioDriver::getDriverVersion()
{
	bridge64::BridgeRequest req{};
	req.command = bridge64::CMD_GET_DRIVER_VERSION;
	bridge64::BridgeResponse resp{};
	if (SendRpc(req, resp) && resp.status == ASE_OK)
		return resp.intOut0;
	return 0;
}

void Bridge64AsioDriver::getErrorMessage(char* string)
{
	if (!string)
		return;
	string[0] = '\0';

	bridge64::BridgeRequest req{};
	req.command = bridge64::CMD_GET_ERROR_MESSAGE;
	bridge64::BridgeResponse resp{};
	if (SendRpc(req, resp))
	{
		strncpy(string, resp.textOut, 124);
		string[123] = '\0';
	}
}

ASIOError Bridge64AsioDriver::start()
{
	if (!m_ShmHeader || !m_hEventHostReady || !m_hEventClientDone)
		return ASE_NotPresent;

	StopAudioThread();

	m_StopAudioThread.store(false, std::memory_order_release);
	m_ShmHeader->shutdownFlag = 0;
	MemoryBarrier();

	m_Streaming.store(true, std::memory_order_release);
	m_AudioThread = std::thread(&Bridge64AsioDriver::AudioThreadMain, this);

	bridge64::BridgeRequest req{};
	req.command = bridge64::CMD_START;
	bridge64::BridgeResponse resp{};
	if (!SendRpc(req, resp) || resp.status != ASE_OK)
	{
		StopAudioThread();
		return resp.status != 0 ? resp.status : ASE_HWMalfunction;
	}

	return ASE_OK;
}

ASIOError Bridge64AsioDriver::stop()
{
	m_StopAudioThread.store(true, std::memory_order_release);
	m_Streaming.store(false, std::memory_order_release);

	if (m_ShmHeader)
	{
		m_ShmHeader->shutdownFlag = 1;
		MemoryBarrier();
	}
	if (m_hEventClientDone)
		SetEvent(m_hEventClientDone);
	if (m_hEventHostReady)
		SetEvent(m_hEventHostReady);

	bridge64::BridgeRequest req{};
	req.command = bridge64::CMD_STOP;
	bridge64::BridgeResponse resp{};
	bool ok = SendRpc(req, resp);

	if (m_AudioThread.joinable())
		m_AudioThread.join();

	return ok ? resp.status : ASE_HWMalfunction;
}

ASIOError Bridge64AsioDriver::getChannels(long* numInputChannels, long* numOutputChannels)
{
	bridge64::BridgeRequest req{};
	req.command = bridge64::CMD_GET_CHANNELS;
	bridge64::BridgeResponse resp{};
	if (!SendRpc(req, resp))
		return ASE_HWMalfunction;

	if (resp.status == ASE_OK)
	{
		if (numInputChannels) *numInputChannels = resp.intOut0;
		if (numOutputChannels) *numOutputChannels = resp.intOut1;
	}
	return resp.status;
}

ASIOError Bridge64AsioDriver::getLatencies(long* inputLatency, long* outputLatency)
{
	bridge64::BridgeRequest req{};
	req.command = bridge64::CMD_GET_LATENCIES;
	bridge64::BridgeResponse resp{};
	if (!SendRpc(req, resp))
		return ASE_HWMalfunction;

	if (resp.status == ASE_OK)
	{
		if (inputLatency) *inputLatency = resp.intOut0;
		if (outputLatency) *outputLatency = resp.intOut1;
	}
	return resp.status;
}

ASIOError Bridge64AsioDriver::getBufferSize(long* minSize, long* maxSize, long* preferredSize, long* granularity)
{
	bridge64::BridgeRequest req{};
	req.command = bridge64::CMD_GET_BUFFER_SIZE;
	bridge64::BridgeResponse resp{};
	if (!SendRpc(req, resp))
		return ASE_HWMalfunction;

	if (resp.status == ASE_OK)
	{
		if (minSize) *minSize = resp.intOut0;
		if (maxSize) *maxSize = resp.intOut1;
		if (preferredSize) *preferredSize = resp.intOut2;
		if (granularity) *granularity = resp.intOut3;
	}
	return resp.status;
}

ASIOError Bridge64AsioDriver::canSampleRate(ASIOSampleRate sampleRate)
{
	bridge64::BridgeRequest req{};
	req.command = bridge64::CMD_CAN_SAMPLE_RATE;
	req.doubleArg0 = sampleRate;
	bridge64::BridgeResponse resp{};
	if (!SendRpc(req, resp))
		return ASE_HWMalfunction;
	return resp.status;
}

ASIOError Bridge64AsioDriver::getSampleRate(ASIOSampleRate* sampleRate)
{
	bridge64::BridgeRequest req{};
	req.command = bridge64::CMD_GET_SAMPLE_RATE;
	bridge64::BridgeResponse resp{};
	if (!SendRpc(req, resp))
		return ASE_HWMalfunction;

	if (resp.status == ASE_OK && sampleRate)
		*sampleRate = resp.doubleOut0;
	return resp.status;
}

ASIOError Bridge64AsioDriver::setSampleRate(ASIOSampleRate sampleRate)
{
	bridge64::BridgeRequest req{};
	req.command = bridge64::CMD_SET_SAMPLE_RATE;
	req.doubleArg0 = sampleRate;
	bridge64::BridgeResponse resp{};
	if (!SendRpc(req, resp))
		return ASE_HWMalfunction;
	return resp.status;
}

ASIOError Bridge64AsioDriver::getClockSources(ASIOClockSource* clocks, long* numSources)
{
	if (!clocks || !numSources)
		return ASE_InvalidParameter;

	bridge64::BridgeRequest req{};
	req.command = bridge64::CMD_GET_CLOCK_SOURCES;
	req.intArg0 = *numSources;
	bridge64::BridgeResponse resp{};
	if (!SendRpc(req, resp))
		return ASE_HWMalfunction;

	if (resp.status == ASE_OK)
	{
		long count = static_cast<long>(resp.numClockSources);
		if (count > *numSources)
			count = *numSources;
		*numSources = count;
		for (long i = 0; i < count; ++i)
		{
			clocks[i].index = resp.clockSources[i].index;
			clocks[i].associatedChannel = resp.clockSources[i].associatedChannel;
			clocks[i].associatedGroup = resp.clockSources[i].associatedGroup;
			clocks[i].isCurrentSource = resp.clockSources[i].isCurrentSource;
			memcpy(clocks[i].name, resp.clockSources[i].name, sizeof(clocks[i].name));
		}
	}
	return resp.status;
}

ASIOError Bridge64AsioDriver::setClockSource(long reference)
{
	bridge64::BridgeRequest req{};
	req.command = bridge64::CMD_SET_CLOCK_SOURCE;
	req.intArg0 = reference;
	bridge64::BridgeResponse resp{};
	if (!SendRpc(req, resp))
		return ASE_HWMalfunction;
	return resp.status;
}

ASIOError Bridge64AsioDriver::getSamplePosition(ASIOSamples* sPos, ASIOTimeStamp* tStamp)
{
	bridge64::BridgeRequest req{};
	req.command = bridge64::CMD_GET_SAMPLE_POSITION;
	bridge64::BridgeResponse resp{};
	if (!SendRpc(req, resp))
		return ASE_HWMalfunction;

	if (resp.status == ASE_OK)
	{
		if (sPos)
		{
			sPos->hi = resp.u32Out0;
			sPos->lo = resp.u32Out1;
		}
		if (tStamp)
		{
			tStamp->hi = resp.u32Out2;
			tStamp->lo = resp.u32Out3;
		}
	}
	return resp.status;
}

ASIOError Bridge64AsioDriver::getChannelInfo(ASIOChannelInfo* info)
{
	if (!info)
		return ASE_InvalidParameter;

	bridge64::BridgeRequest req{};
	req.command = bridge64::CMD_GET_CHANNEL_INFO;
	req.intArg0 = info->channel;
	req.intArg1 = info->isInput ? 1 : 0;
	bridge64::BridgeResponse resp{};
	if (!SendRpc(req, resp))
		return ASE_HWMalfunction;

	if (resp.status == ASE_OK)
	{
		info->isActive = resp.intOut0 ? ASIOTrue : ASIOFalse;
		info->channelGroup = resp.intOut1;
		info->type = static_cast<ASIOSampleType>(resp.intOut2);
		memcpy(info->name, resp.textOut, sizeof(info->name));
		info->name[sizeof(info->name) - 1] = '\0';
	}
	return resp.status;
}

ASIOError Bridge64AsioDriver::createBuffers(ASIOBufferInfo* bufferInfos, long numChannels, long bufferSize, ASIOCallbacks* callbacks)
{
	if (!bufferInfos || !callbacks || numChannels <= 0 || static_cast<uint32_t>(numChannels) > bridge64::kMaxBufferDescs || bufferSize <= 0)
		return ASE_InvalidParameter;

	StopAudioThread();
	UnmapSharedMemory();

	m_Callbacks = *callbacks;

	bridge64::BridgeRequest req{};
	req.command = bridge64::CMD_CREATE_BUFFERS;
	req.intArg0 = bufferSize;
	req.numBufferSpecs = static_cast<uint32_t>(numChannels);
	for (long i = 0; i < numChannels; ++i)
	{
		req.bufferSpecs[i].isInput = bufferInfos[i].isInput ? 1 : 0;
		req.bufferSpecs[i].channelNum = bufferInfos[i].channelNum;
	}

	bridge64::BridgeResponse resp{};
	if (!SendRpc(req, resp))
		return ASE_HWMalfunction;

	if (resp.status != ASE_OK)
		return resp.status;

	if (resp.numBufferLayouts != static_cast<uint32_t>(numChannels) || resp.shmTotalBytes < sizeof(bridge64::BridgeShmHeader))
		return ASE_NoMemory;

	const std::wstring shmName = bridge64::MakeShmName(m_SessionId);
	m_hShm = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, shmName.c_str());
	if (!m_hShm)
	{
		rslog::error_ts() << "Bridge64AsioDriver: OpenFileMappingW failed (err=" << GetLastError() << ")" << std::endl;
		return ASE_NoMemory;
	}

	m_ShmBase = static_cast<uint8_t*>(MapViewOfFile(m_hShm, FILE_MAP_ALL_ACCESS, 0, 0, resp.shmTotalBytes));
	if (!m_ShmBase)
	{
		rslog::error_ts() << "Bridge64AsioDriver: MapViewOfFile failed (err=" << GetLastError() << ")" << std::endl;
		UnmapSharedMemory();
		return ASE_NoMemory;
	}

	m_ShmHeader = reinterpret_cast<bridge64::BridgeShmHeader*>(m_ShmBase);
	if (m_ShmHeader->magic != bridge64::kShmMagic || m_ShmHeader->version != bridge64::kProtocolVersion)
	{
		rslog::error_ts() << "Bridge64AsioDriver: invalid shared memory header" << std::endl;
		UnmapSharedMemory();
		return ASE_HWMalfunction;
	}

	const std::wstring hostReadyName = bridge64::MakeHostReadyEventName(m_SessionId);
	const std::wstring clientDoneName = bridge64::MakeClientDoneEventName(m_SessionId);
	m_hEventHostReady = OpenEventW(SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE, hostReadyName.c_str());
	m_hEventClientDone = OpenEventW(SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE, clientDoneName.c_str());
	if (!m_hEventHostReady || !m_hEventClientDone)
	{
		rslog::error_ts() << "Bridge64AsioDriver: OpenEventW failed (err=" << GetLastError() << ")" << std::endl;
		UnmapSharedMemory();
		return ASE_NoMemory;
	}

	// Point ASIOBufferInfo double-buffers directly into mapped Shared Memory (zero-copy on 32-bit side)
	for (long i = 0; i < numChannels; ++i)
	{
		bufferInfos[i].buffers[0] = m_ShmBase + resp.bufferLayouts[i].offsetBuf0;
		bufferInfos[i].buffers[1] = m_ShmBase + resp.bufferLayouts[i].offsetBuf1;
	}

	return ASE_OK;
}

ASIOError Bridge64AsioDriver::disposeBuffers()
{
	StopAudioThread();

	bridge64::BridgeRequest req{};
	req.command = bridge64::CMD_DISPOSE_BUFFERS;
	bridge64::BridgeResponse resp{};
	bool ok = SendRpc(req, resp);

	UnmapSharedMemory();
	return ok ? resp.status : ASE_HWMalfunction;
}

ASIOError Bridge64AsioDriver::controlPanel()
{
	bridge64::BridgeRequest req{};
	req.command = bridge64::CMD_CONTROL_PANEL;
	bridge64::BridgeResponse resp{};
	if (!SendRpc(req, resp))
		return ASE_HWMalfunction;
	return resp.status;
}

ASIOError Bridge64AsioDriver::future(long selector, void* /*opt*/)
{
	bridge64::BridgeRequest req{};
	req.command = bridge64::CMD_FUTURE;
	req.intArg0 = selector;
	bridge64::BridgeResponse resp{};
	if (!SendRpc(req, resp))
		return ASE_HWMalfunction;
	return resp.status;
}

ASIOError Bridge64AsioDriver::outputReady()
{
	// Fast lock-free path during real-time audio streaming (no Named Pipe I/O in callback!)
	if (m_Streaming.load(std::memory_order_acquire))
	{
		if (m_DriverSupportsOutputReady && m_ShmHeader)
		{
			m_ShmHeader->postOutputReady = 1;
			return ASE_OK;
		}
		return ASE_NotPresent;
	}

	bridge64::BridgeRequest req{};
	req.command = bridge64::CMD_OUTPUT_READY;
	bridge64::BridgeResponse resp{};
	if (!SendRpc(req, resp))
		return ASE_NotPresent;

	m_DriverSupportsOutputReady = (resp.status == ASE_OK);
	return resp.status;
}
