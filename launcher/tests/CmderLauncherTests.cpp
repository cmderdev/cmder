#include <windows.h>
#include <tchar.h>
#include <Shlwapi.h>
#include <shlobj.h>
#include <vector>
#include <regex>
#include <iostream>
#include <stdexcept>

// Exercise the production launcher without dialogs, shell launches, or registry writes.
struct LauncherExit { int code; };
static std::wstring testCommandLine = L"Cmder.exe";
static std::wstring testExecutable = L"C:\\Cmder\\Cmder.exe";
static bool failModulePath = false;
static bool failEnvironmentExpansion = false;
static bool overlappingEnvironmentExpansion = false;
static DWORD modulePathCapacity = 0;
static int helpDialogs = 0;
static int registryWrites = 0;
static bool allowRegistryWrites = false;
static int fakeRegistryKey;
static int fakeCommandKey;
static std::vector<std::wstring> registeredCommands;
static int terminalLaunches = 0;
static WORD nativeArchitecture = PROCESSOR_ARCHITECTURE_AMD64;
static std::wstring lastTerminalPath;
static std::wstring lastTerminalArguments;
static std::wstring lastMessage;

[[noreturn]] static void TestExit(int code) { throw LauncherExit{code}; }
static LPWSTR WINAPI TestGetCommandLineW() { return &testCommandLine[0]; }
static DWORD WINAPI TestGetModuleFileNameW(HMODULE, LPWSTR path, DWORD capacity)
{
    modulePathCapacity = capacity;
    if (failModulePath) {
        SetLastError(ERROR_ACCESS_DENIED);
        return 0;
    }
    if (testExecutable.length() >= capacity) {
        wcsncpy_s(path, capacity, testExecutable.c_str(), _TRUNCATE);
        return capacity;
    }
    wcscpy_s(path, capacity, testExecutable.c_str());
    return static_cast<DWORD>(testExecutable.length());
}
static int WINAPI TestMessageBoxW(HWND, LPCWSTR message, LPCWSTR, UINT)
{
    lastMessage = message;
    return IDOK;
}
static DWORD WINAPI TestExpandEnvironmentStringsW(LPCWSTR source, LPWSTR destination, DWORD capacity)
{
    overlappingEnvironmentExpansion |= source == destination;
    if (failEnvironmentExpansion) {
        SetLastError(ERROR_ACCESS_DENIED);
        return 0;
    }
    return ExpandEnvironmentStringsW(source, destination, capacity);
}
static HRESULT WINAPI TestTaskDialogIndirect(const TASKDIALOGCONFIG*, int*, int*, BOOL*)
{
    ++helpDialogs;
    return S_OK;
}
static LSTATUS WINAPI TestRegCreateKeyExW(HKEY, LPCWSTR name, DWORD, LPWSTR, DWORD,
    REGSAM, const LPSECURITY_ATTRIBUTES, PHKEY key, LPDWORD)
{
    ++registryWrites;
    if (!allowRegistryWrites) { return ERROR_ACCESS_DENIED; }
    *key = reinterpret_cast<HKEY>(wcscmp(name, L"command") == 0 ? &fakeCommandKey : &fakeRegistryKey);
    return ERROR_SUCCESS;
}
static LSTATUS WINAPI TestRegSetValueW(HKEY key, LPCWSTR, DWORD, LPCWSTR value, DWORD)
{
    if (key == reinterpret_cast<HKEY>(&fakeCommandKey)) {
        registeredCommands.emplace_back(value);
    }
    return ERROR_SUCCESS;
}
static LSTATUS WINAPI TestRegSetValueExW(HKEY, LPCWSTR, DWORD, DWORD, const BYTE*, DWORD)
{
    return ERROR_SUCCESS;
}
static LSTATUS WINAPI TestRegCloseKey(HKEY)
{
    return ERROR_SUCCESS;
}
static BOOL WINAPI TestCreateProcessW(LPCWSTR application, LPWSTR arguments, LPSECURITY_ATTRIBUTES,
    LPSECURITY_ATTRIBUTES, BOOL, DWORD, LPVOID, LPCWSTR, LPSTARTUPINFOW, LPPROCESS_INFORMATION)
{
    ++terminalLaunches;
    lastTerminalPath = application;
    lastTerminalArguments = arguments;
    SetLastError(ERROR_FILE_NOT_FOUND);
    return FALSE;
}
static void WINAPI TestGetNativeSystemInfo(LPSYSTEM_INFO info)
{
    ZeroMemory(info, sizeof(*info));
    info->wProcessorArchitecture = nativeArchitecture;
}

