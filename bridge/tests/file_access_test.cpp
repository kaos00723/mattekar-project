// file_access.h (#9057): reads and moves ride out another program holding a file for a moment,
// and a file this account may not open reports why at once.
#include "../tools/file_access.h"

#include <sddl.h>

#pragma comment(lib, "advapi32.lib")

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>

static std::wstring TestDirectory() {
    wchar_t Temporary[MAX_PATH + 1] = {};
    GetTempPathW(MAX_PATH + 1, Temporary);
    const std::wstring Directory = std::wstring(Temporary) + L"mattekar-file-access-" +
        std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(Directory.c_str(), nullptr);
    return Directory;
}

// The account running the test as icacls takes it ("*S-1-..."): a CI runner's service account has no
// USERDOMAIN\USERNAME that icacls can resolve.
static std::wstring CurrentAccountForIcacls() {
    HANDLE Token = nullptr;
    assert(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token));
    DWORD Size = 0;
    GetTokenInformation(Token, TokenUser, nullptr, 0, &Size);
    std::string Buffer(Size, '\0');
    assert(GetTokenInformation(Token, TokenUser, Buffer.data(), Size, &Size));
    CloseHandle(Token);
    wchar_t* Text = nullptr;
    assert(ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(Buffer.data())->User.Sid, &Text));
    const std::wstring Account = std::wstring(L"*") + Text;
    LocalFree(Text);
    return Account;
}

static void WriteTestFile(const std::wstring& Path, const char* Text) {
    HANDLE File = CreateFileW(Path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    assert(File != INVALID_HANDLE_VALUE);
    DWORD Written = 0;
    ::WriteFile(File, Text, static_cast<DWORD>(strlen(Text)), &Written, nullptr);
    CloseHandle(File);
}

// Holds Path open with no sharing, as a scanner can, and lets go after DelayMilliseconds.
struct FHeld {
    HANDLE File = INVALID_HANDLE_VALUE;
    DWORD DelayMilliseconds = 0;
};

static DWORD WINAPI ReleaseLater(void* Parameter) {
    FHeld* Held = static_cast<FHeld*>(Parameter);
    Sleep(Held->DelayMilliseconds);
    CloseHandle(Held->File);
    return 0;
}

int wmain() {
    const std::wstring Directory = TestDirectory();
    const std::wstring Path = Directory + L"\\record.json";
    WriteTestFile(Path, "{}");

    // A file held briefly opens once it is let go.
    FHeld Held{CreateFileW(Path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr), 80};
    assert(Held.File != INVALID_HANDLE_VALUE);
    HANDLE Releaser = CreateThread(nullptr, 0, ReleaseLater, &Held, 0, nullptr);
    DWORD Error = 0;
    HANDLE File = file_access::OpenForReading(Path, Error);
    assert(File != INVALID_HANDLE_VALUE && Error == ERROR_SUCCESS);
    CloseHandle(File);
    WaitForSingleObject(Releaser, INFINITE);
    CloseHandle(Releaser);

    // One held throughout fails as held, and cannot be deleted; one that is missing says so.
    HANDLE Holder = CreateFileW(Path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    assert(file_access::OpenForReading(Path, Error) == INVALID_HANDLE_VALUE && Error == ERROR_SHARING_VIOLATION);
    assert(!file_access::CanDelete(Path, Error));
    assert(!file_access::Delete(Path, Error) && Error == ERROR_SHARING_VIOLATION);
    CloseHandle(Holder);
    assert(file_access::OpenForReading(Directory + L"\\missing.json", Error) == INVALID_HANDLE_VALUE &&
           Error == ERROR_FILE_NOT_FOUND);

    // A file this account may not read reports access denied at once (an elevated run's file).
    const std::wstring Deny = L"icacls \"" + Path + L"\" /deny " + CurrentAccountForIcacls() + L":(R) >nul";
    assert(_wsystem(Deny.c_str()) == 0);
    assert(file_access::OpenForReading(Path, Error) == INVALID_HANDLE_VALUE && Error == ERROR_ACCESS_DENIED);
    _wsystem((L"icacls \"" + Path + L"\" /reset >nul").c_str());

    // A move retries past a held destination, and a delete of a gone file succeeds.
    const std::wstring Moved = Directory + L"\\moved.json";
    WriteTestFile(Moved, "old");
    FHeld HeldDestination{CreateFileW(Moved.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr), 80};
    Releaser = CreateThread(nullptr, 0, ReleaseLater, &HeldDestination, 0, nullptr);
    assert(file_access::Move(Path.c_str(), Moved.c_str(), MOVEFILE_REPLACE_EXISTING, Error));
    WaitForSingleObject(Releaser, INFINITE);
    CloseHandle(Releaser);
    assert(file_access::CanDelete(Moved, Error));
    assert(file_access::Delete(Moved, Error) && file_access::Delete(Moved, Error));
    RemoveDirectoryW(Directory.c_str());

    std::puts("file_access_test: ok");
    return 0;
}
