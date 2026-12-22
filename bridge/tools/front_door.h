#pragma once
// ADR 0047 front door: the pure logic behind %LocalAppData%\Mattekar\Mattekar.exe, header-only so
// bridge/tests/front_door_test.cpp exercises it. The executable (front_door.cpp) reads
// current.json, starts that version's host with the launcher's arguments, and returns the host's
// exit code; P1 adds the update check in front of that.
#include <windows.h>

#include <optional>
#include <string>

#include "rodat.h"

namespace front_door {

// "YYYY.MM.DD.N" (ADR 0047 versions). Checked before a version names a folder, so current.json
// can never point the front door outside versions\.
inline bool IsVersion(const std::wstring& version) {
    size_t index = 0;
    auto digits = [&](size_t minimum, size_t maximum) {
        size_t count = 0;
        while (index < version.size() && version[index] >= L'0' && version[index] <= L'9' &&
               count < maximum) {
            ++index;
            ++count;
        }
        return count >= minimum;
    };
    auto dot = [&]() {
        if (index < version.size() && version[index] == L'.') {
            ++index;
            return true;
        }
        return false;
    };
    if (!digits(4, 4) || !dot() || !digits(2, 2) || !dot() || !digits(2, 2) || !dot()) {
        return false;
    }
    if (index >= version.size() || version[index] == L'0') {
        return false;  // N has no leading zero and is at least 1
    }
    return digits(1, 6) && index == version.size();
}

// The "version" member of current.json ({"version": "...", "channel": "..."}, written by setup).
// Deliberately narrow: the value must be a plain JSON string that is a valid version.
inline std::optional<std::wstring> ParseCurrentVersion(const std::string& json) {
    const std::string key = "\"version\"";
    size_t at = json.find(key);
    if (at == std::string::npos) {
        return std::nullopt;
    }
    at += key.size();
    auto skipSpace = [&]() {
        while (at < json.size() && (json[at] == ' ' || json[at] == '\t' || json[at] == '\r' ||
                                    json[at] == '\n')) {
            ++at;
        }
    };
    skipSpace();
    if (at >= json.size() || json[at] != ':') {
        return std::nullopt;
    }
    ++at;
    skipSpace();
    if (at >= json.size() || json[at] != '"') {
        return std::nullopt;
    }
    const size_t start = ++at;
    const size_t end = json.find('"', start);
    if (end == std::string::npos || end - start > 32) {
        return std::nullopt;
    }
    std::wstring version(json.begin() + static_cast<std::ptrdiff_t>(start),
                         json.begin() + static_cast<std::ptrdiff_t>(end));
    if (!IsVersion(version)) {
        return std::nullopt;
    }
    return version;
}

// The launcher's arguments (argv[1..]) re-quoted for the host, minus the front door's own flags:
// -noupdate, and -console (or --console), which shows the host's log in a console window. A value
// of a value-taking option (-a/-v/-h/-p/-user) is copied verbatim and never examined, so a
// password of "-noupdate" still reaches the host.
inline std::wstring ForwardedArgs(int argc, const wchar_t* const* argv, bool* noUpdate = nullptr,
                                  bool* console = nullptr) {
    std::wstring out;
    bool sawNoUpdate = false;
    bool sawConsole = false;
    auto append = [&](const wchar_t* argument) {
        if (!out.empty()) {
            out += L' ';
        }
        rodat_detail::AppendQuotedArg(out, argument);
    };
    for (int i = 1; i < argc; ++i) {
        if (rodat_detail::IsValueOption(argv[i]) && i + 1 < argc) {
            append(argv[i]);
            append(argv[i + 1]);
            ++i;
        } else if (_wcsicmp(argv[i], L"-noupdate") == 0) {
            sawNoUpdate = true;
        } else if (_wcsicmp(argv[i], L"-console") == 0 || _wcsicmp(argv[i], L"--console") == 0) {
            sawConsole = true;
        } else {
            append(argv[i]);
        }
    }
    if (noUpdate != nullptr) {
        *noUpdate = sawNoUpdate;
    }
    if (console != nullptr) {
        *console = sawConsole;
    }
    return out;
}

// The shell's maintenance command stands alone, separate from game launcher arguments.
inline bool IsSetupLaunch(int argc, const wchar_t* const* argv) {
    return argc == 2 && _wcsicmp(argv[1], L"--setup") == 0;
}

// The host in versions\<version>\game\ under the install root, MattekarHost.exe; empty when it
// is not there. `exists(path)` says whether a file is there; injected so this is testable.
template <typename Exists>
std::wstring HostPath(const std::wstring& root, const std::wstring& version, Exists exists) {
    const std::wstring host = root + L"\\versions\\" + version + L"\\game\\MattekarHost.exe";
    return exists(host) ? host : std::wstring();
}

// versions\<version>\setup\MattekarSetup.exe: the installed setup for this version.
inline std::wstring SetupPath(const std::wstring& root, const std::wstring& version) {
    return root + L"\\versions\\" + version + L"\\setup\\MattekarSetup.exe";
}

// The box when the install record (current.json) cannot be read: a file this account may not
// read (#9057) is told apart from a missing one.
inline std::wstring UnreadableRecordMessage(DWORD error) {
    if (error == ERROR_ACCESS_DENIED) {
        return L"Mattekar cannot read its install record (current.json): Windows denied access.\n\n"
               L"This can happen after Mattekar was run as administrator. Run MattekarSetup (not as "
               L"administrator) to repair it.";
    }
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
        return L"Mattekar is not fully installed (current.json is missing).\n\nRun MattekarSetup to repair it.";
    }
    return L"Mattekar could not read its install record (current.json, error " + std::to_wstring(error) +
           L").\n\nRun MattekarSetup to repair it.";
}