#define exit TestExit
#define GetCommandLineW TestGetCommandLineW
#define GetModuleFileNameW TestGetModuleFileNameW
#define ExpandEnvironmentStringsW TestExpandEnvironmentStringsW
#define MessageBoxW TestMessageBoxW
#define TaskDialogIndirect TestTaskDialogIndirect
#define RegCreateKeyExW TestRegCreateKeyExW
#define RegSetValueW TestRegSetValueW
#define RegSetValueExW TestRegSetValueExW
#define RegCloseKey TestRegCloseKey
#define CreateProcessW TestCreateProcessW
#define GetNativeSystemInfo TestGetNativeSystemInfo
#include "../src/CmderLauncher.cpp"
#undef exit
#undef GetCommandLineW
#undef GetModuleFileNameW
#undef ExpandEnvironmentStringsW
#undef MessageBoxW
#undef TaskDialogIndirect
#undef RegCreateKeyExW
#undef RegSetValueW
#undef RegSetValueExW
#undef RegCloseKey
#undef CreateProcessW
#undef GetNativeSystemInfo

static void Check(bool condition, const char* message)
{
    if (!condition) { throw std::runtime_error(message); }
}

template <typename F>
static void ExpectControlledExit(F action)
{
    try { action(); }
    catch (const LauncherExit& error) {
        Check(error.code == 1, "Unexpected launcher error code");
        return;
    }
    throw std::runtime_error("Launcher accepted an invalid path");
}

static void TestCmderPath()
{
    Check(BuildCmderPath(L"C:\\New Cmder", L"C:\\Old Cmder",
        L"C:\\Tools;\"c:/new cmder/\"; C:\\OLD CMDER\\ ;C:\\Other;;") ==
        L"C:\\New Cmder;C:\\Tools;C:\\Other;;",
        "Launcher PATH did not replace normalized Cmder roots or preserve other entries");
    Check(BuildCmderPath(L"C:\\Cmder", L"", L";C:\\Tools;") ==
        L"C:\\Cmder;;C:\\Tools;", "Launcher PATH lost empty entries");
    Check(BuildCmderPath(L"C:\\Cmder", L"C:\\Old", L"") == L"C:\\Cmder",
        "Launcher did not initialize an empty PATH");
}

static void TestPathBounds()
{
    wchar_t path[MAX_PATH] = {};
    const std::wstring longestPath(MAX_PATH - 1, L'a');
    CopyPathOrExit(longestPath, path);
    Check(longestPath == path, "259-character copy failed");
    for (size_t length : {size_t(MAX_PATH), size_t(MAX_PATH + 1), size_t(4096)}) {
        const std::wstring oversized(length, L'a');
        ExpectControlledExit([&]() { CopyPathOrExit(oversized, path); });
        Check(longestPath == path, "Rejected input changed the destination");
        ExpectControlledExit([&]() { StartCmder(L"", false, L"", L"", L"", oversized); });
        ExpectControlledExit([&]() { RegisterShellMenu(L"USER", const_cast<wchar_t*>(L"unused"), oversized, false); });
    }

    GetExecutablePath(path);
    Check(modulePathCapacity == MAX_PATH, "Module API received bytes instead of characters");
    Check(testExecutable == path, "Executable path changed");
    testExecutable.assign(MAX_PATH - 1, L'a');
    GetExecutablePath(path);
    Check(testExecutable == path, "259-character executable path failed");
    testExecutable.assign(MAX_PATH, L'a');
    ExpectControlledExit([&]() { GetExecutablePath(path); });
    testExecutable.assign(MAX_PATH + 1, L'a');
    ExpectControlledExit([&]() { GetExecutablePath(path); });
    testExecutable = L"C:\\Cmder\\Cmder.exe";
    failModulePath = true;
    ExpectControlledExit([&]() { GetExecutablePath(path); });
    failModulePath = false;
    Check(registryWrites == 0, "Rejected configuration path reached registry writes");
}

