#pragma once

#include "ComBaseUnknown.h"
#include "../bridge64/BridgeProtocol.h"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

class Bridge64AsioDriver : public ComBaseUnknown<IAsioDriver>
{
public:
	Bridge64AsioDriver(const CLSID& clsid, const std::string& dllPath, const std::wstring& bridgeExePath = L"");
	virtual ~Bridge64AsioDriver();

	bool IsConnected() const { return m_hPipe != INVALID_HANDLE_VALUE; }

	// IAsioDriver
	virtual ASIOBool init(void* sysHandle) override;
	virtual void getDriverName(char* name) override;
	virtual long getDriverVersion() override;
	virtual void getErrorMessage(char* string) override;
	virtual ASIOError start() override;
	virtual ASIOError stop() override;
	virtual ASIOError getChannels(long* numInputChannels, long* numOutputChannels) override;
	virtual ASIOError getLatencies(long* inputLatency, long* outputLatency) override;
	virtual ASIOError getBufferSize(long* minSize, long* maxSize, long* preferredSize, long* granularity) override;
	virtual ASIOError canSampleRate(ASIOSampleRate sampleRate) override;
	virtual ASIOError getSampleRate(ASIOSampleRate* sampleRate) override;
	virtual ASIOError setSampleRate(ASIOSampleRate sampleRate) override;
	virtual ASIOError getClockSources(ASIOClockSource* clocks, long* numSources) override;
	virtual ASIOError setClockSource(long reference) override;
	virtual ASIOError getSamplePosition(ASIOSamples* sPos, ASIOTimeStamp* tStamp) override;
	virtual ASIOError getChannelInfo(ASIOChannelInfo* info) override;
	virtual ASIOError createBuffers(ASIOBufferInfo* bufferInfos, long numChannels, long bufferSize, ASIOCallbacks* callbacks) override;
	virtual ASIOError disposeBuffers() override;
	virtual ASIOError controlPanel() override;
	virtual ASIOError future(long selector, void* opt) override;
	virtual ASIOError outputReady() override;

private:
	bool LaunchAndConnect(const std::wstring& bridgeExePath);
	std::wstring ResolveBridgeExePath(const std::wstring& configuredPath) const;
	bool SendRpc(const bridge64::BridgeRequest& req, bridge64::BridgeResponse& resp);
	void StopAudioThread();
	void UnmapSharedMemory();
	void AudioThreadMain();
	void ShutdownBridge();

	CLSID m_Clsid{};
	std::string m_DllPath;
	std::wstring m_SessionId;

	HANDLE m_hJob = nullptr;
	HANDLE m_hProcess = nullptr;
	HANDLE m_hPipe = INVALID_HANDLE_VALUE;
	std::mutex m_PipeMutex;

	HANDLE m_hShm = nullptr;
	uint8_t* m_ShmBase = nullptr;
	bridge64::BridgeShmHeader* m_ShmHeader = nullptr;
	HANDLE m_hEventHostReady = nullptr;
	HANDLE m_hEventClientDone = nullptr;

	ASIOCallbacks m_Callbacks{};
	std::thread m_AudioThread;
	std::atomic<bool> m_StopAudioThread{ false };
	std::atomic<bool> m_Streaming{ false };
	bool m_DriverSupportsOutputReady = false;
	bool m_Initialized = false;
};