// Whether update.json allows the launch-time check: only an explicit "checks": false turns it off.
// Narrow on purpose (setup writes the file); anything unreadable leaves the decision to setup,
// which plays the installed version on any doubt.
inline bool ParseChecksEnabled(const std::string& json) {
    const std::string key = "\"checks\"";
    size_t at = json.find(key);
    if (at == std::string::npos) {
        return true;
    }
    at += key.size();
    while (at < json.size() && (json[at] == ' ' || json[at] == '\t' || json[at] == '\r' ||
                                json[at] == '\n' || json[at] == ':')) {
        ++at;
    }
    return json.compare(at, 5, "false") != 0;
}

// Setup receives its mode and install root. The launcher's arguments go to the host only.
inline std::wstring SetupCommandLine(const std::wstring& setup, const std::wstring& root, const wchar_t* mode) {
    std::wstring command;
    rodat_detail::AppendQuotedArg(command, setup);
    command += L' ';
    command += mode;
    command += L" --root ";
    rodat_detail::AppendQuotedArg(command, root);
    return command;
}

// Windows Security (Defender, or another antivirus) refused to start a file it blocked or
// removed: ERROR_VIRUS_INFECTED (225) or ERROR_VIRUS_DELETED (226). The OS text for those alarms a
// player (#8405), so the box says what happened and how to allow it; the code goes to the log.
inline bool IsWindowsSecurityBlock(DWORD error) {
    return error == ERROR_VIRUS_INFECTED || error == ERROR_VIRUS_DELETED;
}

// The box shown when CreateProcess for what (L"open Setup", L"start its host") failed with error;
// executable is the program Windows was asked to start.
inline std::wstring StartFailureMessage(const wchar_t* what, const std::wstring& executable, DWORD error) {
    if (IsWindowsSecurityBlock(error)) {
        return L"Windows Security stopped a Mattekar file from being started.\n\n"
               L"To allow it, open Windows Security, go to Protection history, select the blocked "
               L"Mattekar item and choose Allow (or Restore). Then start Mattekar again.";
    }
    if (error == ERROR_ELEVATION_REQUIRED) {
        // #9057: "Run this program as an administrator" set on a Mattekar file's Compatibility tab.
        const size_t separator = executable.find_last_of(L"\\/");
        const std::wstring name = separator == std::wstring::npos ? executable : executable.substr(separator + 1);
        return std::wstring(L"Mattekar could not ") + what + L": Windows asks for administrator rights "
               L"to start " + (name.empty() ? std::wstring(L"it") : name) + L".\n\nMattekar should not run "
               L"as administrator. Right-click " + (name.empty() ? std::wstring(L"that program") : name) +
               L" in " + (separator == std::wstring::npos ? std::wstring(L"the Mattekar folder")
                                                          : executable.substr(0, separator)) +
               L", choose Properties, and on the Compatibility tab clear \"Run this program as an "
               L"administrator\". Then start Mattekar again.";
    }
    if (error == ERROR_ACCESS_DENIED) {
        return std::wstring(L"Mattekar could not ") + what + L": Windows denied access to it.\n\n"
               L"This can happen after Mattekar was run as administrator. Run MattekarSetup (not as "
               L"administrator) to repair the install, then start Mattekar again.";
    }
    return std::wstring(L"Mattekar could not ") + what + L" (error " + std::to_wstring(error) +
           L").\n\nRun MattekarSetup to repair it.";
}

}  // namespace front_door