static void TestPathEnvironmentExpansion()
{
    const std::wstring variable = L"CMDER_LAUNCHER_TEST_PATH_" + std::to_wstring(GetCurrentProcessId());
    const std::wstring source = L"%" + variable + L"%";
    wchar_t path[MAX_PATH] = {};
    const std::wstring longestPath(MAX_PATH - 1, L'a');
    Check(SetEnvironmentVariableW(variable.c_str(), longestPath.c_str()) != 0,
        "Could not set expansion test variable");
    CopyPathOrExit(source, path);
    ExpandPathEnvironmentStrings(path);
    Check(longestPath == path, "259-character environment expansion failed");

    const std::wstring oversized(MAX_PATH, L'a');
    Check(SetEnvironmentVariableW(variable.c_str(), oversized.c_str()) != 0,
        "Could not update expansion test variable");
    CopyPathOrExit(source, path);
    ExpectControlledExit([&]() { ExpandPathEnvironmentStrings(path); });
    Check(source == path, "Oversized expansion changed the source path");

    failEnvironmentExpansion = true;
    ExpectControlledExit([&]() { ExpandPathEnvironmentStrings(path); });
    failEnvironmentExpansion = false;
    Check(source == path, "Failed expansion changed the source path");
    Check(SetEnvironmentVariableW(variable.c_str(), NULL) != 0,
        "Could not remove expansion test variable");
}

static cmderOptions Parse(const std::wstring& arguments)
{
    testCommandLine = L"Cmder.exe " + arguments;
    return GetOption();
}

static void WriteFixture(const std::wstring& path, const std::string& content)
{
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    Check(file != INVALID_HANDLE_VALUE, "Could not create fixture file");
    DWORD written = 0;
    const BOOL result = WriteFile(file, content.data(), static_cast<DWORD>(content.length()), &written, NULL);
    CloseHandle(file);
    Check(result && written == content.length(), "Could not write fixture file");
}

static std::string ReadFixture(const std::wstring& path)
{
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    Check(file != INVALID_HANDLE_VALUE, "Could not open fixture file");
    char content[256] = {};
    DWORD read = 0;
    const BOOL result = ReadFile(file, content, sizeof(content), &read, NULL);
    CloseHandle(file);
    Check(result != 0, "Could not read fixture file");
    return std::string(content, read);
}

