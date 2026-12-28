#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <avrt.h>
#include <objbase.h>
#include <unknwn.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "../RS_ASIO/asio.h"
#include "BridgeProtocol.h"

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "avrt.lib")
#pragma comment(lib, "advapi32.lib")

namespace
{
	typedef HRESULT(STDAPICALLTYPE* FnDllGetClassObject)(REFCLSID rClsID, REFIID riid, void** pv);

	struct RegistryDriverEntry
	{
		std::wstring name;
		std::wstring description;
		std::wstring clsidStr;
		CLSID clsid{};
		std::wstring dllPath;
	};

	std::ofstream g_LogFile;

	void LogMsg(const std::string& msg)
	{
		if (g_LogFile.is_open())
		{
			g_LogFile << "[bridge64] " << msg << std::endl;
			g_LogFile.flush();
		}
	}

	std::wstring Utf8OrAnsiToWide(const char* str)
	{
		if (!str || !*str)
			return {};
		int len = MultiByteToWideChar(CP_ACP, 0, str, -1, nullptr, 0);
		if (len <= 0)
			return {};
		std::wstring result(len - 1, L'\0');
		MultiByteToWideChar(CP_ACP, 0, str, -1, &result[0], len);
		return result;
	}

	std::string WideToAnsi(const std::wstring& wstr)
	{
		if (wstr.empty())
			return {};
		int len = WideCharToMultiByte(CP_ACP, 0, wstr.c_str(), -1, nullptr, 0, nullptr, nullptr);
		if (len <= 0)
			return {};
		std::string result(len - 1, '\0');
		WideCharToMultiByte(CP_ACP, 0, wstr.c_str(), -1, &result[0], len, nullptr, nullptr);
		return result;
	}

	const char* SampleTypeToString(ASIOSampleType type)
	{
		switch (type)
		{
			case ASIOSTInt16MSB: return "ASIOSTInt16MSB";
			case ASIOSTInt24MSB: return "ASIOSTInt24MSB";
			case ASIOSTInt32MSB: return "ASIOSTInt32MSB";
			case ASIOSTFloat32MSB: return "ASIOSTFloat32MSB";
			case ASIOSTFloat64MSB: return "ASIOSTFloat64MSB";
			case ASIOSTInt16LSB: return "ASIOSTInt16LSB";
			case ASIOSTInt24LSB: return "ASIOSTInt24LSB";
			case ASIOSTInt32LSB: return "ASIOSTInt32LSB";
			case ASIOSTFloat32LSB: return "ASIOSTFloat32LSB";
			case ASIOSTFloat64LSB: return "ASIOSTFloat64LSB";
			case ASIOSTInt32LSB16: return "ASIOSTInt32LSB16";
			case ASIOSTInt32LSB18: return "ASIOSTInt32LSB18";
			case ASIOSTInt32LSB20: return "ASIOSTInt32LSB20";
			case ASIOSTInt32LSB24: return "ASIOSTInt32LSB24";
			default: return "Unknown";
		}
	}

	bool ReadRegStringW(HKEY hKey, const wchar_t* valueName, std::wstring& out)
	{
		wchar_t buf[520] = {};
		DWORD type = 0;
		DWORD size = sizeof(buf) - sizeof(wchar_t);
		LSTATUS st = RegQueryValueExW(hKey, valueName, nullptr, &type, reinterpret_cast<BYTE*>(buf), &size);
		if (st != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || size == 0)
			return false;
		buf[size / sizeof(wchar_t)] = L'\0';
		out = buf;
		return !out.empty();
	}

