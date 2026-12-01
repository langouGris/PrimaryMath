#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <wininet.h>

#include <cstring>
#include <exception>
#include <memory>
#include <string>
#include <vector>

namespace {
constexpr wchar_t title[] = L"皖西数境 · 北师大版（安徽六安）";
constexpr wchar_t subtitle[] = L"小学数学应用题与小升初动画仿真";
constexpr wchar_t appFolder[] = L"BeishiLuAnMathLab";
constexpr wchar_t lessonName[] = L"Beishi_LuAn_PrimaryMath_Lab";

constexpr int openApp = 101;
constexpr int openBrowser = 102;
constexpr int exportLesson = 103;
constexpr int openFolder = 104;

struct WinError {
    std::wstring action;
    DWORD code;
};

[[noreturn]] void fail(const std::wstring& action, DWORD code = GetLastError()) {
    throw WinError{action, code};
}

std::wstring errorText(const WinError& error) {
    wchar_t reason[512]{};
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                   nullptr, error.code, 0, reason, ARRAYSIZE(reason), nullptr);
    return error.action + L"失败（错误代码 " + std::to_wstring(error.code) +
           L"）。\n" + reason;
}

struct FreeTaskMemory {
    void operator()(wchar_t* value) const { CoTaskMemFree(value); }
};

std::wstring knownFolder(REFKNOWNFOLDERID id, const wchar_t* label) {
    PWSTR path = nullptr;
    HRESULT result = SHGetKnownFolderPath(id, 0, nullptr, &path);
    std::unique_ptr<wchar_t, FreeTaskMemory> owner(path);
    if (FAILED(result)) fail(std::wstring(L"查找") + label, static_cast<DWORD>(result));
    return path;
}

std::wstring join(const std::wstring& folder, const std::wstring& leaf) {
    return folder.back() == L'\\' ? folder + leaf : folder + L"\\" + leaf;
}

void ensureDirectory(const std::wstring& path) {
    if (CreateDirectoryW(path.c_str(), nullptr)) return;
    DWORD error = GetLastError();
    if (error == ERROR_ALREADY_EXISTS) {
        DWORD attrs = GetFileAttributesW(path.c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY)) return;
    }
    fail(L"创建文件夹\n" + path + L"\n", error);
}

std::wstring dataDirectory() {
    auto path = join(knownFolder(FOLDERID_LocalAppData, L"本地应用数据目录"), appFolder);
    ensureDirectory(path);
    return path;
}

struct File {
    explicit File(HANDLE value) : handle(value) {}
    ~File() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    HANDLE handle;
};

struct Lesson {
    const void* bytes;
    DWORD size;
};

Lesson loadLesson(HINSTANCE module) {
    HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(101), MAKEINTRESOURCEW(10));
    if (!resource) fail(L"查找内嵌课件");
    DWORD size = SizeofResource(module, resource);
    HGLOBAL memory = LoadResource(module, resource);
    if (!memory || size == 0) fail(L"读取内嵌课件", ERROR_RESOURCE_DATA_NOT_FOUND);
    const void* bytes = LockResource(memory);
    if (!bytes) fail(L"读取内嵌课件", ERROR_RESOURCE_DATA_NOT_FOUND);
    return {bytes, size};
}

bool sameLesson(const std::wstring& path, const Lesson& lesson) {
    File file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                         nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (file.handle == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file.handle, &size) || size.QuadPart != lesson.size) return false;
    std::vector<char> bytes(lesson.size);
    DWORD count = 0;
    return ReadFile(file.handle, bytes.data(), lesson.size, &count, nullptr) &&
           count == lesson.size && std::memcmp(bytes.data(), lesson.bytes, count) == 0;
}

struct TemporaryFile {
    std::wstring path;
    ~TemporaryFile() { if (!path.empty()) DeleteFileW(path.c_str()); }
};