static void TestLegacyConfigurationMigration()
{
    wchar_t temporaryPath[MAX_PATH] = {};
    wchar_t fixturePath[MAX_PATH] = {};
    Check(GetTempPathW(MAX_PATH, temporaryPath) != 0, "Could not get temporary path");
    Check(GetTempFileNameW(temporaryPath, L"cmd", 0, fixturePath) != 0, "Could not allocate fixture path");
    Check(DeleteFileW(fixturePath) != 0, "Could not prepare migration fixture directory");
    Check(CreateDirectoryW(fixturePath, NULL) != 0, "Could not create migration fixture directory");

    const std::wstring root(fixturePath);
    const std::wstring legacyProfile = root + L"\\user-profile.cmd";
    const std::wstring currentProfile = root + L"\\user_profile.cmd";
    const std::wstring legacyAliases = root + L"\\user-aliases.cmd";
    const std::wstring currentAliases = root + L"\\user_aliases.cmd";

    WriteFixture(legacyProfile, "legacy profile");
    MigrateLegacyConfigFile(root.c_str(), L"user-profile.cmd", L"user_profile.cmd");
    Check(!PathFileExists(legacyProfile.c_str()), "Migrated legacy profile was not removed");
    Check(ReadFixture(currentProfile) == "legacy profile", "Migrated profile content changed");

    WriteFixture(legacyAliases, "legacy aliases");
    WriteFixture(currentAliases, "current aliases");
    MigrateLegacyConfigFile(root.c_str(), L"user-aliases.cmd", L"user_aliases.cmd");
    Check(PathFileExists(legacyAliases.c_str()), "Existing current aliases overwrote legacy aliases");
    Check(ReadFixture(currentAliases) == "current aliases", "Existing current aliases changed");

    Check(DeleteFileW(legacyAliases.c_str()) != 0, "Could not remove legacy aliases fixture");
    Check(DeleteFileW(currentAliases.c_str()) != 0, "Could not remove current aliases fixture");
    Check(DeleteFileW(currentProfile.c_str()) != 0, "Could not remove current profile fixture");
    Check(RemoveDirectoryW(root.c_str()) != 0, "Could not remove migration fixture directory");
}