	bool LookupInprocServer64(const std::wstring& clsidStr, std::wstring& outDllPath)
	{
		std::wstring keyPath = L"SOFTWARE\\Classes\\CLSID\\" + clsidStr + L"\\InprocServer32";
		HKEY hKey = nullptr;
		if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, keyPath.c_str(), 0, KEY_READ | KEY_WOW64_64KEY, &hKey) != ERROR_SUCCESS)
		{
			// Fallback to HKCR
			std::wstring hkcrPath = L"CLSID\\" + clsidStr + L"\\InprocServer32";
			if (RegOpenKeyExW(HKEY_CLASSES_ROOT, hkcrPath.c_str(), 0, KEY_READ | KEY_WOW64_64KEY, &hKey) != ERROR_SUCCESS)
				return false;
		}
		bool ok = ReadRegStringW(hKey, nullptr, outDllPath);
		RegCloseKey(hKey);
		return ok;
	}

	std::vector<RegistryDriverEntry> Enumerate64BitAsioDrivers()
	{
		std::vector<RegistryDriverEntry> result;
		HKEY hAsio = nullptr;
		if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASIO", 0, KEY_READ | KEY_WOW64_64KEY, &hAsio) != ERROR_SUCCESS)
			return result;

		wchar_t subKeyName[260] = {};
		for (DWORD idx = 0; ; ++idx)
		{
			DWORD nameLen = _countof(subKeyName);
			LSTATUS st = RegEnumKeyExW(hAsio, idx, subKeyName, &nameLen, nullptr, nullptr, nullptr, nullptr);
			if (st != ERROR_SUCCESS)
				break;

			HKEY hSub = nullptr;
			if (RegOpenKeyExW(hAsio, subKeyName, 0, KEY_READ | KEY_WOW64_64KEY, &hSub) == ERROR_SUCCESS)
			{
				RegistryDriverEntry entry;
				entry.name = subKeyName;
				ReadRegStringW(hSub, L"Description", entry.description);
				if (ReadRegStringW(hSub, L"CLSID", entry.clsidStr))
				{
					if (SUCCEEDED(CLSIDFromString(entry.clsidStr.c_str(), &entry.clsid)))
					{
						if (LookupInprocServer64(entry.clsidStr, entry.dllPath))
						{
							result.push_back(std::move(entry));
						}
					}
				}
				RegCloseKey(hSub);
			}
		}

		RegCloseKey(hAsio);
		return result;
	}

	bool ReadExact(HANDLE hPipe, void* buffer, DWORD numBytes)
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

	bool WriteExact(HANDLE hPipe, const void* buffer, DWORD numBytes)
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

	class BridgeServer
	{
	public:
		explicit BridgeServer(const std::wstring& sessionId)
			: m_SessionId(sessionId)
		{
			m_hEventStop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
		}

		~BridgeServer()
		{
			CloseDriver();
			if (m_hEventStop)
			{
				CloseHandle(m_hEventStop);
				m_hEventStop = nullptr;
			}
		}

		bool OpenDriver(const CLSID& clsid, const std::wstring& dllPath, void* sysHandle)
		{
			CloseDriver();

			IAsioDriver* driver = nullptr;
			HMODULE hMod = nullptr;

			if (!dllPath.empty())
			{
				hMod = LoadLibraryW(dllPath.c_str());
				if (hMod)
				{
					auto fnGetClassObject = reinterpret_cast<FnDllGetClassObject>(GetProcAddress(hMod, "DllGetClassObject"));
					if (fnGetClassObject)
					{
						IClassFactory* pFactory = nullptr;
						HRESULT hr = fnGetClassObject(clsid, __uuidof(IClassFactory), reinterpret_cast<void**>(&pFactory));
						if (SUCCEEDED(hr) && pFactory)
						{
							hr = pFactory->CreateInstance(nullptr, clsid, reinterpret_cast<void**>(&driver));
							pFactory->Release();
						}
					}
				}
			}

			if (!driver)
			{
				if (hMod)
				{
					FreeLibrary(hMod);
					hMod = nullptr;
				}
				HRESULT hr = CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, clsid, reinterpret_cast<void**>(&driver));
				if (FAILED(hr) || !driver)
				{
					LogMsg("Failed to instantiate 64-bit ASIO driver COM object.");
					return false;
				}
			}

			void* effectiveSysHandle = sysHandle ? sysHandle : reinterpret_cast<void*>(GetDesktopWindow());
			if (driver->init(effectiveSysHandle) == ASIOFalse)
			{
				char err[128] = {};
				driver->getErrorMessage(err);
				LogMsg(std::string("driver->init() failed: ") + err);
				driver->Release();
				if (hMod)
					FreeLibrary(hMod);
				return false;
			}

			m_Module = hMod;
			m_Driver = driver;
			s_Instance = this;
			return true;
		}

		void CloseDriver()
		{
			if (m_Streaming.load(std::memory_order_acquire))
			{
				StopStream();
			}
			DisposeBuffersInternal();

			if (m_Driver)
			{
				m_Driver->Release();
				m_Driver = nullptr;
			}
			if (m_Module)
			{
				FreeLibrary(m_Module);
				m_Module = nullptr;
			}
			if (s_Instance == this)
			{
				s_Instance = nullptr;
			}
		}

		IAsioDriver* GetDriver() const { return m_Driver; }

		void SignalStop()
		{
			m_Streaming.store(false, std::memory_order_release);
			if (m_ShmHeader)
			{
				m_ShmHeader->shutdownFlag = 1;
				MemoryBarrier();
			}
			if (m_hEventStop)
			{
				SetEvent(m_hEventStop);
			}
			if (m_hEventHostReady)
			{
				SetEvent(m_hEventHostReady);
			}
		}

		ASIOError CreateBuffersInternal(const bridge64::BridgeRequest& req, bridge64::BridgeResponse& resp)
		{
			if (!m_Driver)
				return ASE_NotPresent;

			DisposeBuffersInternal();

			const uint32_t numChannels = req.numBufferSpecs;
			const long bufferSize = req.intArg0;
			if (numChannels == 0 || numChannels > bridge64::kMaxBufferDescs || bufferSize <= 0)
				return ASE_InvalidParameter;

			m_DriverBuffers.resize(numChannels);
			std::vector<bridge64::BufferChannelLayout> layouts(numChannels);

			uint32_t currentOffset = bridge64::AlignUp64(static_cast<uint32_t>(sizeof(bridge64::BridgeShmHeader)));

			for (uint32_t i = 0; i < numChannels; ++i)
			{
				m_DriverBuffers[i].isInput = req.bufferSpecs[i].isInput ? ASIOTrue : ASIOFalse;
				m_DriverBuffers[i].channelNum = req.bufferSpecs[i].channelNum;
				m_DriverBuffers[i].buffers[0] = nullptr;
				m_DriverBuffers[i].buffers[1] = nullptr;

				ASIOChannelInfo ci{};
				ci.channel = m_DriverBuffers[i].channelNum;
				ci.isInput = m_DriverBuffers[i].isInput;
				ASIOError ciErr = m_Driver->getChannelInfo(&ci);
				if (ciErr != ASE_OK)
				{
					m_DriverBuffers.clear();
					return ciErr;
				}

				const uint32_t bytesPerSample = bridge64::SampleTypeNumBytes(static_cast<int32_t>(ci.type));
				const uint32_t bytesPerBuf = static_cast<uint32_t>(bufferSize) * bytesPerSample;
				const uint32_t alignedBytes = bridge64::AlignUp64(bytesPerBuf);

				layouts[i].isInput = m_DriverBuffers[i].isInput ? 1 : 0;
				layouts[i].channelNum = m_DriverBuffers[i].channelNum;
				layouts[i].sampleType = static_cast<int32_t>(ci.type);
				layouts[i].bytesPerBuffer = bytesPerBuf;
				layouts[i].offsetBuf0 = currentOffset;
				currentOffset += alignedBytes;
				layouts[i].offsetBuf1 = currentOffset;
				currentOffset += alignedBytes;
			}

			const uint32_t totalShmBytes = currentOffset;

			// Create synchronization events
			const std::wstring hostReadyName = bridge64::MakeHostReadyEventName(m_SessionId);
			const std::wstring clientDoneName = bridge64::MakeClientDoneEventName(m_SessionId);
			m_hEventHostReady = CreateEventW(nullptr, FALSE, FALSE, hostReadyName.c_str());
			m_hEventClientDone = CreateEventW(nullptr, FALSE, FALSE, clientDoneName.c_str());
			if (!m_hEventHostReady || !m_hEventClientDone)
			{
				DisposeBuffersInternal();
				return ASE_NoMemory;
			}

			// Create shared memory mapping
			const std::wstring shmName = bridge64::MakeShmName(m_SessionId);
			m_hShm = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, totalShmBytes, shmName.c_str());
			if (!m_hShm)
			{
				DisposeBuffersInternal();
				return ASE_NoMemory;
			}

			m_ShmBase = static_cast<uint8_t*>(MapViewOfFile(m_hShm, FILE_MAP_ALL_ACCESS, 0, 0, totalShmBytes));
			if (!m_ShmBase)
			{
				DisposeBuffersInternal();
				return ASE_NoMemory;
			}

			memset(m_ShmBase, 0, totalShmBytes);
			m_ShmHeader = reinterpret_cast<bridge64::BridgeShmHeader*>(m_ShmBase);
			m_ShmHeader->magic = bridge64::kShmMagic;
			m_ShmHeader->version = bridge64::kProtocolVersion;
			m_ShmHeader->bufferSizeFrames = static_cast<uint32_t>(bufferSize);
			m_ShmHeader->numBufferLayouts = numChannels;
			m_ShmHeader->totalBytes = totalShmBytes;
			m_ShmHeader->shutdownFlag = 0;
			m_ShmHeader->postOutputReady = 0;
			m_ShmHeader->sampleRateChangedFlag = 0;
			for (uint32_t i = 0; i < numChannels; ++i)
			{
				m_ShmHeader->layouts[i] = layouts[i];
			}

			m_Callbacks.bufferSwitch = &BridgeServer::StaticBufferSwitch;
			m_Callbacks.sampleRateDidChange = &BridgeServer::StaticSampleRateDidChange;
			m_Callbacks.asioMessage = &BridgeServer::StaticAsioMessage;
			m_Callbacks.bufferSwitchTimeInfo = &BridgeServer::StaticBufferSwitchTimeInfo;

			ASIOError err = m_Driver->createBuffers(m_DriverBuffers.data(), static_cast<long>(numChannels), bufferSize, &m_Callbacks);
			if (err != ASE_OK)
			{
				DisposeBuffersInternal();
				return err;
			}

			m_BuffersCreated = true;
			resp.shmTotalBytes = totalShmBytes;
			resp.numBufferLayouts = numChannels;
			for (uint32_t i = 0; i < numChannels; ++i)
			{
				resp.bufferLayouts[i] = layouts[i];
			}
			return ASE_OK;
		}

		ASIOError DisposeBuffersInternal()
		{
			ASIOError err = ASE_OK;
			if (m_Streaming.load(std::memory_order_acquire))
			{
				StopStream();
			}
			if (m_BuffersCreated && m_Driver)
			{
				err = m_Driver->disposeBuffers();
				m_BuffersCreated = false;
			}
			m_DriverBuffers.clear();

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
			return err;
		}

		ASIOError StartStream()
		{
			if (!m_Driver || !m_BuffersCreated || !m_ShmHeader)
				return ASE_NotPresent;

			ResetEvent(m_hEventStop);
			ResetEvent(m_hEventHostReady);
			ResetEvent(m_hEventClientDone);
			m_ShmHeader->shutdownFlag = 0;
			MemoryBarrier();

			m_Streaming.store(true, std::memory_order_release);
			ASIOError err = m_Driver->start();
			if (err != ASE_OK)
			{
				m_Streaming.store(false, std::memory_order_release);
			}
			return err;
		}

		ASIOError StopStream()
		{
			SignalStop();
			if (!m_Driver)
				return ASE_NotPresent;
			return m_Driver->stop();
		}

		void HandleRequest(const bridge64::BridgeRequest& req, bridge64::BridgeResponse& resp, bool& shouldExit)
		{
			resp = {};
			resp.version = bridge64::kProtocolVersion;
			resp.command = req.command;

			switch (req.command)
			{
				case bridge64::CMD_PING:
					resp.status = ASE_OK;
					break;

				case bridge64::CMD_OPEN_DRIVER:
				{
					CLSID clsid{};
					std::wstring clsidW = Utf8OrAnsiToWide(req.clsidStr);
					std::wstring dllW = Utf8OrAnsiToWide(req.dllPath);
					if (FAILED(CLSIDFromString(clsidW.c_str(), &clsid)))
					{
						resp.status = ASIOFalse;
						break;
					}
					void* sysHandle = reinterpret_cast<void*>(static_cast<uintptr_t>(req.u64Arg0));
					resp.status = OpenDriver(clsid, dllW, sysHandle) ? ASIOTrue : ASIOFalse;
					break;
				}

				case bridge64::CMD_CLOSE_DRIVER:
					CloseDriver();
					resp.status = ASE_OK;
					break;

				case bridge64::CMD_GET_DRIVER_NAME:
					if (m_Driver)
					{
						m_Driver->getDriverName(resp.textOut);
						resp.status = ASE_OK;
					}
					else
					{
						resp.status = ASE_NotPresent;
					}
					break;

				case bridge64::CMD_GET_DRIVER_VERSION:
					resp.intOut0 = m_Driver ? m_Driver->getDriverVersion() : 0;
					resp.status = m_Driver ? ASE_OK : ASE_NotPresent;
					break;

				case bridge64::CMD_GET_ERROR_MESSAGE:
					if (m_Driver)
					{
						m_Driver->getErrorMessage(resp.textOut);
						resp.status = ASE_OK;
					}
					else
					{
						strcpy_s(resp.textOut, "Driver not loaded");
						resp.status = ASE_NotPresent;
					}
					break;

				case bridge64::CMD_GET_CHANNELS:
					if (m_Driver)
					{
						long numIn = 0, numOut = 0;
						resp.status = m_Driver->getChannels(&numIn, &numOut);
						resp.intOut0 = numIn;
						resp.intOut1 = numOut;
					}
					else
					{
						resp.status = ASE_NotPresent;
					}
					break;

				case bridge64::CMD_GET_CHANNEL_INFO:
					if (m_Driver)
					{
						ASIOChannelInfo ci{};
						ci.channel = req.intArg0;
						ci.isInput = req.intArg1 ? ASIOTrue : ASIOFalse;
						resp.status = m_Driver->getChannelInfo(&ci);
						resp.intOut0 = ci.isActive;
						resp.intOut1 = ci.channelGroup;
						resp.intOut2 = static_cast<int32_t>(ci.type);
						memcpy(resp.textOut, ci.name, sizeof(ci.name));
						resp.textOut[sizeof(ci.name)] = '\0';
					}
					else
					{
						resp.status = ASE_NotPresent;
					}
					break;

				case bridge64::CMD_GET_BUFFER_SIZE:
					if (m_Driver)
					{
						long minS = 0, maxS = 0, prefS = 0, gran = 0;
						resp.status = m_Driver->getBufferSize(&minS, &maxS, &prefS, &gran);
						resp.intOut0 = minS;
						resp.intOut1 = maxS;
						resp.intOut2 = prefS;
						resp.intOut3 = gran;
					}
					else
					{
						resp.status = ASE_NotPresent;
					}
					break;

				case bridge64::CMD_CAN_SAMPLE_RATE:
					resp.status = m_Driver ? m_Driver->canSampleRate(req.doubleArg0) : ASE_NotPresent;
					break;

				case bridge64::CMD_GET_SAMPLE_RATE:
					if (m_Driver)
					{
						ASIOSampleRate rate = 0.0;
						resp.status = m_Driver->getSampleRate(&rate);
						resp.doubleOut0 = rate;
					}
					else
					{
						resp.status = ASE_NotPresent;
					}
					break;

				case bridge64::CMD_SET_SAMPLE_RATE:
					resp.status = m_Driver ? m_Driver->setSampleRate(req.doubleArg0) : ASE_NotPresent;
					break;

				case bridge64::CMD_GET_LATENCIES:
					if (m_Driver)
					{
						long inLat = 0, outLat = 0;
						resp.status = m_Driver->getLatencies(&inLat, &outLat);
						resp.intOut0 = inLat;
						resp.intOut1 = outLat;
					}
					else
					{
						resp.status = ASE_NotPresent;
					}
					break;

				case bridge64::CMD_GET_CLOCK_SOURCES:
					if (m_Driver)
					{
						long numSources = req.intArg0;
						if (numSources > static_cast<long>(bridge64::kMaxClockSources))
							numSources = static_cast<long>(bridge64::kMaxClockSources);
						if (numSources < 0)
							numSources = 0;

						ASIOClockSource clocks[bridge64::kMaxClockSources] = {};
						resp.status = m_Driver->getClockSources(clocks, &numSources);
						if (resp.status == ASE_OK)
						{
							resp.numClockSources = static_cast<uint32_t>(numSources);
							for (uint32_t i = 0; i < resp.numClockSources && i < bridge64::kMaxClockSources; ++i)
							{
								resp.clockSources[i].index = clocks[i].index;
								resp.clockSources[i].associatedChannel = clocks[i].associatedChannel;
								resp.clockSources[i].associatedGroup = clocks[i].associatedGroup;
								resp.clockSources[i].isCurrentSource = clocks[i].isCurrentSource;
								memcpy(resp.clockSources[i].name, clocks[i].name, sizeof(clocks[i].name));
							}
						}
					}
					else
					{
						resp.status = ASE_NotPresent;
					}
					break;

				case bridge64::CMD_SET_CLOCK_SOURCE:
					resp.status = m_Driver ? m_Driver->setClockSource(req.intArg0) : ASE_NotPresent;
					break;

				case bridge64::CMD_GET_SAMPLE_POSITION:
					if (m_Driver)
					{
						ASIOSamples sPos{};
						ASIOTimeStamp tStamp{};
						resp.status = m_Driver->getSamplePosition(&sPos, &tStamp);
						resp.u32Out0 = sPos.hi;
						resp.u32Out1 = sPos.lo;
						resp.u32Out2 = tStamp.hi;
						resp.u32Out3 = tStamp.lo;
					}
					else
					{
						resp.status = ASE_NotPresent;
					}
					break;

				case bridge64::CMD_CREATE_BUFFERS:
					resp.status = CreateBuffersInternal(req, resp);
					break;

				case bridge64::CMD_DISPOSE_BUFFERS:
					resp.status = DisposeBuffersInternal();
					break;

				case bridge64::CMD_START:
					resp.status = StartStream();
					break;

				case bridge64::CMD_STOP:
					resp.status = StopStream();
					break;

				case bridge64::CMD_CONTROL_PANEL:
					resp.status = m_Driver ? m_Driver->controlPanel() : ASE_NotPresent;
					break;

				case bridge64::CMD_OUTPUT_READY:
					resp.status = m_Driver ? m_Driver->outputReady() : ASE_NotPresent;
					break;

				case bridge64::CMD_FUTURE:
					resp.status = m_Driver ? m_Driver->future(req.intArg0, nullptr) : ASE_NotPresent;
					break;

				case bridge64::CMD_SHUTDOWN:
					CloseDriver();
					resp.status = ASE_OK;
					shouldExit = true;
					break;

				default:
					resp.status = ASE_InvalidParameter;
					break;
			}
		}

	private:
		void OnBufferSwitch(long doubleBufferIndex, ASIOBool directProcess)
		{
			if (!m_Streaming.load(std::memory_order_acquire) || !m_ShmHeader || !m_ShmBase)
				return;

			if (m_ShmHeader->shutdownFlag != 0)
				return;

			if (doubleBufferIndex != 0 && doubleBufferIndex != 1)
				return;

			// Elevate the driver's real-time audio callback thread once via MMCSS "Pro Audio"
			thread_local bool s_ThreadElevated = false;
			if (!s_ThreadElevated)
			{
				s_ThreadElevated = true;
				DWORD taskIndex = 0;
				AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
				SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
			}

			const uint32_t numLayouts = m_ShmHeader->numBufferLayouts;

			// 1. Copy input samples from 64-bit ASIO driver into Shared Memory
			for (uint32_t i = 0; i < numLayouts; ++i)
			{
				const auto& layout = m_ShmHeader->layouts[i];
				if (layout.isInput)
				{
					void* src = m_DriverBuffers[i].buffers[doubleBufferIndex];
					if (src)
					{
						uint32_t dstOff = (doubleBufferIndex == 0) ? layout.offsetBuf0 : layout.offsetBuf1;
						memcpy(m_ShmBase + dstOff, src, layout.bytesPerBuffer);
					}
				}
			}

			// 2. Publish buffer index and wake 32-bit RS_ASIO audio thread
			m_ShmHeader->currentDoubleBufferIndex = doubleBufferIndex;
			m_ShmHeader->directProcess = directProcess;
			m_ShmHeader->postOutputReady = 0;
			m_ShmHeader->callbackSeq = m_ShmHeader->callbackSeq + 1;
			MemoryBarrier();

			SetEvent(m_hEventHostReady);

			// 3. Wait for 32-bit RS_ASIO to finish processing & writing output into Shared Memory
			HANDLE waitHandles[2] = { m_hEventClientDone, m_hEventStop };
			DWORD waitRes = WaitForMultipleObjects(2, waitHandles, FALSE, 50);

			if (waitRes == WAIT_OBJECT_0 && m_ShmHeader->shutdownFlag == 0)
			{
				MemoryBarrier();
				// 4. Copy output samples from Shared Memory to 64-bit ASIO driver
				for (uint32_t i = 0; i < numLayouts; ++i)
				{
					const auto& layout = m_ShmHeader->layouts[i];
					if (!layout.isInput)
					{
						void* dst = m_DriverBuffers[i].buffers[doubleBufferIndex];
						if (dst)
						{
							uint32_t srcOff = (doubleBufferIndex == 0) ? layout.offsetBuf0 : layout.offsetBuf1;
							memcpy(dst, m_ShmBase + srcOff, layout.bytesPerBuffer);
						}
					}
				}

				if (m_ShmHeader->postOutputReady != 0 && m_Driver)
				{
					m_Driver->outputReady();
				}
			}
			else
			{
				// Timeout or stopping: output silence to avoid harsh noise
				for (uint32_t i = 0; i < numLayouts; ++i)
				{
					const auto& layout = m_ShmHeader->layouts[i];
					if (!layout.isInput)
					{
						void* dst = m_DriverBuffers[i].buffers[doubleBufferIndex];
						if (dst)
						{
							memset(dst, 0, layout.bytesPerBuffer);
						}
					}
				}
			}
		}

		void OnSampleRateDidChange(ASIOSampleRate sRate)
		{
			if (m_ShmHeader)
			{
				m_ShmHeader->newSampleRate = sRate;
				MemoryBarrier();
				m_ShmHeader->sampleRateChangedFlag = 1;
			}
		}

		long OnAsioMessage(long selector, long value, void* /*message*/, double* /*opt*/)
		{
			switch (selector)
			{
				case kAsioSelectorSupported:
					if (value == kAsioEngineVersion || value == kAsioSupportsTimeInfo)
						return 1;
					return 0;
				case kAsioEngineVersion:
					return 2;
				case kAsioSupportsTimeInfo:
					return 0;
				default:
					return 0;
			}
		}

		static void __cdecl StaticBufferSwitch(long doubleBufferIndex, ASIOBool directProcess)
		{
			if (s_Instance)
				s_Instance->OnBufferSwitch(doubleBufferIndex, directProcess);
		}

		static void __cdecl StaticSampleRateDidChange(ASIOSampleRate sRate)
		{
			if (s_Instance)
				s_Instance->OnSampleRateDidChange(sRate);
		}

		static long __cdecl StaticAsioMessage(long selector, long value, void* message, double* opt)
		{
			if (s_Instance)
				return s_Instance->OnAsioMessage(selector, value, message, opt);
			return 0;
		}

		static ASIOTime* __cdecl StaticBufferSwitchTimeInfo(ASIOTime* /*params*/, long doubleBufferIndex, ASIOBool directProcess)
		{
			if (s_Instance)
				s_Instance->OnBufferSwitch(doubleBufferIndex, directProcess);
			return nullptr;
		}

		static BridgeServer* s_Instance;

		std::wstring m_SessionId;
		HMODULE m_Module = nullptr;
		IAsioDriver* m_Driver = nullptr;
		bool m_BuffersCreated = false;
		std::atomic<bool> m_Streaming{ false };

		std::vector<ASIOBufferInfo> m_DriverBuffers;
		ASIOCallbacks m_Callbacks{};

		HANDLE m_hShm = nullptr;
		uint8_t* m_ShmBase = nullptr;
		bridge64::BridgeShmHeader* m_ShmHeader = nullptr;

		HANDLE m_hEventHostReady = nullptr;
		HANDLE m_hEventClientDone = nullptr;
		HANDLE m_hEventStop = nullptr;
	};

	BridgeServer* BridgeServer::s_Instance = nullptr;

	int RunListCommand()
	{
		auto drivers = Enumerate64BitAsioDrivers();
		std::cout << "Found " << drivers.size() << " 64-bit ASIO driver(s) in HKLM\\SOFTWARE\\ASIO:\n";
		for (size_t i = 0; i < drivers.size(); ++i)
		{
			const auto& d = drivers[i];
			std::cout << "  [" << i << "] Name: " << WideToAnsi(d.name) << "\n"
				<< "      Description: " << WideToAnsi(d.description) << "\n"
				<< "      CLSID:       " << WideToAnsi(d.clsidStr) << "\n"
				<< "      DLL:         " << WideToAnsi(d.dllPath) << "\n";
		}
		return 0;
	}

	int RunProbeCommand(const std::wstring& driverName)
	{
		auto drivers = Enumerate64BitAsioDrivers();
		const RegistryDriverEntry* found = nullptr;
		for (const auto& d : drivers)
		{
			if (_wcsicmp(d.name.c_str(), driverName.c_str()) == 0 ||
				_wcsicmp(d.description.c_str(), driverName.c_str()) == 0)
			{
				found = &d;
				break;
			}
		}

		if (!found)
		{
			std::cerr << "64-bit ASIO driver not found: " << WideToAnsi(driverName) << "\n";
			return 1;
		}

		std::cout << "Probing 64-bit ASIO driver: " << WideToAnsi(found->name) << "\n";
		std::cout << "  DLL: " << WideToAnsi(found->dllPath) << "\n";

		BridgeServer server(L"probe");
		if (!server.OpenDriver(found->clsid, found->dllPath, nullptr))
		{
			std::cerr << "Failed to initialize 64-bit ASIO driver.\n";
			return 2;
		}

		IAsioDriver* drv = server.GetDriver();
		char nameBuf[128] = {};
		drv->getDriverName(nameBuf);
		std::cout << "  Driver Name:    " << nameBuf << "\n";
		std::cout << "  Driver Version: " << drv->getDriverVersion() << "\n";

		ASIOSampleRate sr = 0.0;
		if (drv->getSampleRate(&sr) == ASE_OK)
			std::cout << "  Sample Rate:    " << sr << " Hz\n";
		else
			std::cout << "  Sample Rate:    (unavailable)\n";

		std::cout << "  Supports 44100: " << (drv->canSampleRate(44100.0) == ASE_OK ? "yes" : "no") << "\n";
		std::cout << "  Supports 48000: " << (drv->canSampleRate(48000.0) == ASE_OK ? "yes" : "no") << "\n";

		long minS = 0, maxS = 0, prefS = 0, gran = 0;
		if (drv->getBufferSize(&minS, &maxS, &prefS, &gran) == ASE_OK)
		{
			std::cout << "  Buffer Size:    min=" << minS << " max=" << maxS
				<< " preferred=" << prefS << " granularity=" << gran << "\n";
		}

		long numIn = 0, numOut = 0;
		if (drv->getChannels(&numIn, &numOut) == ASE_OK)
		{
			std::cout << "  Channels:       " << numIn << " input(s), " << numOut << " output(s)\n";
			for (long i = 0; i < numIn; ++i)
			{
				ASIOChannelInfo ci{};
				ci.channel = i;
				ci.isInput = ASIOTrue;
				if (drv->getChannelInfo(&ci) == ASE_OK)
				{
					std::cout << "    IN  [" << i << "] " << ci.name
						<< " | type=" << SampleTypeToString(ci.type) << " (" << ci.type << ")"
						<< " | group=" << ci.channelGroup << "\n";
				}
			}
			for (long i = 0; i < numOut; ++i)
			{
				ASIOChannelInfo ci{};
				ci.channel = i;
				ci.isInput = ASIOFalse;
				if (drv->getChannelInfo(&ci) == ASE_OK)
				{
					std::cout << "    OUT [" << i << "] " << ci.name
						<< " | type=" << SampleTypeToString(ci.type) << " (" << ci.type << ")"
						<< " | group=" << ci.channelGroup << "\n";
				}
			}
		}

		server.CloseDriver();
		return 0;
	}

	int RunServer(const std::wstring& sessionId, DWORD parentPid)
	{
		const std::wstring pipeName = bridge64::MakePipeName(sessionId);
		HANDLE hPipe = CreateNamedPipeW(
			pipeName.c_str(),
			PIPE_ACCESS_DUPLEX,
			PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
			1,
			65536,
			65536,
			0,
			nullptr);

		if (hPipe == INVALID_HANDLE_VALUE)
		{
			LogMsg("CreateNamedPipeW failed.");
			return 10;
		}

		BridgeServer server(sessionId);
		std::atomic<bool> watchdogStop{ false };
		HANDLE hMainThread = nullptr;
		DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &hMainThread, 0, FALSE, DUPLICATE_SAME_ACCESS);

		std::thread watchdogThread;
		if (parentPid != 0)
		{
			watchdogThread = std::thread([parentPid, &watchdogStop, &server, hMainThread]()
			{
				HANDLE hParent = OpenProcess(SYNCHRONIZE, FALSE, parentPid);
				if (!hParent)
					return;
				while (!watchdogStop.load(std::memory_order_acquire))
				{
					if (WaitForSingleObject(hParent, 250) == WAIT_OBJECT_0)
					{
						LogMsg("Parent process exited; shutting down bridge64.");
						server.SignalStop();
						if (hMainThread)
							CancelSynchronousIo(hMainThread);
						break;
					}
				}
				CloseHandle(hParent);
			});
		}

		BOOL connected = ConnectNamedPipe(hPipe, nullptr) ? TRUE : (GetLastError() == ERROR_PIPE_CONNECTED);
		if (connected)
		{
			bridge64::BridgeRequest req{};
			bridge64::BridgeResponse resp{};
			bool shouldExit = false;

			while (!shouldExit)
			{
				if (!ReadExact(hPipe, &req, sizeof(req)))
					break;

				server.HandleRequest(req, resp, shouldExit);

				if (!WriteExact(hPipe, &resp, sizeof(resp)))
					break;
			}
		}

		watchdogStop.store(true, std::memory_order_release);
		server.CloseDriver();

		FlushFileBuffers(hPipe);
		DisconnectNamedPipe(hPipe);
		CloseHandle(hPipe);

		if (watchdogThread.joinable())
			watchdogThread.join();
		if (hMainThread)
			CloseHandle(hMainThread);

		return 0;
	}
}

