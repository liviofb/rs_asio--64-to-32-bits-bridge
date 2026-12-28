#pragma once

class AsioSharedHost;

namespace AsioHelpers
{
	struct DriverInfo
	{
		CLSID         Clsid = {};
		std::string   Name;
		std::string   Description;
		std::string   DllPath;
		bool          Is64Bit = false;
	};

	std::vector<DriverInfo> FindDrivers(bool include64Bit = true);
	AsioSharedHost* CreateAsioHost(const DriverInfo& driverInfo, const std::wstring& bridge64Path = L"");
}