// Publish a complete file in one rename, without replacing an existing file.
std::wstring saveLesson(const std::wstring& directory, const Lesson& lesson) {
    TemporaryFile temp;
    for (unsigned i = 1; i <= 100; ++i) {
        std::wstring leaf = lessonName;
        if (i > 1) leaf += L" (" + std::to_wstring(i) + L")";
        const auto path = join(directory, leaf + L".html");
        if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (sameLesson(path, lesson)) return path;
            continue;
        }
        DWORD error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND) fail(L"检查课件路径\n" + path + L"\n", error);
        if (temp.path.empty()) {
            GUID guid{};
            HRESULT result = CoCreateGuid(&guid);
            if (FAILED(result)) fail(L"创建课件临时文件名", static_cast<DWORD>(result));
            wchar_t identifier[40]{};
            StringFromGUID2(guid, identifier, ARRAYSIZE(identifier));
            const auto temporaryPath = join(directory, std::wstring(L".PrimaryMath-") + identifier + L".tmp");
            File file(CreateFileW(temporaryPath.c_str(), GENERIC_WRITE, 0, nullptr,
                                  CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
            if (file.handle == INVALID_HANDLE_VALUE) fail(L"创建课件临时文件\n" + temporaryPath + L"\n");
            temp.path = temporaryPath;
            DWORD written = 0;
            if (!WriteFile(file.handle, lesson.bytes, lesson.size, &written, nullptr)) fail(L"写入离线课件");
            if (written != lesson.size) fail(L"写入离线课件", ERROR_WRITE_FAULT);
            if (!FlushFileBuffers(file.handle)) fail(L"保存离线课件");
        }
        if (MoveFileExW(temp.path.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH)) {
            temp.path.clear();
            return path;
        }
        error = GetLastError();
        if (error != ERROR_ALREADY_EXISTS && error != ERROR_FILE_EXISTS) fail(L"保存课件\n" + path + L"\n", error);
        if (sameLesson(path, lesson)) return path;
    }
    fail(L"生成可用的课件文件名", ERROR_FILE_EXISTS);
}

void shellOpen(HWND parent, const std::wstring& path) {
    SHELLEXECUTEINFOW options{};
    options.cbSize = sizeof(options);
    options.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    options.hwnd = parent;
    options.lpVerb = L"open";
    options.lpFile = path.c_str();
    options.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&options)) fail(L"打开\n" + path + L"\n");
}

std::wstring browserPath(const wchar_t* executable) {
    const auto key = std::wstring(L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\") + executable;
    for (auto root : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
        for (REGSAM view : {KEY_WOW64_64KEY, KEY_WOW64_32KEY}) {
            HKEY entry;
            if (RegOpenKeyExW(root, key.c_str(), 0, KEY_QUERY_VALUE | view, &entry) != ERROR_SUCCESS) continue;
            wchar_t path[32768];
            DWORD size = sizeof(path);
            LSTATUS result = RegGetValueW(entry, nullptr, nullptr, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ,
                                         nullptr, path, &size);
            RegCloseKey(entry);
            if (result != ERROR_SUCCESS) continue;
            DWORD attrs = GetFileAttributesW(path);
            if (attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY)) return path;
        }
    }
    return {};
}

bool launchApp(const std::wstring& directory, const std::wstring& path) {
    wchar_t url[INTERNET_MAX_URL_LENGTH]{};
    DWORD size = ARRAYSIZE(url);
    if (FAILED(UrlCreateFromPathW(path.c_str(), url, &size, 0))) return false;

    struct Browser { const wchar_t* executable; const wchar_t* profile; };
    const Browser browsers[] = {
        {L"msedge.exe", L"UserData"},
        {L"chrome.exe", L"UserDataChrome"},
    };
    for (const auto& browser : browsers) {
        const auto executable = browserPath(browser.executable);
        if (executable.empty()) continue;
        const auto profile = join(directory, browser.profile);
        ensureDirectory(profile);
        std::wstring command = L"\"" + executable + L"\" --app=\"" + url +
                               L"\" --user-data-dir=\"" + profile +
                               L"\" --window-size=1380,880 --no-first-run --no-default-browser-check";
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(executable.c_str(), &command[0], nullptr, nullptr, FALSE,
                            0, nullptr, nullptr, &startup, &process)) continue;
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return true;
    }
    return false;
}

struct Console {
    Lesson lesson;
    bool launchPending = true;