int wmain(int argc, wchar_t* argv[])
{
	HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	const bool comInit = SUCCEEDED(hr);

	std::wstring sessionId;
	std::wstring probeDriver;
	std::wstring logPath;
	DWORD parentPid = 0;
	bool listMode = false;

	for (int i = 1; i < argc; ++i)
	{
		std::wstring arg = argv[i];
		if (arg == L"--list")
		{
			listMode = true;
		}
		else if (arg == L"--probe" && i + 1 < argc)
		{
			probeDriver = argv[++i];
		}
		else if (arg == L"--session" && i + 1 < argc)
		{
			sessionId = argv[++i];
		}
		else if (arg == L"--parent-pid" && i + 1 < argc)
		{
			parentPid = static_cast<DWORD>(_wtoi(argv[++i]));
		}
		else if (arg == L"--log" && i + 1 < argc)
		{
			logPath = argv[++i];
		}
	}

	if (!logPath.empty())
	{
		g_LogFile.open(logPath, std::ios::out | std::ios::app);
	}

	int exitCode = 0;
	if (listMode)
	{
		exitCode = RunListCommand();
	}
	else if (!probeDriver.empty())
	{
		exitCode = RunProbeCommand(probeDriver);
	}
	else if (!sessionId.empty())
	{
		exitCode = RunServer(sessionId, parentPid);
	}
	else
	{
		std::cout << "RS_ASIO bridge64 (x64 ASIO bridge helper)\n"
			<< "Usage:\n"
			<< "  bridge64.exe --list\n"
			<< "  bridge64.exe --probe \"<Driver Name>\"\n"
			<< "  bridge64.exe --session <id> [--parent-pid <pid>] [--log <file>]\n";
		exitCode = 0;
	}

	if (comInit)
		CoUninitialize();

	return exitCode;
}