static void TestArgumentParsing()
{
    wchar_t temporaryPath[MAX_PATH] = {};
    wchar_t fixturePath[MAX_PATH] = {};
    Check(GetTempPathW(MAX_PATH, temporaryPath) != 0, "Could not get temporary path");
    Check(GetTempFileNameW(temporaryPath, L"cmd", 0, fixturePath) != 0, "Could not allocate fixture path");
    Check(DeleteFileW(fixturePath) != 0, "Could not prepare fixture directory");
    Check(CreateDirectoryW(fixturePath, NULL) != 0, "Could not create fixture directory");
    const std::wstring root(fixturePath);
    const std::wstring vendor = root + L"\\vendor";
    const std::wstring conemu = vendor + L"\\conemu-maximus5";
    const std::wstring windowsTerminal = vendor + L"\\windows-terminal";
    const std::wstring installationConfig = root + L"\\config";
    const std::wstring userRoot = root + L"\\user";
    const std::wstring userConfig = userRoot + L"\\config";
    const std::wstring userSettings = userConfig + L"\\user_windows_terminal_settings.json";
    std::wstring machineConfig;
    Check(CreateDirectoryW(vendor.c_str(), NULL) != 0, "Could not create vendor fixture");
    Check(CreateDirectoryW(installationConfig.c_str(), NULL) != 0, "Could not create installation config fixture");
    testExecutable = root + L"\\Cmder.exe";

    for (int terminal = 0; terminal < 3; ++terminal) {
        if (terminal == 0) {
            Check(Parse(L"").cmderTask == L"cmder", "Console default shell changed");
            Check(Parse(L"bash").cmderTask == L"bash" &&
                Parse(L"powershell").cmderTask == L"powershell",
                "Console shorthand shell names changed");
            for (const wchar_t* arguments : {L"conemu", L"windows-terminal"}) {
                const int dialogs = helpDialogs;
                lastMessage.clear();
                Check(Parse(arguments).error, "Missing requested terminal did not produce an error");
                Check(lastMessage.find(L"requested bundled") != std::wstring::npos,
                    "Missing requested terminal did not report its availability");
                Check(helpDialogs == dialogs, "Missing requested terminal displayed generic help");
            }
        }
        if (terminal == 1) {
            Check(CreateDirectoryW(conemu.c_str(), NULL) != 0, "Could not create ConEmu fixture");
            WriteFixture(vendor + L"\\ConEmu.xml.default", "<settings />");
            WriteFixture(conemu + L"\\ConEmu.exe", "");
            WriteFixture(conemu + L"\\ConEmu64.exe", "");
            Check(Parse(L"").cmderTask.empty(), "ConEmu default task selection changed");
            Check(Parse(L"bash").cmderTask == L"bash" &&
                Parse(L"powershell").cmderTask == L"powershell",
                "ConEmu shorthand task names changed");
            Check(CreateDirectoryW(userRoot.c_str(), NULL) != 0, "Could not create ConEmu user root");
            Check(CreateDirectoryW(userConfig.c_str(), NULL) != 0, "Could not create ConEmu user config");
            wchar_t computerName[MAX_COMPUTERNAME_LENGTH + 1] = {};
            DWORD computerNameLength = _countof(computerName);
            Check(GetComputerNameW(computerName, &computerNameLength) != 0, "Could not get computer name");
            machineConfig = userConfig + L"\\ConEmu-" + computerName + L".xml";
            WriteFixture(machineConfig, "<machine-settings />");
            for (WORD architecture : {WORD(PROCESSOR_ARCHITECTURE_INTEL), WORD(PROCESSOR_ARCHITECTURE_AMD64), WORD(PROCESSOR_ARCHITECTURE_ARM64)}) {
                nativeArchitecture = architecture;
                StartCmder();
                Check(lastTerminalPath == conemu + (architecture == PROCESSOR_ARCHITECTURE_AMD64 ? L"\\ConEmu64.exe" : L"\\ConEmu.exe"),
                    "ConEmu executable did not match native architecture");
            }
            nativeArchitecture = PROCESSOR_ARCHITECTURE_AMD64;
            StartCmder(L"", false, L"", L"", L"", userRoot);
            Check(PathIsDirectoryW((userRoot + L"\\bin").c_str()) &&
                PathIsDirectoryW((userConfig + L"\\profile.d").c_str()),
                "ConEmu /c launch did not create directories under the user root");
            Check(ReadFixture(machineConfig) == "<machine-settings />",
                "ConEmu /c launch changed user-owned machine settings");
            Check(lastTerminalArguments.find(L"-loadcfgfile \"" + machineConfig + L"\"") != std::wstring::npos,
                "ConEmu /c launch did not select machine-specific settings");
            StartCmder(root, true, L"Custom", L"Custom Title", L"", userRoot);
            const std::wstring expectedConEmuArguments =
                L" /Icon \"" + root + L"\\icons\\cmder.ico\" /title \"Custom Title\" /dir \"" + root +
                L"\" /single  -loadcfgfile \"" + machineConfig + L"\" /run {Custom}";
            Check(lastTerminalArguments == expectedConEmuArguments,
                "ConEmu command-line construction changed");

            struct TaskCase { const wchar_t* arguments; const wchar_t* task; };
            const TaskCase taskCases[] = {
                {L"cmd", L"Cmder"},
                {L"CmD", L"Cmder"},
                {L"conemu cmd", L"Cmder"},
                {L"/TASK cmd", L"cmd"},
                {L"/TASK \"Profile Name\"", L"Profile Name"}
            };
            for (const auto& taskCase : taskCases) {
                const auto options = Parse(taskCase.arguments);
                Check(!options.error && options.cmderTask == taskCase.task,
                    "ConEmu cmd shorthand or literal task did not parse");
                const int launches = terminalLaunches;
                Check(_tWinMain(NULL, NULL, NULL, 0) == 0 && terminalLaunches == launches + 1,
                    "ConEmu task selection did not launch");
                const std::wstring expectedArguments =
                    L" /Icon \"" + root + L"\\icons\\cmder.ico\" /title \"Cmder\" /run {" +
                    taskCase.task + L"}";
                Check(lastTerminalPath == conemu + L"\\ConEmu64.exe" &&
                    lastTerminalArguments == expectedArguments,
                    "ConEmu did not receive the selected task");
            }
        }
        if (terminal == 2) {
            Check(CreateDirectoryW(windowsTerminal.c_str(), NULL) != 0, "Could not create Windows Terminal fixture");
            WriteFixture(windowsTerminal + L"\\WindowsTerminal.exe", "");

            auto options = Parse(L"conemu /task Custom");
            Check(!options.error && options.terminalSelection == TerminalSelection::ConEmu,
                "ConEmu terminal override did not parse");
            Check(_tWinMain(NULL, NULL, NULL, 0) == 0 && lastTerminalPath == conemu + L"\\ConEmu64.exe",
                "ConEmu terminal override did not force ConEmu");

            options = Parse(L"windows-terminal /task Custom");
            Check(!options.error && options.terminalSelection == TerminalSelection::WindowsTerminal,
                "Windows Terminal override did not parse");
            Check(_tWinMain(NULL, NULL, NULL, 0) == 0 &&
                lastTerminalPath == windowsTerminal + L"\\WindowsTerminal.exe",
                "Windows Terminal override did not force Windows Terminal");
        }
        for (const wchar_t* arguments : {L"/start", L"/start \"\"", L"/task", L"/task \"\"",
                L"/task --", L"/x", L"/x \"\"", L"\"\""}) {
            const int dialogs = helpDialogs;
            Check(Parse(arguments).error, "Malformed arguments did not produce an error");
            Check(helpDialogs == dialogs + 1, "Malformed arguments did not display help");
        }
        auto options = Parse(L"\"" + root + L"\" /task Custom");
        Check(!options.error && options.cmderStart == root && options.cmderTask == L"Custom",
            "A positional folder consumed the next switch");
        options = Parse(L"/start \"" + root + L"\" /task Custom");
        Check(!options.error && options.cmderStart == root && options.cmderTask == L"Custom",
            "Explicit start folder or task changed");
        options = Parse(L"/c -- new-tab");
        Check(!options.error && !options.cmderCfgRoot.empty() && options.cmderTerminalArgs == L"new-tab",
            "Optional configuration root consumed the argument separator");
        options = Parse(L"/task Custom /x \"-foo bar\"");
        Check(!options.error && options.cmderTask == L"Custom" && options.cmderTerminalArgs == L"-foo bar",
            "Legacy terminal arguments changed");
        Check(!Parse(L"/register USER").error && !Parse(L"/unregister ALL").error,
            "Valid registration arguments changed");
        Parse(L"/register /start");
        Check(_tWinMain(NULL, NULL, NULL, 0) == 1 && registryWrites == 0,
            "Invalid registration command reached registry writes");
        if (terminal == 1) {
            for (const wchar_t* arguments : {L"/title", L"/title \"\"", L"/icon", L"/icon \"\""}) {
                Check(Parse(arguments).error, "Missing ConEmu option value did not produce an error");
            }
            options = Parse(L"bash /single /m /title Custom /icon custom.ico");
            Check(!options.error && options.cmderTask == L"bash" && options.cmderSingle &&
                !options.cmderUserCfg && options.cmderTitle == L"Custom" && options.cmderIcon == L"custom.ico",
                "ConEmu arguments or shorthand task consumed another option");
        }
        if (terminal == 2) {
            for (const wchar_t* arguments : {L"/title Custom", L"/icon custom.ico", L"/single", L"/m"}) {
                const int dialogs = helpDialogs;
                lastMessage.clear();
                Check(Parse(arguments).error, "Windows Terminal accepted a ConEmu-only option");
                Check(lastMessage.find(L"supported only when Cmder launches ConEmu") != std::wstring::npos &&
                    lastMessage.find(L"Windows Terminal is currently selected") != std::wstring::npos,
                    "Windows Terminal did not report the unsupported ConEmu option");
                Check(helpDialogs == dialogs, "Unsupported ConEmu option displayed generic help");
            }
        }
    }

    const std::wstring settingsDirectory = windowsTerminal + L"\\settings";
    const std::wstring settings = settingsDirectory + L"\\settings.json";
    const std::wstring defaults = vendor + L"\\windows_terminal_default_settings.json";
    Check(CreateDirectoryW(settingsDirectory.c_str(), NULL) != 0, "Could not create settings directory");
    WriteFixture(defaults, "{\"source\":\"Cmder defaults\"}");
    WriteFixture(userSettings, "{\"source\":\"user root\"}");
    StartCmder(L"", false, L"", L"", L"", userRoot);
    Check(lastTerminalPath == windowsTerminal + L"\\WindowsTerminal.exe",
        "Windows Terminal did not take precedence over ConEmu");
    Check(ReadFixture(settings) == ReadFixture(defaults), "First /c launch did not initialize shared defaults");
    Check(ReadFixture(userSettings) == "{\"source\":\"user root\"}", "First /c launch changed user terminal settings");
    WriteFixture(settings, "{\"source\":\"edited shared settings\"}");
    StartCmder(L"", false, L"", L"", L"", userRoot);
    Check(ReadFixture(settings) == "{\"source\":\"edited shared settings\"}", "Subsequent /c launch overwrote shared settings");
    Check(ReadFixture(userSettings) == "{\"source\":\"user root\"}", "Subsequent /c launch changed user terminal settings");
    Check(terminalLaunches == 14, "Startup did not reach the terminal launch boundary");

    struct ProfileCase { const wchar_t* arguments; const wchar_t* profile; };
    const ProfileCase profileCases[] = {
        {L"", L""},
        {L"cmd", L"Cmder"},
        {L"bash", L"Cmder - Bash"},
        {L"powershell", L"Cmder - PowerShell"},
        {L"PoWeRsHeLl", L"Cmder - PowerShell"},
        {L"/task \"Custom Profile\"", L"Custom Profile"},
        {L"/task bash", L"bash"},
        {L"/task cmd", L"cmd"}
    };
    for (const wchar_t* selector : {L"", L"windows-terminal "}) {
        for (const auto& profileCase : profileCases) {
            const auto options = Parse(std::wstring(selector) + profileCase.arguments);
            Check(!options.error && options.cmderTask == profileCase.profile,
                "Windows Terminal profile selection did not parse");
            const int launches = terminalLaunches;
            Check(_tWinMain(NULL, NULL, NULL, 0) == 0 && terminalLaunches == launches + 1,
                "Windows Terminal profile selection did not launch");
            const std::wstring expectedArguments = *profileCase.profile
                ? std::wstring(L" -p \"") + profileCase.profile + L"\"" : L"";
            Check(lastTerminalPath == windowsTerminal + L"\\WindowsTerminal.exe" &&
                lastTerminalArguments == expectedArguments,
                "Windows Terminal did not receive the selected profile");
        }
    }

    for (const wchar_t* arguments : {L"-- new-tab cmd.exe /k echo hello", L"/x \"-p Custom\""}) {
        const auto options = Parse(arguments);
        Check(!options.error && options.cmderTask.empty(),
            "Raw terminal arguments selected an implicit profile");
        Check(_tWinMain(NULL, NULL, NULL, 0) == 0 &&
            lastTerminalArguments == L" " + options.cmderTerminalArgs,
            "Raw terminal arguments were changed by profile selection");
    }

    struct RegistrationCase { const wchar_t* arguments; const wchar_t* selector; bool single; bool userRoot; };
    const RegistrationCase registrationCases[] = {
        {L"/REGISTER USER", L"", false, false},
        {L"conemu /REGISTER USER", L" conemu", false, false},
        {L"windows-terminal /REGISTER USER", L" windows-terminal", false, false},
        {L"conemu /single /REGISTER USER", L" conemu", true, false},
        {L"conemu /REGISTER USER /c", L" conemu", false, true}
    };
    allowRegistryWrites = true;
    for (const auto& registration : registrationCases) {
        registeredCommands.clear();
        const std::wstring arguments = std::wstring(registration.arguments) +
            (registration.userRoot ? L" \"" + userRoot + L"\"" : L"");
        Check(!Parse(arguments).error && _tWinMain(NULL, NULL, NULL, 0) == 0,
            "Terminal-specific registration failed");
        std::wstring expected = L"\"" + testExecutable + L"\"" + registration.selector;
        if (registration.single) { expected += L" /single"; }
        if (registration.userRoot) { expected += L" /c \"" + userRoot + L"\""; }
        expected += L" \"%V\"";
        Check(registeredCommands.size() == 4, "Not all Explorer menu commands were registered");
        for (const auto& command : registeredCommands) {
            Check(command == expected, "Registered command lost the selected terminal or launcher options");
        }
    }
    allowRegistryWrites = false;

    Check(DeleteFileW(userSettings.c_str()) != 0, "Could not remove user settings fixture");
    Check(DeleteFileW(machineConfig.c_str()) != 0,
        "Could not remove machine-specific ConEmu settings fixture");
    Check(DeleteFileW(settings.c_str()) != 0, "Could not remove shared settings fixture");
    Check(DeleteFileW(defaults.c_str()) != 0, "Could not remove default settings fixture");
    Check(DeleteFileW((vendor + L"\\ConEmu.xml.default").c_str()) != 0, "Could not remove ConEmu default fixture");
    Check(DeleteFileW((conemu + L"\\ConEmu.exe").c_str()) != 0, "Could not remove ConEmu fixture executable");
    Check(DeleteFileW((conemu + L"\\ConEmu64.exe").c_str()) != 0, "Could not remove ConEmu64 fixture executable");
    Check(DeleteFileW((conemu + L"\\ConEmu.xml").c_str()) != 0, "Could not remove ConEmu settings fixture");
    Check(DeleteFileW((installationConfig + L"\\user-ConEmu.xml").c_str()) != 0, "Could not remove ConEmu user settings fixture");
    Check(DeleteFileW((installationConfig + L"\\user_windows_terminal_settings.json").c_str()) != 0,
        "Could not remove Windows Terminal user settings fixture");
    Check(RemoveDirectoryW(installationConfig.c_str()) != 0, "Could not remove installation config fixture");
    Check(RemoveDirectoryW((userConfig + L"\\profile.d").c_str()) != 0, "Could not remove user profile directory");
    Check(RemoveDirectoryW((userRoot + L"\\bin").c_str()) != 0, "Could not remove user bin directory");
    Check(RemoveDirectoryW(userConfig.c_str()) != 0, "Could not remove user config directory");
    Check(RemoveDirectoryW(userRoot.c_str()) != 0, "Could not remove user root");
    Check(RemoveDirectoryW(settingsDirectory.c_str()) != 0, "Could not remove settings directory");
    Check(DeleteFileW((windowsTerminal + L"\\WindowsTerminal.exe").c_str()) != 0, "Could not remove Windows Terminal fixture executable");
    Check(RemoveDirectoryW(windowsTerminal.c_str()) != 0, "Could not remove Windows Terminal fixture");
    Check(RemoveDirectoryW(conemu.c_str()) != 0, "Could not remove ConEmu fixture");
    Check(RemoveDirectoryW(vendor.c_str()) != 0, "Could not remove vendor fixture");
    Check(RemoveDirectoryW(root.c_str()) != 0, "Could not remove fixture directory");
}

int wmain()
{
    try {
        TestCmderPath();
        TestPathBounds();
        TestPathEnvironmentExpansion();
        TestLegacyConfigurationMigration();
        TestArgumentParsing();
        Check(!overlappingEnvironmentExpansion, "Environment expansion used overlapping buffers");
        std::cout << "Launcher regression tests passed.\n";
        return 0;
    }
    catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
