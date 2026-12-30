#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <shobjidl.h>
#include <shellapi.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace
{
	// Control IDs
	enum ControlId : int
	{
		IDC_TAB = 100,

		// Tab 0: Instalacao
		IDC_EDIT_GAMEPATH = 201,
		IDC_BTN_BROWSE = 202,
		IDC_BTN_AUTODETECT = 203,
		IDC_LBL_GAMESTATUS = 204,
		IDC_EDIT_FILESSTATUS = 205,
		IDC_BTN_INSTALL = 206,
		IDC_BTN_UNINSTALL = 207,
		IDC_BTN_OPENFOLDER = 208,
		IDC_BTN_OPENLOG = 209,
		IDC_BTN_PROBE = 210,

		// Tab 1: Configuracao RS_ASIO.ini
		IDC_CHK_ENABLEASIO = 301,
		IDC_CHK_WASAPIOUT = 302,
		IDC_CHK_WASAPIIN = 303,
		IDC_CHK_RATE441 = 304,
		IDC_CMB_BUFMODE = 305,
		IDC_EDIT_CUSTOMBUF = 306,
		IDC_CMB_RESAMPLE = 307,
		IDC_CHK_BRIDGE64 = 308,
		IDC_CHK_FORCEBRIDGE64 = 309,
		IDC_EDIT_BRIDGEPATH = 310,
		IDC_CMB_OUTDRIVER = 311,
		IDC_EDIT_OUTCH = 312,
		IDC_EDIT_OUTVOL = 313,
		IDC_CMB_IN0DRIVER = 314,
		IDC_EDIT_IN0CH = 315,
		IDC_CMB_IN1DRIVER = 316,
		IDC_EDIT_IN1CH = 317,
		IDC_BTN_LOADINI = 318,
		IDC_BTN_SAVEINI = 319,
		IDC_BTN_REFRESHDRV = 320,

		// Tab 2: Rocksmith.ini [Audio]
		IDC_RS_CHK_EXCLUSIVE = 401,
		IDC_RS_CHK_ULTRALOW = 402,
		IDC_RS_CHK_MIC = 403,
		IDC_RS_CHK_RTC = 404,
		IDC_RS_CHK_WDM = 405,
		IDC_RS_CHK_DSINK = 406,
		IDC_RS_CHK_DUMPLOG = 407,
		IDC_RS_EDIT_LATBUF = 408,
		IDC_RS_EDIT_MAXOUTBUF = 409,
		IDC_RS_BTN_PRESET = 410,
		IDC_RS_BTN_SAVE = 411,
		IDC_RS_BTN_LOAD = 412,
	};

	struct IniData
	{
		bool enableWasapiOutputs = false;
		bool enableWasapiInputs = false;
		bool enableAsio = true;
		bool gameSampleRate44100 = false;

		std::wstring bufferSizeMode = L"custom";
		std::wstring customBufferSize = L"144";
		std::wstring resamplingMode = L"Auto";
		bool enableBridge64 = true;
		bool forceBridge64 = true;
		std::wstring bridge64Path;

		std::wstring outDriver;
		std::wstring outBaseChannel = L"0";
		std::wstring outMasterVol = L"100";

		std::wstring in0Driver;
		std::wstring in0Channel = L"1";

		std::wstring in1Driver;
		std::wstring in1Channel;
	};

	struct RocksmithAudioIni
	{
		bool exclusiveMode = true;
		bool win32UltraLowLatencyMode = true;
		bool enableMicrophone = false;
		bool realToneCableOnly = false;
		bool forceWdm = false;
		bool forceDirectXSink = false;
		bool dumpAudioLog = false;
		std::wstring latencyBuffer = L"4";
		std::wstring maxOutputBufferSize = L"0";
	};

	HFONT g_hFont = nullptr;
	HFONT g_hFontBold = nullptr;
	HWND g_hMainWnd = nullptr;
	HWND g_hTab = nullptr;
	HWND g_hPageInstall = nullptr;
	HWND g_hPageConfig = nullptr;
	HWND g_hPageRsAudio = nullptr;
	HWND g_hTooltipInstall = nullptr;
	HWND g_hTooltipConfig = nullptr;
	HWND g_hTooltipRsAudio = nullptr;

	// Tab 0 controls
	HWND g_hEditGamePath = nullptr;
	HWND g_hLblGameStatus = nullptr;
	HWND g_hEditFilesStatus = nullptr;
	HWND g_hBtnBrowse = nullptr;
	HWND g_hBtnAutoDetect = nullptr;
	HWND g_hBtnInstall = nullptr;
	HWND g_hBtnUninstall = nullptr;
	HWND g_hBtnOpenFolder = nullptr;
	HWND g_hBtnOpenLog = nullptr;
	HWND g_hBtnProbe = nullptr;

	// Tab 1 controls
	HWND g_hChkEnableAsio = nullptr;
	HWND g_hChkWasapiOut = nullptr;
	HWND g_hChkWasapiIn = nullptr;
	HWND g_hChkRate441 = nullptr;
	HWND g_hCmbBufMode = nullptr;
	HWND g_hEditCustomBuf = nullptr;
	HWND g_hCmbResample = nullptr;
	HWND g_hChkBridge64 = nullptr;
	HWND g_hChkForceBridge64 = nullptr;
	HWND g_hEditBridgePath = nullptr;
	HWND g_hCmbOutDriver = nullptr;
	HWND g_hEditOutCh = nullptr;
	HWND g_hEditOutVol = nullptr;
	HWND g_hCmbIn0Driver = nullptr;
	HWND g_hEditIn0Ch = nullptr;
	HWND g_hCmbIn1Driver = nullptr;
	HWND g_hEditIn1Ch = nullptr;
	HWND g_hBtnSaveIni = nullptr;
	HWND g_hBtnLoadIni = nullptr;
	HWND g_hBtnRefreshDrv = nullptr;

	// Tab 2 controls (Rocksmith.ini [Audio])
	HWND g_hRsChkExclusive = nullptr;
	HWND g_hRsChkUltraLow = nullptr;
	HWND g_hRsChkMic = nullptr;
	HWND g_hRsChkRtc = nullptr;
	HWND g_hRsChkWdm = nullptr;
	HWND g_hRsChkDSink = nullptr;
	HWND g_hRsChkDumpLog = nullptr;
	HWND g_hRsEditLatBuf = nullptr;
	HWND g_hRsEditMaxOutBuf = nullptr;
	HWND g_hRsBtnPreset = nullptr;
	HWND g_hRsBtnSave = nullptr;
	HWND g_hRsBtnLoad = nullptr;

	std::wstring TrimW(const std::wstring& s)
	{
		size_t start = s.find_first_not_of(L" \t\r\n");
		if (start == std::wstring::npos) return {};
		size_t end = s.find_last_not_of(L" \t\r\n");
		return s.substr(start, end - start + 1);
	}

	std::string TrimA(const std::string& s)
	{
		size_t start = s.find_first_not_of(" \t\r\n");
		if (start == std::string::npos) return {};
		size_t end = s.find_last_not_of(" \t\r\n");
		return s.substr(start, end - start + 1);
	}

	std::string ToLowerA(std::string s)
	{
		std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return s;
	}

	std::wstring AnsiToWide(const std::string& s)
	{
		if (s.empty()) return {};
		int len = MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, nullptr, 0);
		if (len <= 1) return {};
		std::wstring out(len - 1, L'\0');
		MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, &out[0], len);
		return out;
	}

	std::string WideToAnsi(const std::wstring& s)
	{
		if (s.empty()) return {};
		int len = WideCharToMultiByte(CP_ACP, 0, s.c_str(), -1, nullptr, 0, nullptr, nullptr);
		if (len <= 1) return {};
		std::string out(len - 1, '\0');
		WideCharToMultiByte(CP_ACP, 0, s.c_str(), -1, &out[0], len, nullptr, nullptr);
		return out;
	}

	bool FileExistsW(const std::wstring& path)
	{
		DWORD a = GetFileAttributesW(path.c_str());
		return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
	}

	bool DirExistsW(const std::wstring& path)
	{
		DWORD a = GetFileAttributesW(path.c_str());
		return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
	}

	std::wstring EnsureTrailingSlash(std::wstring path)
	{
		path = TrimW(path);
		if (!path.empty() && path.back() != L'\\' && path.back() != L'/')
			path.push_back(L'\\');
		return path;
	}

	std::wstring GetExeDir()
	{
		wchar_t buf[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, buf, MAX_PATH);
		std::wstring dir = buf;
		size_t pos = dir.find_last_of(L"\\/");
		if (pos != std::wstring::npos)
			dir.resize(pos + 1);
		return dir;
	}

	std::wstring FindSourceFile(const std::wstring& fileName, bool is64Bit)
	{
		const std::wstring exeDir = GetExeDir();
		std::vector<std::wstring> candidates;
		// 1. Same directory as RS_ASIO_Setup.exe (portable / release zip layout)
		candidates.push_back(exeDir + fileName);
		// 2. Repo bin/ layouts relative to exeDir (e.g. bin\Win32\Release\ or bin\x64\Release\)
		if (is64Bit)
		{
			candidates.push_back(exeDir + L"..\\..\\x64\\Release\\" + fileName);
			candidates.push_back(exeDir + L"..\\..\\x64\\Debug\\" + fileName);
			candidates.push_back(exeDir + L"bin\\x64\\Release\\" + fileName);
		}
		else
		{
			candidates.push_back(exeDir + L"..\\..\\Win32\\Release\\" + fileName);
			candidates.push_back(exeDir + L"..\\..\\Win32\\Debug\\" + fileName);
			candidates.push_back(exeDir + L"bin\\Win32\\Release\\" + fileName);
		}
		candidates.push_back(exeDir + L"dist\\" + fileName);
		candidates.push_back(exeDir + L"..\\..\\..\\dist\\" + fileName);

		for (const auto& c : candidates)
		{
			if (FileExistsW(c))
				return c;
		}
		return {};
	}

	std::wstring GetWindowTextWStr(HWND hWnd)
	{
		int len = GetWindowTextLengthW(hWnd);
		if (len <= 0) return {};
		std::wstring s(len, L'\0');
		GetWindowTextW(hWnd, &s[0], len + 1);
		return s;
	}

	std::wstring AutoDetectRocksmithFolder()
	{
		// 1. If RS_ASIO_Setup.exe is already inside the game folder, use it first
		std::wstring exeDir = GetExeDir();
		if (FileExistsW(exeDir + L"Rocksmith2014.exe"))
		{
			if (!exeDir.empty() && (exeDir.back() == L'\\' || exeDir.back() == L'/'))
				exeDir.pop_back();
			return exeDir;
		}

		const std::vector<std::wstring> candidates = {
			L"C:\\Program Files (x86)\\Steam\\steamapps\\common\\Rocksmith2014",
			L"C:\\Program Files\\Steam\\steamapps\\common\\Rocksmith2014",
			L"D:\\SteamLibrary\\steamapps\\common\\Rocksmith2014",
			L"E:\\SteamLibrary\\steamapps\\common\\Rocksmith2014",
			L"F:\\SteamLibrary\\steamapps\\common\\Rocksmith2014",
			L"D:\\Games\\Rocksmith2014",
			L"C:\\Games\\Rocksmith2014",
		};
		for (const auto& dir : candidates)
		{
			if (FileExistsW(EnsureTrailingSlash(dir) + L"Rocksmith2014.exe"))
				return dir;
		}
		return {};
	}

	std::vector<std::wstring> EnumerateAllAsioDriverNames()
	{
		std::set<std::wstring> names;
		const REGSAM flags[2] = { KEY_READ | KEY_WOW64_32KEY, KEY_READ | KEY_WOW64_64KEY };
		for (REGSAM f : flags)
		{
			HKEY hKey = nullptr;
			if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASIO", 0, f, &hKey) == ERROR_SUCCESS)
			{
				wchar_t subName[260] = {};
				for (DWORD i = 0; ; ++i)
				{
					DWORD len = _countof(subName);
					if (RegEnumKeyExW(hKey, i, subName, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS)
						break;
					names.insert(subName);
				}
				RegCloseKey(hKey);
			}
		}
		return std::vector<std::wstring>(names.begin(), names.end());
	}

	bool ParseBoolA(const std::string& val, bool fallback)
	{
		std::string l = ToLowerA(TrimA(val));
		if (l == "1" || l == "true" || l == "yes") return true;
		if (l == "0" || l == "false" || l == "no") return false;
		return fallback;
	}

	bool LoadIniFile(const std::wstring& path, IniData& out)
	{
		std::ifstream f(path);
		if (!f.is_open())
			return false;

		out = IniData{};
		std::string section;
		std::string line;
		while (std::getline(f, line))
		{
			line = TrimA(line);
			if (line.empty() || line[0] == ';' || line[0] == '#')
				continue;
			if (line.front() == '[' && line.back() == ']')
			{
				section = ToLowerA(line.substr(1, line.size() - 2));
				continue;
			}
			size_t eq = line.find('=');
			if (eq == std::string::npos)
				continue;
			std::string key = ToLowerA(TrimA(line.substr(0, eq)));
			std::string val = TrimA(line.substr(eq + 1));

			if (section == "config")
			{
				if (key == "enablewasapioutputs") out.enableWasapiOutputs = ParseBoolA(val, out.enableWasapiOutputs);
				else if (key == "enablewasapiinputs") out.enableWasapiInputs = ParseBoolA(val, out.enableWasapiInputs);
				else if (key == "enableasio") out.enableAsio = ParseBoolA(val, out.enableAsio);
				else if (key == "gamesamplerate44100") out.gameSampleRate44100 = ParseBoolA(val, out.gameSampleRate44100);
			}
			else if (section == "asio")
			{
				if (key == "buffersizemode" && !val.empty()) out.bufferSizeMode = AnsiToWide(val);
				else if (key == "custombuffersize") out.customBufferSize = AnsiToWide(val);
				else if (key == "resamplingmode" && !val.empty()) out.resamplingMode = AnsiToWide(val);
				else if (key == "enablebridge64") out.enableBridge64 = ParseBoolA(val, out.enableBridge64);
				else if (key == "forcebridge64") out.forceBridge64 = ParseBoolA(val, out.forceBridge64);
				else if (key == "bridge64path") out.bridge64Path = AnsiToWide(val);
			}
			else if (section == "asio.output")
			{
				if (key == "driver") out.outDriver = AnsiToWide(val);
				else if (key == "basechannel" && !val.empty()) out.outBaseChannel = AnsiToWide(val);
				else if (key == "softwaremastervolumepercent" && !val.empty()) out.outMasterVol = AnsiToWide(val);
			}
			else if (section == "asio.input.0")
			{
				if (key == "driver") out.in0Driver = AnsiToWide(val);
				else if (key == "channel" && !val.empty()) out.in0Channel = AnsiToWide(val);
			}
			else if (section == "asio.input.1")
			{
				if (key == "driver") out.in1Driver = AnsiToWide(val);
				else if (key == "channel" && !val.empty()) out.in1Channel = AnsiToWide(val);
			}
		}
		return true;
	}

	bool SaveIniFile(const std::wstring& path, const IniData& data)
	{
		std::ofstream f(path, std::ios::out | std::ios::trunc);
		if (!f.is_open())
			return false;

		f << "[Config]\n"
		  << "EnableWasapiOutputs=" << (data.enableWasapiOutputs ? "1" : "0") << "\n"
		  << "EnableWasapiInputs=" << (data.enableWasapiInputs ? "1" : "0") << "\n"
		  << "EnableAsio=" << (data.enableAsio ? "1" : "0") << "\n"
		  << "GameSampleRate44100=" << (data.gameSampleRate44100 ? "true" : "false") << "\n\n"

		  << "[Asio]\n"
		  << "BufferSizeMode=" << WideToAnsi(data.bufferSizeMode.empty() ? L"driver" : data.bufferSizeMode) << "\n"
		  << "CustomBufferSize=" << WideToAnsi(data.customBufferSize) << "\n"
		  << "ResamplingMode=" << WideToAnsi(data.resamplingMode.empty() ? L"Auto" : data.resamplingMode) << "\n"
		  << "EnableBridge64=" << (data.enableBridge64 ? "1" : "0") << "\n"
		  << "ForceBridge64=" << (data.forceBridge64 ? "1" : "0") << "\n"
		  << "Bridge64Path=" << WideToAnsi(data.bridge64Path) << "\n\n"

		  << "[Asio.Output]\n"
		  << "Driver=" << WideToAnsi(data.outDriver) << "\n"
		  << "BaseChannel=" << WideToAnsi(data.outBaseChannel.empty() ? L"0" : data.outBaseChannel) << "\n"
		  << "AltBaseChannel=\n"
		  << "EnableSoftwareEndpointVolumeControl=1\n"
		  << "EnableSoftwareMasterVolumeControl=1\n"
		  << "SoftwareMasterVolumePercent=" << WideToAnsi(data.outMasterVol.empty() ? L"100" : data.outMasterVol) << "\n"
		  << "EnableRefCountHack=\n\n"

		  << "[Asio.Input.0]\n"
		  << "Driver=" << WideToAnsi(data.in0Driver) << "\n"
		  << "Channel=" << WideToAnsi(data.in0Channel.empty() ? L"0" : data.in0Channel) << "\n"
		  << "EnableSoftwareEndpointVolumeControl=1\n"
		  << "EnableSoftwareMasterVolumeControl=1\n"
		  << "SoftwareMasterVolumePercent=100\n"
		  << "EnableRefCountHack=\n\n"

		  << "[Asio.Input.1]\n"
		  << "Driver=" << WideToAnsi(data.in1Driver) << "\n"
		  << "Channel=" << WideToAnsi(data.in1Channel.empty() ? L"1" : data.in1Channel) << "\n"
		  << "EnableSoftwareEndpointVolumeControl=1\n"
		  << "EnableSoftwareMasterVolumeControl=1\n"
		  << "SoftwareMasterVolumePercent=100\n"
		  << "EnableRefCountHack=\n\n"

		  << "[Asio.Input.Mic]\n"
		  << "Driver=\n"
		  << "Channel=1\n"
		  << "EnableSoftwareEndpointVolumeControl=1\n"
		  << "EnableSoftwareMasterVolumeControl=1\n"
		  << "SoftwareMasterVolumePercent=100\n"
		  << "EnableRefCountHack=\n";

		return f.good();
	}

	bool LoadRocksmithAudioIni(const std::wstring& path, RocksmithAudioIni& out)
	{
		std::ifstream f(path);
		if (!f.is_open())
			return false;

		out = RocksmithAudioIni{};
		std::string section;
		std::string line;
		while (std::getline(f, line))
		{
			std::string trimmed = TrimA(line);
			if (trimmed.empty() || trimmed[0] == ';' || trimmed[0] == '#')
				continue;
			if (trimmed.front() == '[' && trimmed.back() == ']')
			{
				section = ToLowerA(trimmed.substr(1, trimmed.size() - 2));
				continue;
			}
			if (section != "audio")
				continue;

			size_t eq = trimmed.find('=');
			if (eq == std::string::npos)
				continue;
			std::string key = ToLowerA(TrimA(trimmed.substr(0, eq)));
			std::string val = TrimA(trimmed.substr(eq + 1));

			if (key == "exclusivemode") out.exclusiveMode = ParseBoolA(val, out.exclusiveMode);
			else if (key == "win32ultralowlatencymode") out.win32UltraLowLatencyMode = ParseBoolA(val, out.win32UltraLowLatencyMode);
			else if (key == "enablemicrophone") out.enableMicrophone = ParseBoolA(val, out.enableMicrophone);
			else if (key == "realtonecableonly") out.realToneCableOnly = ParseBoolA(val, out.realToneCableOnly);
			else if (key == "forcewdm") out.forceWdm = ParseBoolA(val, out.forceWdm);
			else if (key == "forcedirectxsink") out.forceDirectXSink = ParseBoolA(val, out.forceDirectXSink);
			else if (key == "dumpaudiolog") out.dumpAudioLog = ParseBoolA(val, out.dumpAudioLog);
			else if (key == "latencybuffer" && !val.empty()) out.latencyBuffer = AnsiToWide(val);
			else if (key == "maxoutputbuffersize" && !val.empty()) out.maxOutputBufferSize = AnsiToWide(val);
		}
		return true;
	}

	// Updates only the [Audio] section keys in Rocksmith.ini while preserving all other sections and keys
	bool SaveRocksmithAudioIni(const std::wstring& path, const RocksmithAudioIni& data)
	{
		std::vector<std::string> lines;
		{
			std::ifstream in(path);
			std::string line;
			while (std::getline(in, line))
			{
				if (!line.empty() && line.back() == '\r')
					line.pop_back();
				lines.push_back(line);
			}
		}

		struct KeyVal { const char* key; const char* keyLower; std::string val; bool written; };
		std::vector<KeyVal> kv = {
			{ "EnableMicrophone", "enablemicrophone", data.enableMicrophone ? "1" : "0", false },
			{ "ExclusiveMode", "exclusivemode", data.exclusiveMode ? "1" : "0", false },
			{ "LatencyBuffer", "latencybuffer", WideToAnsi(data.latencyBuffer.empty() ? L"4" : data.latencyBuffer), false },
			{ "ForceWDM", "forcewdm", data.forceWdm ? "1" : "0", false },
			{ "ForceDirectXSink", "forcedirectxsink", data.forceDirectXSink ? "1" : "0", false },
			{ "Win32UltraLowLatencyMode", "win32ultralowlatencymode", data.win32UltraLowLatencyMode ? "1" : "0", false },
			{ "DumpAudioLog", "dumpaudiolog", data.dumpAudioLog ? "1" : "0", false },
			{ "MaxOutputBufferSize", "maxoutputbuffersize", WideToAnsi(data.maxOutputBufferSize.empty() ? L"0" : data.maxOutputBufferSize), false },
			{ "RealToneCableOnly", "realtonecableonly", data.realToneCableOnly ? "1" : "0", false },
		};

		std::vector<std::string> outLines;
		bool inAudio = false;
		bool sawAudioSection = false;

		auto flushMissing = [&]()
		{
			for (auto& item : kv)
			{
				if (!item.written)
				{
					outLines.push_back(std::string(item.key) + "=" + item.val);
					item.written = true;
				}
			}
		};

		for (const auto& line : lines)
		{
			std::string trimmed = TrimA(line);
			if (!trimmed.empty() && trimmed.front() == '[' && trimmed.back() == ']')
			{
				if (inAudio)
					flushMissing();
				std::string sec = ToLowerA(trimmed.substr(1, trimmed.size() - 2));
				inAudio = (sec == "audio");
				if (inAudio) sawAudioSection = true;
				outLines.push_back(line);
				continue;
			}

			if (inAudio)
			{
				size_t eq = trimmed.find('=');
				if (eq != std::string::npos)
				{
					std::string k = ToLowerA(TrimA(trimmed.substr(0, eq)));
					bool matched = false;
					for (auto& item : kv)
					{
						if (k == item.keyLower)
						{
							outLines.push_back(std::string(item.key) + "=" + item.val);
							item.written = true;
							matched = true;
							break;
						}
					}
					if (matched)
						continue;
				}
			}
			outLines.push_back(line);
		}

		if (inAudio)
		{
			flushMissing();
		}
		else if (!sawAudioSection)
		{
			outLines.push_back("[Audio]");
			flushMissing();
		}

		std::ofstream out(path, std::ios::out | std::ios::trunc);
		if (!out.is_open())
			return false;
		for (const auto& l : outLines)
			out << l << "\n";
		return out.good();
	}

	void ApplyRsAudioToControls(const RocksmithAudioIni& d)
	{
		SendMessageW(g_hRsChkExclusive, BM_SETCHECK, d.exclusiveMode ? BST_CHECKED : BST_UNCHECKED, 0);
		SendMessageW(g_hRsChkUltraLow, BM_SETCHECK, d.win32UltraLowLatencyMode ? BST_CHECKED : BST_UNCHECKED, 0);
		SendMessageW(g_hRsChkMic, BM_SETCHECK, d.enableMicrophone ? BST_CHECKED : BST_UNCHECKED, 0);
		SendMessageW(g_hRsChkRtc, BM_SETCHECK, d.realToneCableOnly ? BST_CHECKED : BST_UNCHECKED, 0);
		SendMessageW(g_hRsChkWdm, BM_SETCHECK, d.forceWdm ? BST_CHECKED : BST_UNCHECKED, 0);
		SendMessageW(g_hRsChkDSink, BM_SETCHECK, d.forceDirectXSink ? BST_CHECKED : BST_UNCHECKED, 0);
		SendMessageW(g_hRsChkDumpLog, BM_SETCHECK, d.dumpAudioLog ? BST_CHECKED : BST_UNCHECKED, 0);
		SetWindowTextW(g_hRsEditLatBuf, d.latencyBuffer.c_str());
		SetWindowTextW(g_hRsEditMaxOutBuf, d.maxOutputBufferSize.c_str());
	}

	RocksmithAudioIni ReadRsAudioFromControls()
	{
		RocksmithAudioIni d;
		d.exclusiveMode = (SendMessageW(g_hRsChkExclusive, BM_GETCHECK, 0, 0) == BST_CHECKED);
		d.win32UltraLowLatencyMode = (SendMessageW(g_hRsChkUltraLow, BM_GETCHECK, 0, 0) == BST_CHECKED);
		d.enableMicrophone = (SendMessageW(g_hRsChkMic, BM_GETCHECK, 0, 0) == BST_CHECKED);
		d.realToneCableOnly = (SendMessageW(g_hRsChkRtc, BM_GETCHECK, 0, 0) == BST_CHECKED);
		d.forceWdm = (SendMessageW(g_hRsChkWdm, BM_GETCHECK, 0, 0) == BST_CHECKED);
		d.forceDirectXSink = (SendMessageW(g_hRsChkDSink, BM_GETCHECK, 0, 0) == BST_CHECKED);
		d.dumpAudioLog = (SendMessageW(g_hRsChkDumpLog, BM_GETCHECK, 0, 0) == BST_CHECKED);
		d.latencyBuffer = TrimW(GetWindowTextWStr(g_hRsEditLatBuf));
		d.maxOutputBufferSize = TrimW(GetWindowTextWStr(g_hRsEditMaxOutBuf));
		return d;
	}

	void LoadRsAudioFromSelectedGameDir(bool showFeedback)
	{
		std::wstring gameDir = TrimW(GetWindowTextWStr(g_hEditGamePath));
		if (gameDir.empty() || !DirExistsW(gameDir))
		{
			if (showFeedback)
				MessageBoxW(g_hMainWnd, L"Please select the game folder in the '1. Installation' tab first.", L"RS_ASIO Setup", MB_ICONWARNING);
			return;
		}
		std::wstring iniPath = EnsureTrailingSlash(gameDir) + L"Rocksmith.ini";
		RocksmithAudioIni data;
		if (LoadRocksmithAudioIni(iniPath, data))
		{
			ApplyRsAudioToControls(data);
			if (showFeedback)
				MessageBoxW(g_hMainWnd, L"Rocksmith.ini [Audio] loaded successfully.", L"RS_ASIO Setup", MB_ICONINFORMATION);
		}
		else if (showFeedback)
		{
			MessageBoxW(g_hMainWnd, L"Rocksmith.ini not found in this folder yet. Launch the game once or click Save to create one.", L"RS_ASIO Setup", MB_ICONINFORMATION);
		}
	}

	constexpr const wchar_t* kOutDisabledLabel = L"(Disabled - use WASAPI)";
	constexpr const wchar_t* kInDisabledLabel = L"(Disabled)";

	std::wstring NormalizeDriverComboValue(const std::wstring& raw)
	{
		std::wstring t = TrimW(raw);
		if (t.empty() || t == kOutDisabledLabel || t == kInDisabledLabel)
			return {};
		return t;
	}

	void SetCueBannerW(HWND hTarget, const wchar_t* hint)
	{
		if (!hTarget || !hint) return;
		wchar_t clsName[32] = {};
		if (GetClassNameW(hTarget, clsName, _countof(clsName)) > 0 && _wcsicmp(clsName, L"ComboBox") == 0)
		{
			COMBOBOXINFO cbi{};
			cbi.cbSize = sizeof(cbi);
			if (GetComboBoxInfo(hTarget, &cbi) && cbi.hwndItem && cbi.hwndItem != hTarget)
			{
				SendMessageW(cbi.hwndItem, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(hint));
			}
		}
		else
		{
			SendMessageW(hTarget, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(hint));
		}
	}

	void ApplyIniToControls(const IniData& d)
	{
		SendMessageW(g_hChkEnableAsio, BM_SETCHECK, d.enableAsio ? BST_CHECKED : BST_UNCHECKED, 0);
		SendMessageW(g_hChkWasapiOut, BM_SETCHECK, d.enableWasapiOutputs ? BST_CHECKED : BST_UNCHECKED, 0);
		SendMessageW(g_hChkWasapiIn, BM_SETCHECK, d.enableWasapiInputs ? BST_CHECKED : BST_UNCHECKED, 0);
		SendMessageW(g_hChkRate441, BM_SETCHECK, d.gameSampleRate44100 ? BST_CHECKED : BST_UNCHECKED, 0);

		int bufIdx = 0;
		std::string bm = ToLowerA(WideToAnsi(d.bufferSizeMode));
		if (bm == "host") bufIdx = 1;
		else if (bm == "custom") bufIdx = 2;
		SendMessageW(g_hCmbBufMode, CB_SETCURSEL, bufIdx, 0);
		SetWindowTextW(g_hEditCustomBuf, d.customBufferSize.c_str());

		int rsIdx = 0;
		std::string rm = ToLowerA(WideToAnsi(d.resamplingMode));
		if (rm == "disabled" || rm == "0" || rm == "false") rsIdx = 1;
		else if (rm == "always") rsIdx = 2;
		SendMessageW(g_hCmbResample, CB_SETCURSEL, rsIdx, 0);

		SendMessageW(g_hChkBridge64, BM_SETCHECK, d.enableBridge64 ? BST_CHECKED : BST_UNCHECKED, 0);
		SendMessageW(g_hChkForceBridge64, BM_SETCHECK, d.forceBridge64 ? BST_CHECKED : BST_UNCHECKED, 0);
		SetWindowTextW(g_hEditBridgePath, d.bridge64Path.c_str());

		SetWindowTextW(g_hCmbOutDriver, d.outDriver.empty() ? kOutDisabledLabel : d.outDriver.c_str());
		SetWindowTextW(g_hEditOutCh, d.outBaseChannel.c_str());
		SetWindowTextW(g_hEditOutVol, d.outMasterVol.c_str());

		SetWindowTextW(g_hCmbIn0Driver, d.in0Driver.empty() ? kInDisabledLabel : d.in0Driver.c_str());
		SetWindowTextW(g_hEditIn0Ch, d.in0Channel.c_str());

		SetWindowTextW(g_hCmbIn1Driver, d.in1Driver.empty() ? kInDisabledLabel : d.in1Driver.c_str());
		SetWindowTextW(g_hEditIn1Ch, d.in1Channel.c_str());
	}

	IniData ReadIniFromControls()
	{
		IniData d;
		d.enableAsio = (SendMessageW(g_hChkEnableAsio, BM_GETCHECK, 0, 0) == BST_CHECKED);
		d.enableWasapiOutputs = (SendMessageW(g_hChkWasapiOut, BM_GETCHECK, 0, 0) == BST_CHECKED);
		d.enableWasapiInputs = (SendMessageW(g_hChkWasapiIn, BM_GETCHECK, 0, 0) == BST_CHECKED);
		d.gameSampleRate44100 = (SendMessageW(g_hChkRate441, BM_GETCHECK, 0, 0) == BST_CHECKED);

		d.bufferSizeMode = TrimW(GetWindowTextWStr(g_hCmbBufMode));
		d.customBufferSize = TrimW(GetWindowTextWStr(g_hEditCustomBuf));
		d.resamplingMode = TrimW(GetWindowTextWStr(g_hCmbResample));

		d.enableBridge64 = (SendMessageW(g_hChkBridge64, BM_GETCHECK, 0, 0) == BST_CHECKED);
		d.forceBridge64 = (SendMessageW(g_hChkForceBridge64, BM_GETCHECK, 0, 0) == BST_CHECKED);
		d.bridge64Path = TrimW(GetWindowTextWStr(g_hEditBridgePath));

		d.outDriver = NormalizeDriverComboValue(GetWindowTextWStr(g_hCmbOutDriver));
		d.outBaseChannel = TrimW(GetWindowTextWStr(g_hEditOutCh));
		d.outMasterVol = TrimW(GetWindowTextWStr(g_hEditOutVol));

		d.in0Driver = NormalizeDriverComboValue(GetWindowTextWStr(g_hCmbIn0Driver));
		d.in0Channel = TrimW(GetWindowTextWStr(g_hEditIn0Ch));

		d.in1Driver = NormalizeDriverComboValue(GetWindowTextWStr(g_hCmbIn1Driver));
		d.in1Channel = TrimW(GetWindowTextWStr(g_hEditIn1Ch));
		return d;
	}

	void PopulateDriverCombos()
	{
		auto drivers = EnumerateAllAsioDriverNames();
		struct ComboSpec { HWND h; const wchar_t* disabledLabel; };
		ComboSpec combos[3] = {
			{ g_hCmbOutDriver, kOutDisabledLabel },
			{ g_hCmbIn0Driver, kInDisabledLabel },
			{ g_hCmbIn1Driver, kInDisabledLabel },
		};
		for (const auto& c : combos)
		{
			std::wstring cur = GetWindowTextWStr(c.h);
			SendMessageW(c.h, CB_RESETCONTENT, 0, 0);
			SendMessageW(c.h, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(c.disabledLabel));
			for (const auto& name : drivers)
			{
				SendMessageW(c.h, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
			}
			SetWindowTextW(c.h, cur.empty() ? c.disabledLabel : cur.c_str());
		}
	}

	void RefreshInstallStatus()
	{
		std::wstring gameDir = TrimW(GetWindowTextWStr(g_hEditGamePath));
		std::wostringstream ss;

		if (gameDir.empty() || !DirExistsW(gameDir))
		{
			SetWindowTextW(g_hLblGameStatus, L"Select a valid Rocksmith 2014 installation folder.");
		}
		else
		{
			std::wstring slashDir = EnsureTrailingSlash(gameDir);
			bool hasGameExe = FileExistsW(slashDir + L"Rocksmith2014.exe");
			SetWindowTextW(g_hLblGameStatus, hasGameExe
				? L"OK: Rocksmith2014.exe found in this folder."
				: L"Warning: Rocksmith2014.exe was not found in this folder (check path).");

			ss << L"Files in game folder:\r\n";
			ss << L"  avrt.dll           : " << (FileExistsW(slashDir + L"avrt.dll") ? L"Installed" : L"Not installed") << L"\r\n";
			ss << L"  RS_ASIO.dll        : " << (FileExistsW(slashDir + L"RS_ASIO.dll") ? L"Installed" : L"Not installed") << L"\r\n";
			ss << L"  bridge64.exe       : " << (FileExistsW(slashDir + L"bridge64.exe") ? L"Installed" : L"Not installed") << L"\r\n";
			ss << L"  RS_ASIO_Setup.exe  : " << (FileExistsW(slashDir + L"RS_ASIO_Setup.exe") ? L"Installed" : L"Not installed") << L"\r\n";
			ss << L"  RS_ASIO.ini        : " << (FileExistsW(slashDir + L"RS_ASIO.ini") ? L"Present" : L"Not found") << L"\r\n\r\n";
		}

		ss << L"Source files located by installer:\r\n";
		std::wstring srcAvrt = FindSourceFile(L"avrt.dll", false);
		std::wstring srcRsAsio = FindSourceFile(L"RS_ASIO.dll", false);
		std::wstring srcBridge = FindSourceFile(L"bridge64.exe", true);
		ss << L"  avrt.dll      : " << (srcAvrt.empty() ? L"NOT FOUND" : srcAvrt) << L"\r\n";
		ss << L"  RS_ASIO.dll   : " << (srcRsAsio.empty() ? L"NOT FOUND" : srcRsAsio) << L"\r\n";
		ss << L"  bridge64.exe  : " << (srcBridge.empty() ? L"NOT FOUND" : srcBridge) << L"\r\n";

		SetWindowTextW(g_hEditFilesStatus, ss.str().c_str());
	}

	void LoadIniFromSelectedGameDir(bool showFeedback)
	{
		std::wstring gameDir = TrimW(GetWindowTextWStr(g_hEditGamePath));
		if (gameDir.empty() || !DirExistsW(gameDir))
		{
			if (showFeedback)
				MessageBoxW(g_hMainWnd, L"Please select the game folder in the Installation tab first.", L"RS_ASIO Setup", MB_ICONWARNING);
			return;
		}
		std::wstring iniPath = EnsureTrailingSlash(gameDir) + L"RS_ASIO.ini";
		IniData data;
		if (LoadIniFile(iniPath, data))
		{
			ApplyIniToControls(data);
			if (showFeedback)
				MessageBoxW(g_hMainWnd, L"RS_ASIO.ini loaded successfully.", L"RS_ASIO Setup", MB_ICONINFORMATION);
		}
		else if (showFeedback)
		{
			MessageBoxW(g_hMainWnd, L"RS_ASIO.ini does not exist in this folder yet. Click Save to create one.", L"RS_ASIO Setup", MB_ICONINFORMATION);
		}
	}

	std::wstring BrowseForFolder(HWND hOwner)
	{
		std::wstring result;
		IFileOpenDialog* pDialog = nullptr;
		if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pDialog))))
		{
			DWORD opts = 0;
			pDialog->GetOptions(&opts);
			pDialog->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
			pDialog->SetTitle(L"Select Rocksmith 2014 Folder");

			if (SUCCEEDED(pDialog->Show(hOwner)))
			{
				IShellItem* pItem = nullptr;
				if (SUCCEEDED(pDialog->GetResult(&pItem)))
				{
					PWSTR pszPath = nullptr;
					if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszPath)))
					{
						result = pszPath;
						CoTaskMemFree(pszPath);
					}
					pItem->Release();
				}
			}
			pDialog->Release();
		}
		return result;
	}

	void DoInstallFiles()
	{
		std::wstring gameDir = TrimW(GetWindowTextWStr(g_hEditGamePath));
		if (gameDir.empty() || !DirExistsW(gameDir))
		{
			MessageBoxW(g_hMainWnd, L"Please select a valid target folder before installing.", L"RS_ASIO Setup", MB_ICONWARNING);
			return;
		}

		std::wstring srcAvrt = FindSourceFile(L"avrt.dll", false);
		std::wstring srcRsAsio = FindSourceFile(L"RS_ASIO.dll", false);
		std::wstring srcBridge = FindSourceFile(L"bridge64.exe", true);

		if (srcAvrt.empty() || srcRsAsio.empty() || srcBridge.empty())
		{
			MessageBoxW(g_hMainWnd,
				L"Could not locate all required source files (avrt.dll, RS_ASIO.dll, bridge64.exe).\n"
				L"Build RS_ASIO.sln or place those files next to RS_ASIO_Setup.exe.",
				L"RS_ASIO Setup", MB_ICONERROR);
			return;
		}

		std::wstring dstDir = EnsureTrailingSlash(gameDir);
		auto copyOne = [&](const std::wstring& src, const std::wstring& name) -> bool
		{
			if (!CopyFileW(src.c_str(), (dstDir + name).c_str(), FALSE))
			{
				std::wstring msg = L"Failed to copy " + name + L" (error " + std::to_wstring(GetLastError()) + L").\nMake sure Rocksmith 2014 is closed or run as Administrator.";
				MessageBoxW(g_hMainWnd, msg.c_str(), L"RS_ASIO Setup", MB_ICONERROR);
				return false;
			}
			return true;
		};

		if (!copyOne(srcAvrt, L"avrt.dll")) return;
		if (!copyOne(srcRsAsio, L"RS_ASIO.dll")) return;
		if (!copyOne(srcBridge, L"bridge64.exe")) return;

		// Also copy RS_ASIO_Setup.exe into the game folder for easy future edits (skip if already running from there)
		wchar_t selfPathBuf[MAX_PATH] = {};
		if (GetModuleFileNameW(nullptr, selfPathBuf, MAX_PATH) > 0)
		{
			std::wstring selfPath = selfPathBuf;
			std::wstring setupDst = dstDir + L"RS_ASIO_Setup.exe";
			if (_wcsicmp(selfPath.c_str(), setupDst.c_str()) != 0)
			{
				CopyFileW(selfPath.c_str(), setupDst.c_str(), FALSE);
			}
		}

		std::wstring iniDst = dstDir + L"RS_ASIO.ini";
		if (!FileExistsW(iniDst))
		{
			IniData d = ReadIniFromControls();
			SaveIniFile(iniDst, d);
		}

		RefreshInstallStatus();
		LoadIniFromSelectedGameDir(false);
		MessageBoxW(g_hMainWnd,
			L"Files installed successfully (including RS_ASIO_Setup.exe in the game folder)!\n\nYou can now configure your driver and buffer size in the '2. RS_ASIO.ini' tab.",
			L"RS_ASIO Setup", MB_ICONINFORMATION);
	}

	void DoUninstallFiles()
	{
		std::wstring gameDir = TrimW(GetWindowTextWStr(g_hEditGamePath));
		if (gameDir.empty() || !DirExistsW(gameDir))
			return;

		if (MessageBoxW(g_hMainWnd,
			L"Remove avrt.dll, RS_ASIO.dll, and bridge64.exe from the game folder?\n(Your RS_ASIO.ini will be kept.)",
			L"Confirm Uninstall", MB_YESNO | MB_ICONQUESTION) != IDYES)
		{
			return;
		}

		std::wstring dstDir = EnsureTrailingSlash(gameDir);
		DeleteFileW((dstDir + L"avrt.dll").c_str());
		DeleteFileW((dstDir + L"RS_ASIO.dll").c_str());
		DeleteFileW((dstDir + L"bridge64.exe").c_str());
		RefreshInstallStatus();
		MessageBoxW(g_hMainWnd, L"Files removed.", L"RS_ASIO Setup", MB_ICONINFORMATION);
	}

	void DoProbeSelectedDriver()
	{
		std::wstring bridgeExe = FindSourceFile(L"bridge64.exe", true);
		if (bridgeExe.empty())
		{
			std::wstring gameDir = TrimW(GetWindowTextWStr(g_hEditGamePath));
			if (!gameDir.empty())
			{
				std::wstring candidate = EnsureTrailingSlash(gameDir) + L"bridge64.exe";
				if (FileExistsW(candidate)) bridgeExe = candidate;
			}
		}
		if (bridgeExe.empty())
		{
			MessageBoxW(g_hMainWnd, L"bridge64.exe not found.", L"Test 64-bit Driver", MB_ICONERROR);
			return;
		}

		std::wstring drv = NormalizeDriverComboValue(GetWindowTextWStr(g_hCmbOutDriver));
		if (drv.empty())
			drv = NormalizeDriverComboValue(GetWindowTextWStr(g_hCmbIn0Driver));
		std::wstring cmd = drv.empty()
			? (L"\"" + bridgeExe + L"\" --list")
			: (L"\"" + bridgeExe + L"\" --probe \"" + drv + L"\"");

		SECURITY_ATTRIBUTES sa{};
		sa.nLength = sizeof(sa);
		sa.bInheritHandle = TRUE;
		HANDLE hRead = nullptr, hWrite = nullptr;
		if (!CreatePipe(&hRead, &hWrite, &sa, 0))
			return;
		SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

		STARTUPINFOW si{};
		si.cb = sizeof(si);
		si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
		si.wShowWindow = SW_HIDE;
		si.hStdOutput = hWrite;
		si.hStdError = hWrite;

		PROCESS_INFORMATION pi{};
		std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
		cmdBuf.push_back(L'\0');

		std::string output;
		if (CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
		{
			CloseHandle(hWrite);
			hWrite = nullptr;

			char buf[512];
			DWORD read = 0;
			while (ReadFile(hRead, buf, sizeof(buf) - 1, &read, nullptr) && read > 0)
			{
				buf[read] = '\0';
				output += buf;
			}
			WaitForSingleObject(pi.hProcess, 3000);
			CloseHandle(pi.hProcess);
			CloseHandle(pi.hThread);
		}
		if (hWrite) CloseHandle(hWrite);
		CloseHandle(hRead);

		std::wstring wOut = AnsiToWide(output);
		if (wOut.empty()) wOut = L"(No output received from bridge64.exe)";
		MessageBoxW(g_hMainWnd, wOut.c_str(), L"Driver Probe Result (bridge64.exe)", MB_ICONINFORMATION);
	}

	void SetFontRecursive(HWND hWnd, HFONT hFont)
	{
		SendMessageW(hWnd, WM_SETFONT, reinterpret_cast<WPARAM>(hFont), TRUE);
		EnumChildWindows(hWnd, [](HWND hChild, LPARAM lParam) -> BOOL
		{
			SendMessageW(hChild, WM_SETFONT, static_cast<WPARAM>(lParam), TRUE);
			return TRUE;
		}, reinterpret_cast<LPARAM>(hFont));
	}

	HWND CreateTooltipControl(HWND hParent)
	{
		HWND hTip = CreateWindowExW(
			WS_EX_TOPMOST,
			TOOLTIPS_CLASSW,
			nullptr,
			WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
			CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
			hParent, nullptr, nullptr, nullptr);
		if (hTip)
		{
			SendMessageW(hTip, TTM_SETMAXTIPWIDTH, 0, 360);
			SendMessageW(hTip, TTM_SETDELAYTIME, TTDT_INITIAL, 300);
			SendMessageW(hTip, TTM_SETDELAYTIME, TTDT_AUTOPOP, 12000);
		}
		return hTip;
	}

	void AddTooltipToControl(HWND hTip, HWND hTarget, const wchar_t* text)
	{
		if (!hTip || !hTarget || !text)
			return;

		auto attach = [&](HWND h)
		{
			TOOLINFOW ti{};
			ti.cbSize = sizeof(ti);
			ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
			ti.hwnd = GetParent(h);
			ti.uId = reinterpret_cast<UINT_PTR>(h);
			ti.lpszText = const_cast<LPWSTR>(text);
			SendMessageW(hTip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
		};

		attach(hTarget);

		// For editable ComboBoxes, also attach to the inner Edit control so hovering over the text box shows the tooltip
		wchar_t clsName[32] = {};
		if (GetClassNameW(hTarget, clsName, _countof(clsName)) > 0 && _wcsicmp(clsName, L"ComboBox") == 0)
		{
			COMBOBOXINFO cbi{};
			cbi.cbSize = sizeof(cbi);
			if (GetComboBoxInfo(hTarget, &cbi) && cbi.hwndItem && cbi.hwndItem != hTarget)
			{
				attach(cbi.hwndItem);
			}
		}
	}

	void CreateInstallPageControls(HWND hParent)
	{
		CreateWindowW(L"STATIC", L"Rocksmith 2014 folder (containing Rocksmith2014.exe):",
			WS_CHILD | WS_VISIBLE, 14, 14, 460, 20, hParent, nullptr, nullptr, nullptr);

		g_hEditGamePath = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
			WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 14, 38, 390, 26, hParent, reinterpret_cast<HMENU>(IDC_EDIT_GAMEPATH), nullptr, nullptr);

		g_hBtnBrowse = CreateWindowW(L"BUTTON", L"Browse...",
			WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 412, 37, 92, 28, hParent, reinterpret_cast<HMENU>(IDC_BTN_BROWSE), nullptr, nullptr);

		g_hBtnAutoDetect = CreateWindowW(L"BUTTON", L"Auto-detect",
			WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 510, 37, 96, 28, hParent, reinterpret_cast<HMENU>(IDC_BTN_AUTODETECT), nullptr, nullptr);

		g_hLblGameStatus = CreateWindowW(L"STATIC", L"",
			WS_CHILD | WS_VISIBLE, 14, 72, 590, 20, hParent, reinterpret_cast<HMENU>(IDC_LBL_GAMESTATUS), nullptr, nullptr);

		g_hEditFilesStatus = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
			WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | WS_VSCROLL,
			14, 100, 592, 195, hParent, reinterpret_cast<HMENU>(IDC_EDIT_FILESSTATUS), nullptr, nullptr);

		g_hBtnInstall = CreateWindowW(L"BUTTON", L"Install / Update Files",
			WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 14, 310, 200, 34, hParent, reinterpret_cast<HMENU>(IDC_BTN_INSTALL), nullptr, nullptr);

		g_hBtnUninstall = CreateWindowW(L"BUTTON", L"Uninstall Files",
			WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 224, 310, 135, 34, hParent, reinterpret_cast<HMENU>(IDC_BTN_UNINSTALL), nullptr, nullptr);

		g_hBtnOpenFolder = CreateWindowW(L"BUTTON", L"Open Folder",
			WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 369, 310, 110, 34, hParent, reinterpret_cast<HMENU>(IDC_BTN_OPENFOLDER), nullptr, nullptr);

		g_hBtnOpenLog = CreateWindowW(L"BUTTON", L"View Log",
			WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 489, 310, 117, 34, hParent, reinterpret_cast<HMENU>(IDC_BTN_OPENLOG), nullptr, nullptr);

		g_hBtnProbe = CreateWindowW(L"BUTTON", L"Test 64-bit Driver (bridge64 --probe)",
			WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 14, 354, 270, 30, hParent, reinterpret_cast<HMENU>(IDC_BTN_PROBE), nullptr, nullptr);

		g_hTooltipInstall = CreateTooltipControl(hParent);
		SetCueBannerW(g_hEditGamePath, L"e.g. C:\\Program Files (x86)\\Steam\\steamapps\\common\\Rocksmith2014");
		AddTooltipToControl(g_hTooltipInstall, g_hEditGamePath, L"Path to your Rocksmith 2014 installation directory (the folder containing Rocksmith2014.exe).");
		AddTooltipToControl(g_hTooltipInstall, g_hBtnBrowse, L"Manually choose your Rocksmith 2014 folder.");
		AddTooltipToControl(g_hTooltipInstall, g_hBtnAutoDetect, L"Scan common Steam and Games directories for Rocksmith2014.exe.");
		AddTooltipToControl(g_hTooltipInstall, g_hBtnInstall, L"Copies avrt.dll, RS_ASIO.dll, bridge64.exe, and RS_ASIO_Setup.exe into the game folder. Creates RS_ASIO.ini if missing (never overwrites an existing one).");
		AddTooltipToControl(g_hTooltipInstall, g_hBtnUninstall, L"Removes avrt.dll, RS_ASIO.dll, and bridge64.exe from the game folder while keeping your RS_ASIO.ini.");
		AddTooltipToControl(g_hTooltipInstall, g_hBtnOpenFolder, L"Open the selected Rocksmith 2014 folder in Windows Explorer.");
		AddTooltipToControl(g_hTooltipInstall, g_hBtnOpenLog, L"Open RS_ASIO-log.txt to check driver initialization and bridge64 status.");
		AddTooltipToControl(g_hTooltipInstall, g_hBtnProbe, L"Runs bridge64.exe to query the selected 64-bit ASIO driver's sample rate, buffer sizes, and channels.");
	}

	void CreateConfigPageControls(HWND hParent)
	{
		// Section: General
		CreateWindowW(L"BUTTON", L"General ([Config])", WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
			12, 8, 596, 56, hParent, nullptr, nullptr, nullptr);

		g_hChkEnableAsio = CreateWindowW(L"BUTTON", L"EnableAsio", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
			24, 30, 105, 22, hParent, reinterpret_cast<HMENU>(IDC_CHK_ENABLEASIO), nullptr, nullptr);
		g_hChkWasapiOut = CreateWindowW(L"BUTTON", L"WASAPI Output", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
			138, 30, 125, 22, hParent, reinterpret_cast<HMENU>(IDC_CHK_WASAPIOUT), nullptr, nullptr);
		g_hChkWasapiIn = CreateWindowW(L"BUTTON", L"WASAPI Input", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
			272, 30, 120, 22, hParent, reinterpret_cast<HMENU>(IDC_CHK_WASAPIIN), nullptr, nullptr);
		g_hChkRate441 = CreateWindowW(L"BUTTON", L"GameSampleRate 44.1 kHz", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
			400, 30, 195, 22, hParent, reinterpret_cast<HMENU>(IDC_CHK_RATE441), nullptr, nullptr);

		// Section: ASIO & Bridge64
		CreateWindowW(L"BUTTON", L"ASIO && 64-bit Bridge ([Asio])", WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
			12, 72, 596, 116, hParent, nullptr, nullptr, nullptr);

		CreateWindowW(L"STATIC", L"BufferSizeMode:", WS_CHILD | WS_VISIBLE, 24, 96, 105, 20, hParent, nullptr, nullptr, nullptr);
		g_hCmbBufMode = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
			130, 93, 95, 120, hParent, reinterpret_cast<HMENU>(IDC_CMB_BUFMODE), nullptr, nullptr);
		SendMessageW(g_hCmbBufMode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"driver"));
		SendMessageW(g_hCmbBufMode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"host"));
		SendMessageW(g_hCmbBufMode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"custom"));

		CreateWindowW(L"STATIC", L"CustomBuffer:", WS_CHILD | WS_VISIBLE, 240, 96, 92, 20, hParent, nullptr, nullptr, nullptr);
		g_hEditCustomBuf = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"144", WS_CHILD | WS_VISIBLE | ES_NUMBER,
			334, 93, 60, 24, hParent, reinterpret_cast<HMENU>(IDC_EDIT_CUSTOMBUF), nullptr, nullptr);

		CreateWindowW(L"STATIC", L"Resampling:", WS_CHILD | WS_VISIBLE, 408, 96, 80, 20, hParent, nullptr, nullptr, nullptr);
		g_hCmbResample = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
			492, 93, 102, 120, hParent, reinterpret_cast<HMENU>(IDC_CMB_RESAMPLE), nullptr, nullptr);
		SendMessageW(g_hCmbResample, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Auto"));
		SendMessageW(g_hCmbResample, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Disabled"));
		SendMessageW(g_hCmbResample, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Always"));

		g_hChkBridge64 = CreateWindowW(L"BUTTON", L"EnableBridge64 (auto fallback to 64-bit driver)",
			WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 24, 126, 330, 22, hParent, reinterpret_cast<HMENU>(IDC_CHK_BRIDGE64), nullptr, nullptr);
		g_hChkForceBridge64 = CreateWindowW(L"BUTTON", L"ForceBridge64 (force x64)",
			WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 370, 126, 220, 22, hParent, reinterpret_cast<HMENU>(IDC_CHK_FORCEBRIDGE64), nullptr, nullptr);

		CreateWindowW(L"STATIC", L"Bridge64Path (optional):", WS_CHILD | WS_VISIBLE, 24, 156, 150, 20, hParent, nullptr, nullptr, nullptr);
		g_hEditBridgePath = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
			178, 153, 416, 24, hParent, reinterpret_cast<HMENU>(IDC_EDIT_BRIDGEPATH), nullptr, nullptr);

		// Section: Drivers & Channels
		CreateWindowW(L"BUTTON", L"Drivers && Channels ([Asio.Output] / [Asio.Input.*])", WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
			12, 196, 596, 134, hParent, nullptr, nullptr, nullptr);

		CreateWindowW(L"STATIC", L"Output Driver:", WS_CHILD | WS_VISIBLE, 24, 222, 100, 20, hParent, nullptr, nullptr, nullptr);
		g_hCmbOutDriver = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWN | CBS_AUTOHSCROLL | WS_VSCROLL,
			128, 219, 250, 160, hParent, reinterpret_cast<HMENU>(IDC_CMB_OUTDRIVER), nullptr, nullptr);
		CreateWindowW(L"STATIC", L"BaseCh:", WS_CHILD | WS_VISIBLE, 388, 222, 52, 20, hParent, nullptr, nullptr, nullptr);
		g_hEditOutCh = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"0", WS_CHILD | WS_VISIBLE | ES_NUMBER,
			442, 219, 42, 24, hParent, reinterpret_cast<HMENU>(IDC_EDIT_OUTCH), nullptr, nullptr);
		CreateWindowW(L"STATIC", L"Vol%:", WS_CHILD | WS_VISIBLE, 494, 222, 38, 20, hParent, nullptr, nullptr, nullptr);
		g_hEditOutVol = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"100", WS_CHILD | WS_VISIBLE | ES_NUMBER,
			536, 219, 58, 24, hParent, reinterpret_cast<HMENU>(IDC_EDIT_OUTVOL), nullptr, nullptr);

		CreateWindowW(L"STATIC", L"Input 0 (Guitar):", WS_CHILD | WS_VISIBLE, 24, 256, 100, 20, hParent, nullptr, nullptr, nullptr);
		g_hCmbIn0Driver = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWN | CBS_AUTOHSCROLL | WS_VSCROLL,
			128, 253, 250, 160, hParent, reinterpret_cast<HMENU>(IDC_CMB_IN0DRIVER), nullptr, nullptr);
		CreateWindowW(L"STATIC", L"Channel:", WS_CHILD | WS_VISIBLE, 388, 256, 56, 20, hParent, nullptr, nullptr, nullptr);
		g_hEditIn0Ch = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"0", WS_CHILD | WS_VISIBLE | ES_NUMBER,
			446, 253, 42, 24, hParent, reinterpret_cast<HMENU>(IDC_EDIT_IN0CH), nullptr, nullptr);
		CreateWindowW(L"STATIC", L"(0=In1, 1=In2)", WS_CHILD | WS_VISIBLE, 496, 256, 100, 20, hParent, nullptr, nullptr, nullptr);

		CreateWindowW(L"STATIC", L"Input 1 (Opt):", WS_CHILD | WS_VISIBLE, 24, 290, 100, 20, hParent, nullptr, nullptr, nullptr);
		g_hCmbIn1Driver = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWN | CBS_AUTOHSCROLL | WS_VSCROLL,
			128, 287, 250, 160, hParent, reinterpret_cast<HMENU>(IDC_CMB_IN1DRIVER), nullptr, nullptr);
		CreateWindowW(L"STATIC", L"Channel:", WS_CHILD | WS_VISIBLE, 388, 290, 56, 20, hParent, nullptr, nullptr, nullptr);
		g_hEditIn1Ch = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"1", WS_CHILD | WS_VISIBLE | ES_NUMBER,
			446, 287, 42, 24, hParent, reinterpret_cast<HMENU>(IDC_EDIT_IN1CH), nullptr, nullptr);

		// Bottom buttons
		g_hBtnSaveIni = CreateWindowW(L"BUTTON", L"Save RS_ASIO.ini",
			WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 12, 342, 180, 34, hParent, reinterpret_cast<HMENU>(IDC_BTN_SAVEINI), nullptr, nullptr);
		g_hBtnLoadIni = CreateWindowW(L"BUTTON", L"Reload from Game",
			WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 202, 342, 160, 34, hParent, reinterpret_cast<HMENU>(IDC_BTN_LOADINI), nullptr, nullptr);
		g_hBtnRefreshDrv = CreateWindowW(L"BUTTON", L"Refresh ASIO Drivers",
			WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 372, 342, 165, 34, hParent, reinterpret_cast<HMENU>(IDC_BTN_REFRESHDRV), nullptr, nullptr);

		// Hover tooltips & placeholder hints for all configuration options
		SetCueBannerW(g_hEditCustomBuf, L"144");
		SetCueBannerW(g_hEditBridgePath, L"Default: bridge64.exe in game folder");
		SetCueBannerW(g_hCmbOutDriver, L"Select ASIO driver or (Disabled - use WASAPI)");
		SetCueBannerW(g_hCmbIn0Driver, L"Select ASIO driver for Player 1 guitar");
		SetCueBannerW(g_hCmbIn1Driver, L"Optional - Player 2 ASIO driver");
		SetCueBannerW(g_hEditIn1Ch, L"Opt");
		g_hTooltipConfig = CreateTooltipControl(hParent);
		AddTooltipToControl(g_hTooltipConfig, g_hChkEnableAsio, L"Enables ASIO audio devices in Rocksmith 2014 via RS_ASIO. Keep checked to use your ASIO interface.");
		AddTooltipToControl(g_hTooltipConfig, g_hChkWasapiOut, L"Exposes standard Windows WASAPI output devices alongside ASIO. Usually unchecked (0) when routing output through your ASIO interface.");
		AddTooltipToControl(g_hTooltipConfig, g_hChkWasapiIn, L"Exposes standard Windows WASAPI input devices (such as Real Tone Cable or USB mics). Usually unchecked (0) when using ASIO.");
		AddTooltipToControl(g_hTooltipConfig, g_hChkRate441, L"Runs Rocksmith 2014 natively at 44.1 kHz instead of 48 kHz. Only enable if your interface cannot run at 48 kHz.");
		AddTooltipToControl(g_hTooltipConfig, g_hCmbBufMode, L"Controls how ASIO buffer size is selected:\r\n- driver: uses the buffer size set in your interface's control panel\r\n- host: matches the size requested by the game\r\n- custom: forces the exact CustomBuffer size");
		AddTooltipToControl(g_hTooltipConfig, g_hEditCustomBuf, L"Custom ASIO buffer size in samples (e.g. 64, 96, 128, 192). Lower values reduce latency but require more CPU stability. Used when BufferSizeMode=custom.");
		AddTooltipToControl(g_hTooltipConfig, g_hCmbResample, L"Sample rate mismatch handling:\r\n- Auto: tries switching the driver to the game's rate first, falls back to resampling\r\n- Disabled: never resamples\r\n- Always: keeps current driver rate and always resamples on the fly");
		AddTooltipToControl(g_hTooltipConfig, g_hChkBridge64, L"When enabled, RS_ASIO automatically launches bridge64.exe to talk to 64-bit ASIO drivers if no 32-bit driver is installed or if loading the 32-bit driver fails.");
		AddTooltipToControl(g_hTooltipConfig, g_hChkForceBridge64, L"Forces RS_ASIO to use the 64-bit ASIO driver via bridge64.exe even if a 32-bit driver is also installed on your system.");
		AddTooltipToControl(g_hTooltipConfig, g_hEditBridgePath, L"Optional custom path to bridge64.exe. Leave blank to automatically use bridge64.exe in the Rocksmith 2014 folder.");
		AddTooltipToControl(g_hTooltipConfig, g_hCmbOutDriver, L"ASIO driver name used for game audio output (backing tracks + guitar tone). Leave empty to disable ASIO output.");
		AddTooltipToControl(g_hTooltipConfig, g_hEditOutCh, L"Starting 0-based stereo output channel index (0 = Outputs 1 & 2, 2 = Outputs 3 & 4).");
		AddTooltipToControl(g_hTooltipConfig, g_hEditOutVol, L"Software master output volume percentage (0 to 1000, default 100).");
		AddTooltipToControl(g_hTooltipConfig, g_hCmbIn0Driver, L"ASIO driver name used for primary guitar/bass input (Player 1). Usually the same driver as Output.");
		AddTooltipToControl(g_hTooltipConfig, g_hEditIn0Ch, L"0-based input channel index for Player 1 guitar/bass (0 = Input 1, 1 = Input 2). Note: on Focusrite Scarlett Solo, the 1/4\" instrument jack is usually Channel 1 (Input 2).");
		AddTooltipToControl(g_hTooltipConfig, g_hCmbIn1Driver, L"Optional ASIO driver name for secondary input (Player 2 / Multiplayer). Leave blank if unused.");
		AddTooltipToControl(g_hTooltipConfig, g_hEditIn1Ch, L"0-based input channel index for Player 2 guitar/bass (0 = Input 1, 1 = Input 2).");
		AddTooltipToControl(g_hTooltipConfig, g_hBtnSaveIni, L"Write these settings to RS_ASIO.ini inside the selected Rocksmith 2014 folder.");
		AddTooltipToControl(g_hTooltipConfig, g_hBtnLoadIni, L"Reload settings from the existing RS_ASIO.ini in the selected game folder.");
		AddTooltipToControl(g_hTooltipConfig, g_hBtnRefreshDrv, L"Re-scan Windows Registry (both 32-bit and 64-bit) for installed ASIO drivers.");
	}

	void CreateRsAudioPageControls(HWND hParent)
	{
		CreateWindowW(L"BUTTON", L"Rocksmith.ini - [Audio] Engine Settings", WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
			12, 8, 596, 224, hParent, nullptr, nullptr, nullptr);

		g_hRsChkExclusive = CreateWindowW(L"BUTTON", L"ExclusiveMode (recommended: ON)",
			WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 24, 34, 260, 22, hParent, reinterpret_cast<HMENU>(IDC_RS_CHK_EXCLUSIVE), nullptr, nullptr);
		g_hRsChkUltraLow = CreateWindowW(L"BUTTON", L"Win32UltraLowLatencyMode (required: ON)",
			WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 296, 34, 296, 22, hParent, reinterpret_cast<HMENU>(IDC_RS_CHK_ULTRALOW), nullptr, nullptr);

		g_hRsChkMic = CreateWindowW(L"BUTTON", L"EnableMicrophone",
			WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 24, 66, 170, 22, hParent, reinterpret_cast<HMENU>(IDC_RS_CHK_MIC), nullptr, nullptr);
		g_hRsChkRtc = CreateWindowW(L"BUTTON", L"RealToneCableOnly",
			WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 210, 66, 170, 22, hParent, reinterpret_cast<HMENU>(IDC_RS_CHK_RTC), nullptr, nullptr);
		g_hRsChkDumpLog = CreateWindowW(L"BUTTON", L"DumpAudioLog",
			WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 396, 66, 160, 22, hParent, reinterpret_cast<HMENU>(IDC_RS_CHK_DUMPLOG), nullptr, nullptr);

		g_hRsChkWdm = CreateWindowW(L"BUTTON", L"ForceWDM (recommended: OFF)",
			WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 24, 98, 250, 22, hParent, reinterpret_cast<HMENU>(IDC_RS_CHK_WDM), nullptr, nullptr);
		g_hRsChkDSink = CreateWindowW(L"BUTTON", L"ForceDirectXSink (recommended: OFF)",
			WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 296, 98, 280, 22, hParent, reinterpret_cast<HMENU>(IDC_RS_CHK_DSINK), nullptr, nullptr);

		CreateWindowW(L"STATIC", L"LatencyBuffer (1-16, rec. 4):", WS_CHILD | WS_VISIBLE,
			24, 138, 175, 20, hParent, nullptr, nullptr, nullptr);
		g_hRsEditLatBuf = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"4", WS_CHILD | WS_VISIBLE | ES_NUMBER,
			205, 135, 60, 24, hParent, reinterpret_cast<HMENU>(IDC_RS_EDIT_LATBUF), nullptr, nullptr);

		CreateWindowW(L"STATIC", L"MaxOutputBufferSize (rec. 0):", WS_CHILD | WS_VISIBLE,
			296, 138, 185, 20, hParent, nullptr, nullptr, nullptr);
		g_hRsEditMaxOutBuf = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"0", WS_CHILD | WS_VISIBLE | ES_NUMBER,
			486, 135, 70, 24, hParent, reinterpret_cast<HMENU>(IDC_RS_EDIT_MAXOUTBUF), nullptr, nullptr);

		CreateWindowW(L"STATIC",
			L"Tip: Only the [Audio] section of Rocksmith.ini is modified; all video/graphics and other settings are preserved.",
			WS_CHILD | WS_VISIBLE, 24, 176, 568, 40, hParent, nullptr, nullptr, nullptr);

		g_hRsBtnPreset = CreateWindowW(L"BUTTON", L"Apply Recommended ASIO Preset",
			WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 12, 246, 235, 34, hParent, reinterpret_cast<HMENU>(IDC_RS_BTN_PRESET), nullptr, nullptr);

		g_hRsBtnSave = CreateWindowW(L"BUTTON", L"Save Rocksmith.ini",
			WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 12, 294, 180, 34, hParent, reinterpret_cast<HMENU>(IDC_RS_BTN_SAVE), nullptr, nullptr);
		g_hRsBtnLoad = CreateWindowW(L"BUTTON", L"Reload from Game",
			WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 202, 294, 160, 34, hParent, reinterpret_cast<HMENU>(IDC_RS_BTN_LOAD), nullptr, nullptr);

		g_hTooltipRsAudio = CreateTooltipControl(hParent);
		AddTooltipToControl(g_hTooltipRsAudio, g_hRsChkExclusive, L"Enables WASAPI/ASIO exclusive audio mode in Rocksmith 2014. Required (ON) for RS_ASIO.");
		AddTooltipToControl(g_hTooltipRsAudio, g_hRsChkUltraLow, L"Enables event-driven audio callbacks in Rocksmith 2014. REQUIRED (ON / 1) for RS_ASIO to initialize.");
		AddTooltipToControl(g_hTooltipRsAudio, g_hRsChkMic, L"Enables microphone input mode in Rocksmith. Leave OFF unless you configured [Asio.Input.Mic] in RS_ASIO.ini.");
		AddTooltipToControl(g_hTooltipRsAudio, g_hRsChkRtc, L"Restricts input to the official Ubisoft Real Tone Cable only. Keep OFF (0) when using an ASIO audio interface.");
		AddTooltipToControl(g_hTooltipRsAudio, g_hRsChkWdm, L"Forces legacy WDM audio backend instead of WASAPI/ASIO. Must be OFF (0) for RS_ASIO to work.");
		AddTooltipToControl(g_hTooltipRsAudio, g_hRsChkDSink, L"Forces legacy DirectSound output. Must be OFF (0) for RS_ASIO to work.");
		AddTooltipToControl(g_hTooltipRsAudio, g_hRsChkDumpLog, L"Makes Rocksmith write verbose internal audio logs. Usually OFF (0) unless troubleshooting.");
		AddTooltipToControl(g_hTooltipRsAudio, g_hRsEditLatBuf, L"Number of internal engine audio buffers (default 4). Lower values (e.g. 2) slightly reduce latency but can cause crackling/xruns if too low.");
		AddTooltipToControl(g_hTooltipRsAudio, g_hRsEditMaxOutBuf, L"Caps Rocksmith's output buffer size in frames. Keep 0 (automatic) so RS_ASIO controls the buffer size cleanly.");
		AddTooltipToControl(g_hTooltipRsAudio, g_hRsBtnPreset, L"Sets ExclusiveMode=1, Win32UltraLowLatencyMode=1, EnableMicrophone=0, LatencyBuffer=4, RealToneCableOnly=0, ForceWDM=0, ForceDirectXSink=0, MaxOutputBufferSize=0.");
		AddTooltipToControl(g_hTooltipRsAudio, g_hRsBtnSave, L"Saves the [Audio] section into Rocksmith.ini inside the selected game folder without altering graphics/other sections.");
		AddTooltipToControl(g_hTooltipRsAudio, g_hRsBtnLoad, L"Reloads [Audio] settings from Rocksmith.ini in the selected game folder.");
	}

	LRESULT CALLBACK PageWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		switch (msg)
		{
			case WM_COMMAND:
				return SendMessageW(g_hMainWnd, WM_COMMAND, wParam, lParam);
			case WM_CTLCOLORSTATIC:
			case WM_CTLCOLORBTN:
			{
				HDC hdc = reinterpret_cast<HDC>(wParam);
				SetBkMode(hdc, TRANSPARENT);
				return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
			}
		}
		return DefWindowProcW(hWnd, msg, wParam, lParam);
	}

	LRESULT CALLBACK MainWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		switch (msg)
		{
			case WM_CREATE:
			{
				g_hMainWnd = hWnd;

				NONCLIENTMETRICSW ncm{};
				ncm.cbSize = sizeof(ncm);
				SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
				g_hFont = CreateFontIndirectW(&ncm.lfMessageFont);

				g_hTab = CreateWindowExW(0, WC_TABCONTROLW, L"",
					WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
					10, 10, 624, 428, hWnd, reinterpret_cast<HMENU>(IDC_TAB), nullptr, nullptr);
				SendMessageW(g_hTab, WM_SETFONT, reinterpret_cast<WPARAM>(g_hFont), TRUE);

				TCITEMW tie{};
				tie.mask = TCIF_TEXT;
				tie.pszText = const_cast<LPWSTR>(L"1. Installation");
				TabCtrl_InsertItem(g_hTab, 0, &tie);
				tie.pszText = const_cast<LPWSTR>(L"2. RS_ASIO.ini");
				TabCtrl_InsertItem(g_hTab, 1, &tie);
				tie.pszText = const_cast<LPWSTR>(L"3. Rocksmith.ini (Audio)");
				TabCtrl_InsertItem(g_hTab, 2, &tie);

				RECT rcTab{};
				GetClientRect(g_hTab, &rcTab);
				TabCtrl_AdjustRect(g_hTab, FALSE, &rcTab);

				g_hPageInstall = CreateWindowExW(0, L"RSAsioSetupPage", L"",
					WS_CHILD | WS_VISIBLE,
					10 + rcTab.left, 10 + rcTab.top, rcTab.right - rcTab.left, rcTab.bottom - rcTab.top,
					hWnd, nullptr, nullptr, nullptr);
				g_hPageConfig = CreateWindowExW(0, L"RSAsioSetupPage", L"",
					WS_CHILD,
					10 + rcTab.left, 10 + rcTab.top, rcTab.right - rcTab.left, rcTab.bottom - rcTab.top,
					hWnd, nullptr, nullptr, nullptr);
				g_hPageRsAudio = CreateWindowExW(0, L"RSAsioSetupPage", L"",
					WS_CHILD,
					10 + rcTab.left, 10 + rcTab.top, rcTab.right - rcTab.left, rcTab.bottom - rcTab.top,
					hWnd, nullptr, nullptr, nullptr);

				CreateInstallPageControls(g_hPageInstall);
				CreateConfigPageControls(g_hPageConfig);
				CreateRsAudioPageControls(g_hPageRsAudio);
				SetFontRecursive(g_hPageInstall, g_hFont);
				SetFontRecursive(g_hPageConfig, g_hFont);
				SetFontRecursive(g_hPageRsAudio, g_hFont);

				PopulateDriverCombos();

				// Defaults + auto-detect
				IniData defaults;
				auto drivers = EnumerateAllAsioDriverNames();
				if (!drivers.empty())
				{
					// Prefer Focusrite USB ASIO if present
					std::wstring preferred = drivers[0];
					for (const auto& d : drivers)
					{
						if (d.find(L"Focusrite USB") != std::wstring::npos)
						{
							preferred = d;
							break;
						}
					}
					defaults.outDriver = preferred;
					defaults.in0Driver = preferred;
				}
				ApplyIniToControls(defaults);
				ApplyRsAudioToControls(RocksmithAudioIni{});

				std::wstring detected = AutoDetectRocksmithFolder();
				if (!detected.empty())
				{
					SetWindowTextW(g_hEditGamePath, detected.c_str());
					LoadIniFromSelectedGameDir(false);
					LoadRsAudioFromSelectedGameDir(false);
				}
				RefreshInstallStatus();
				return 0;
			}

			case WM_NOTIFY:
			{
				LPNMHDR nm = reinterpret_cast<LPNMHDR>(lParam);
				if (nm && nm->idFrom == IDC_TAB && nm->code == TCN_SELCHANGE)
				{
					int sel = TabCtrl_GetCurSel(g_hTab);
					ShowWindow(g_hPageInstall, sel == 0 ? SW_SHOW : SW_HIDE);
					ShowWindow(g_hPageConfig, sel == 1 ? SW_SHOW : SW_HIDE);
					ShowWindow(g_hPageRsAudio, sel == 2 ? SW_SHOW : SW_HIDE);
				}
				return 0;
			}

			case WM_COMMAND:
			{
				const int id = LOWORD(wParam);
				const int code = HIWORD(wParam);

				if (id == IDC_EDIT_GAMEPATH && code == EN_CHANGE)
				{
					RefreshInstallStatus();
					return 0;
				}

				switch (id)
				{
					case IDC_BTN_BROWSE:
					{
						std::wstring folder = BrowseForFolder(hWnd);
						if (!folder.empty())
						{
							SetWindowTextW(g_hEditGamePath, folder.c_str());
							RefreshInstallStatus();
							LoadIniFromSelectedGameDir(false);
							LoadRsAudioFromSelectedGameDir(false);
						}
						break;
					}
					case IDC_BTN_AUTODETECT:
					{
						std::wstring folder = AutoDetectRocksmithFolder();
						if (!folder.empty())
						{
							SetWindowTextW(g_hEditGamePath, folder.c_str());
							RefreshInstallStatus();
							LoadIniFromSelectedGameDir(false);
							LoadRsAudioFromSelectedGameDir(false);
						}
						else
						{
							MessageBoxW(hWnd, L"Rocksmith 2014 was not found in default paths.\nClick 'Browse...' to select the game folder manually.", L"RS_ASIO Setup", MB_ICONINFORMATION);
						}
						break;
					}
					case IDC_BTN_INSTALL:
						DoInstallFiles();
						break;
					case IDC_BTN_UNINSTALL:
						DoUninstallFiles();
						break;
					case IDC_BTN_OPENFOLDER:
					{
						std::wstring dir = TrimW(GetWindowTextWStr(g_hEditGamePath));
						if (DirExistsW(dir))
							ShellExecuteW(hWnd, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
						break;
					}
					case IDC_BTN_OPENLOG:
					{
						std::wstring dir = TrimW(GetWindowTextWStr(g_hEditGamePath));
						std::wstring logPath = EnsureTrailingSlash(dir) + L"RS_ASIO-log.txt";
						if (FileExistsW(logPath))
							ShellExecuteW(hWnd, L"open", logPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
						else
							MessageBoxW(hWnd, L"RS_ASIO-log.txt has not been generated yet. Launch the game once first.", L"RS_ASIO Setup", MB_ICONINFORMATION);
						break;
					}
					case IDC_BTN_PROBE:
						DoProbeSelectedDriver();
						break;
					case IDC_BTN_LOADINI:
						LoadIniFromSelectedGameDir(true);
						break;
					case IDC_BTN_SAVEINI:
					{
						std::wstring dir = TrimW(GetWindowTextWStr(g_hEditGamePath));
						if (dir.empty() || !DirExistsW(dir))
						{
							MessageBoxW(hWnd, L"Please select the game folder in the '1. Installation' tab first.", L"RS_ASIO Setup", MB_ICONWARNING);
							break;
						}
						std::wstring iniPath = EnsureTrailingSlash(dir) + L"RS_ASIO.ini";
						IniData data = ReadIniFromControls();
						if (SaveIniFile(iniPath, data))
						{
							RefreshInstallStatus();
							MessageBoxW(hWnd, L"RS_ASIO.ini saved successfully!", L"RS_ASIO Setup", MB_ICONINFORMATION);
						}
						else
						{
							MessageBoxW(hWnd, L"Failed to save RS_ASIO.ini. Check folder permissions.", L"RS_ASIO Setup", MB_ICONERROR);
						}
						break;
					}
					case IDC_BTN_REFRESHDRV:
						PopulateDriverCombos();
						MessageBoxW(hWnd, L"ASIO driver list (32-bit and 64-bit) refreshed.", L"RS_ASIO Setup", MB_ICONINFORMATION);
						break;
					case IDC_RS_BTN_PRESET:
					{
						RocksmithAudioIni rec;
						rec.exclusiveMode = true;
						rec.win32UltraLowLatencyMode = true;
						rec.enableMicrophone = false;
						rec.realToneCableOnly = false;
						rec.forceWdm = false;
						rec.forceDirectXSink = false;
						rec.dumpAudioLog = false;
						rec.latencyBuffer = L"4";
						rec.maxOutputBufferSize = L"0";
						ApplyRsAudioToControls(rec);
						break;
					}
					case IDC_RS_BTN_LOAD:
						LoadRsAudioFromSelectedGameDir(true);
						break;
					case IDC_RS_BTN_SAVE:
					{
						std::wstring dir = TrimW(GetWindowTextWStr(g_hEditGamePath));
						if (dir.empty() || !DirExistsW(dir))
						{
							MessageBoxW(hWnd, L"Please select the game folder in the '1. Installation' tab first.", L"RS_ASIO Setup", MB_ICONWARNING);
							break;
						}
						std::wstring iniPath = EnsureTrailingSlash(dir) + L"Rocksmith.ini";
						RocksmithAudioIni data = ReadRsAudioFromControls();
						if (SaveRocksmithAudioIni(iniPath, data))
						{
							MessageBoxW(hWnd, L"Rocksmith.ini [Audio] section saved successfully!", L"RS_ASIO Setup", MB_ICONINFORMATION);
						}
						else
						{
							MessageBoxW(hWnd, L"Failed to save Rocksmith.ini. Check folder permissions.", L"RS_ASIO Setup", MB_ICONERROR);
						}
						break;
					}
				}
				return 0;
			}

			case WM_DESTROY:
				if (g_hFont) DeleteObject(g_hFont);
				if (g_hFontBold) DeleteObject(g_hFontBold);
				PostQuitMessage(0);
				return 0;
		}
		return DefWindowProcW(hWnd, msg, wParam, lParam);
	}
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int nCmdShow)
{
	CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

	INITCOMMONCONTROLSEX icc{};
	icc.dwSize = sizeof(icc);
	icc.dwICC = ICC_TAB_CLASSES | ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES;
	InitCommonControlsEx(&icc);

	WNDCLASSEXW pageWc{};
	pageWc.cbSize = sizeof(pageWc);
	pageWc.lpfnWndProc = PageWndProc;
	pageWc.hInstance = hInstance;
	pageWc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	pageWc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
	pageWc.lpszClassName = L"RSAsioSetupPage";
	RegisterClassExW(&pageWc);

	WNDCLASSEXW wc{};
	wc.cbSize = sizeof(wc);
	wc.lpfnWndProc = MainWndProc;
	wc.hInstance = hInstance;
	wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
	wc.lpszClassName = L"RSAsioSetupMain";
	RegisterClassExW(&wc);

	RECT rc = { 0, 0, 644, 448 };
	DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
	AdjustWindowRect(&rc, style, FALSE);

	HWND hWnd = CreateWindowExW(
		0,
		L"RSAsioSetupMain",
		L"RS_ASIO + Bridge64 - Installer & Configurator",
		style,
		CW_USEDEFAULT, CW_USEDEFAULT,
		rc.right - rc.left, rc.bottom - rc.top,
		nullptr, nullptr, hInstance, nullptr);

	ShowWindow(hWnd, nCmdShow);
	UpdateWindow(hWnd);

	MSG msg{};
	while (GetMessageW(&msg, nullptr, 0, 0) > 0)
	{
		if (!IsDialogMessageW(hWnd, &msg))
		{
			TranslateMessage(&msg);
			DispatchMessageW(&msg);
		}
	}

	CoUninitialize();
	return static_cast<int>(msg.wParam);
}