    void status(HWND dialog, const wchar_t* text) const {
        SendMessageW(dialog, TDM_SET_ELEMENT_TEXT, TDE_FOOTER, reinterpret_cast<LPARAM>(text));
    }

    void perform(HWND dialog, int command) const {
        switch (command) {
        case openApp:
        case openBrowser: {
            const auto directory = dataDirectory();
            const auto path = saveLesson(directory, lesson);
            if (command == openApp && launchApp(directory, path)) {
                status(dialog, L"已启动独立课件窗口。");
            } else {
                shellOpen(dialog, path);
                status(dialog, L"已用默认浏览器打开课件。");
            }
            break;
        }
        case exportLesson: {
            const auto desktop = knownFolder(FOLDERID_Desktop, L"桌面目录");
            const auto path = saveLesson(desktop, lesson);
            status(dialog, L"离线课件已保存到桌面。");
            MessageBoxW(dialog, path.c_str(), L"离线课件已保存到桌面", MB_OK | MB_ICONINFORMATION);
            break;
        }
        case openFolder:
            shellOpen(dialog, dataDirectory());
            break;
        }
    }
};

HRESULT CALLBACK dialogCallback(HWND dialog, UINT notification, WPARAM value, LPARAM, LONG_PTR data) {
    auto& console = *reinterpret_cast<Console*>(data);
    const bool startup = notification == TDN_TIMER && console.launchPending;
    if (!startup && notification != TDN_BUTTON_CLICKED) return S_OK;
    const int command = startup ? openApp : static_cast<int>(value);
    if (command == IDCANCEL || command == IDCLOSE) return S_OK;
    console.launchPending = false;
    try {
        console.perform(dialog, command);
    } catch (const WinError& error) {
        console.status(dialog, L"操作未完成。请根据提示处理后重试。");
        MessageBoxW(dialog, errorText(error).c_str(), title, MB_OK | MB_ICONERROR);
    } catch (const std::exception&) {
        console.status(dialog, L"操作未完成，请重试。");
        MessageBoxW(dialog, L"处理课件时发生错误。", title, MB_OK | MB_ICONERROR);
    }
    return startup ? S_OK : S_FALSE;
}
}  // namespace

int WINAPI wWinMain(HINSTANCE module, HINSTANCE, PWSTR, int) {
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    int exitCode = 0;
    try {
        Console console{loadLesson(module)};
        const TASKDIALOG_BUTTON buttons[] = {
            {openApp, L"打开互动课件\n启动独立课件窗口"},
            {openBrowser, L"用默认浏览器打开"},
            {exportLesson, L"导出离线 HTML 到桌面"},
            {openFolder, L"打开本地课件与存档目录"},
        };
        TASKDIALOGCONFIG config{};
        config.cbSize = sizeof(config);
        config.hInstance = module;
        config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_USE_COMMAND_LINKS | TDF_CALLBACK_TIMER;
        config.dwCommonButtons = TDCBF_CLOSE_BUTTON;
        config.pszWindowTitle = title;
        config.pszMainIcon = MAKEINTRESOURCEW(1);
        config.pszMainInstruction = L"教师控制台";
        config.pszContent = subtitle;
        config.cButtons = ARRAYSIZE(buttons);
        config.pButtons = buttons;
        config.nDefaultButton = openApp;
        config.pszFooter = L"正在准备离线课件…";
        config.pfCallback = dialogCallback;
        config.lpCallbackData = reinterpret_cast<LONG_PTR>(&console);
        HRESULT result = TaskDialogIndirect(&config, nullptr, nullptr, nullptr);
        if (FAILED(result)) fail(L"显示教师控制台", static_cast<DWORD>(result));
    } catch (const WinError& error) {
        MessageBoxW(nullptr, errorText(error).c_str(), title, MB_OK | MB_ICONERROR);
        exitCode = 1;
    } catch (const std::exception&) {
        MessageBoxW(nullptr, L"启动时发生错误。", title, MB_OK | MB_ICONERROR);
        exitCode = 1;
    }
    if (SUCCEEDED(com)) CoUninitialize();
    return exitCode;
}

