#pragma once

#include "Containers/UnrealString.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <Windows.h>
#include "Windows/HideWindowsPlatformTypes.h"

// Holds a file open with no sharing for the life of the object, as an antivirus scan or another
// process can: every other open of it fails with ERROR_SHARING_VIOLATION (#9059).
class FAcExclusiveFileLockForTests final
{
public:
	explicit FAcExclusiveFileLockForTests(const FString& Path)
		: Handle(::CreateFileW(*Path, GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr))
	{
	}
	~FAcExclusiveFileLockForTests()
	{
		if (IsLocked())
		{
			::CloseHandle(Handle);
		}
	}
	FAcExclusiveFileLockForTests(const FAcExclusiveFileLockForTests&) = delete;
	FAcExclusiveFileLockForTests& operator=(const FAcExclusiveFileLockForTests&) = delete;

	bool IsLocked() const { return Handle != INVALID_HANDLE_VALUE; }

private:
	HANDLE Handle = INVALID_HANDLE_VALUE;
};
#endif
