#define WIN32_LEAN_AND_MEAN
#define STRICT
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <filesystem>
#include <string>
#include <vector>

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "uuid.lib")

#ifndef SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE
#define SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE 0x2
#endif

namespace fs = std::filesystem;

// Функция для вызова современного диалогового окна IFileOpenDialog
bool PickTargetFolder(HWND hWndParent, std::wstring& outPath) {
    IFileOpenDialog* pFileOpen = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pFileOpen));
    if (FAILED(hr)) return false;

    FILEOPENDIALOGOPTIONS opt;
    pFileOpen->GetOptions(&opt);
    pFileOpen->SetOptions(opt | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    pFileOpen->SetTitle(L"Выберите папку, для которой нужно создать символическую ссылку");

    hr = pFileOpen->Show(hWndParent);
    if (SUCCEEDED(hr)) {
        IShellItem* pItem = nullptr;
        hr = pFileOpen->GetResult(&pItem);
        if (SUCCEEDED(hr)) {
            PWSTR pszPath = nullptr;
            hr = pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszPath);
            if (SUCCEEDED(hr)) {
                outPath = pszPath;
                CoTaskMemFree(pszPath);
            }
            pItem->Release();
        }
    }
    pFileOpen->Release();
    return SUCCEEDED(hr);
}

// Запуск процесса с повышением прав через UAC для создания симлинка
bool CreateSymbolicLinkElevated(const std::wstring& exePath, const std::wstring& linkPath, const std::wstring& targetPath, std::wstring& errorMessage) {
    std::wstring params = L"--create-symlink \"" + linkPath + L"\" \"" + targetPath + L"\"";
    
    SHELLEXECUTEINFOW sei = { sizeof(sei) };
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas"; // Вызов окна подтверждения UAC
    sei.lpFile = exePath.c_str();
    sei.lpParameters = params.c_str();
    sei.nShow = SW_HIDE;

    if (!ShellExecuteExW(&sei)) {
        DWORD err = GetLastError();
        if (err == ERROR_CANCELLED) {
            errorMessage = L"Создание отменено пользователем (отказ в UAC).";
        } else {
            errorMessage = L"Ошибка при повышении прав: " + std::to_wstring(err);
        }
        return false;
    }

    if (sei.hProcess) {
        WaitForSingleObject(sei.hProcess, INFINITE);
        DWORD exitCode = 1;
        GetExitCodeProcess(sei.hProcess, &exitCode);
        CloseHandle(sei.hProcess);
        if (exitCode == 0) {
            return true;
        }
        errorMessage = L"Не удалось создать ссылку в процессе с повышенными правами.";
        return false;
    }
    return false;
}

// Создание ссылки: сначала без UAC (если Developer Mode), при необходимости через UAC
bool CreateLink(const std::wstring& exePath, const std::wstring& linkPath, const std::wstring& targetPath, std::wstring& errorMessage) {
    // 1. Пробуем создать без UAC (работает, если включен Windows Developer Mode или уже есть права)
    DWORD flags = SYMBOLIC_LINK_FLAG_DIRECTORY | SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE;
    if (CreateSymbolicLinkW(linkPath.c_str(), targetPath.c_str(), flags)) {
        return true;
    }

    DWORD err = GetLastError();

    // 2. Если прав недостаточно (ERROR_PRIVILEGE_NOT_HELD == 1314), запрашиваем UAC
    if (err == ERROR_PRIVILEGE_NOT_HELD || err == ERROR_ACCESS_DENIED) {
        return CreateSymbolicLinkElevated(exePath, linkPath, targetPath, errorMessage);
    }

    // Другая ошибка (например, некорректный путь)
    LPWSTR pBuffer = nullptr;
    FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        NULL, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        (LPWSTR)&pBuffer, 0, NULL
    );
    if (pBuffer) {
        errorMessage = pBuffer;
        LocalFree(pBuffer);
    } else {
        errorMessage = L"Код ошибки: " + std::to_wstring(err);
    }
    return false;
}

// Установка в контекстное меню (HKCU - не требует прав администратора при установке)
bool RegisterContextMenu(const std::wstring& exePath) {
    const wchar_t* subKeys[] = {
        L"Software\\Classes\\Directory\\Background\\shell\\CreateSymlinkHere",
        L"Software\\Classes\\Directory\\shell\\CreateSymlinkHere"
    };

    std::wstring cmd = L"\"" + exePath + L"\" \"%V\"";
    std::wstring icon = L"shell32.dll,264"; // значок папки со ссылкой
    std::wstring menuText = L"Создать символическую ссылку здесь...";

    for (const auto& subKey : subKeys) {
        HKEY hKey;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, subKey, 0, NULL, 0, KEY_WRITE, NULL, &hKey, NULL) == ERROR_SUCCESS) {
            RegSetValueExW(hKey, NULL, 0, REG_SZ, (const BYTE*)menuText.c_str(), (DWORD)((menuText.size() + 1) * sizeof(wchar_t)));
            RegSetValueExW(hKey, L"Icon", 0, REG_SZ, (const BYTE*)icon.c_str(), (DWORD)((icon.size() + 1) * sizeof(wchar_t)));
            
            HKEY hCmdKey;
            std::wstring cmdSubKey = std::wstring(subKey) + L"\\command";
            if (RegCreateKeyExW(HKEY_CURRENT_USER, cmdSubKey.c_str(), 0, NULL, 0, KEY_WRITE, NULL, &hCmdKey, NULL) == ERROR_SUCCESS) {
                RegSetValueExW(hCmdKey, NULL, 0, REG_SZ, (const BYTE*)cmd.c_str(), (DWORD)((cmd.size() + 1) * sizeof(wchar_t)));
                RegCloseKey(hCmdKey);
            }
            RegCloseKey(hKey);
        } else {
            return false;
        }
    }
    return true;
}

// Удаление из контекстного меню
bool UnregisterContextMenu() {
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\Directory\\Background\\shell\\CreateSymlinkHere");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\Directory\\shell\\CreateSymlinkHere");
    return true;
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR pCmdLine, int nCmdShow) {
    (void)hInstance;
    (void)nCmdShow;

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    // Внутренний вызов из-под UAC администратора
    if (argc >= 4 && std::wstring(argv[1]) == L"--create-symlink") {
        std::wstring link = argv[2];
        std::wstring target = argv[3];
        BOOL ok = CreateSymbolicLinkW(link.c_str(), target.c_str(), SYMBOLIC_LINK_FLAG_DIRECTORY);
        LocalFree(argv);
        return ok ? 0 : 1;
    }

    // Получаем путь к текущему exe
    wchar_t exeBuffer[MAX_PATH];
    GetModuleFileNameW(NULL, exeBuffer, MAX_PATH);
    std::wstring exePath = exeBuffer;

    // Обработка параметров установки / удаления
    if (argc >= 2) {
        std::wstring arg = argv[1];
        if (arg == L"--install" || arg == L"-i") {
            if (RegisterContextMenu(exePath)) {
                MessageBoxW(NULL, L"Успешно добавлено в контекстное меню Проводника!\n(Пункт: 'Создать символическую ссылку здесь...')", L"QuickSymlink", MB_OK | MB_ICONINFORMATION);
            } else {
                MessageBoxW(NULL, L"Не удалось зарегистрировать пункт в реестре.", L"Ошибка", MB_OK | MB_ICONERROR);
            }
            LocalFree(argv);
            return 0;
        }
        if (arg == L"--uninstall" || arg == L"-u") {
            UnregisterContextMenu();
            MessageBoxW(NULL, L"Удалено из контекстного меню.", L"QuickSymlink", MB_OK | MB_ICONINFORMATION);
            LocalFree(argv);
            return 0;
        }
    }

    // Определяем директорию, где было вызвано контекстное меню
    std::wstring currentFolder;
    if (argc >= 2 && argv[1][0] != L'-') {
        currentFolder = argv[1];
    } else {
        wchar_t cwd[MAX_PATH];
        GetCurrentDirectoryW(MAX_PATH, cwd);
        currentFolder = cwd;
    }
    LocalFree(argv);

    if (currentFolder.empty() || !fs::exists(currentFolder)) {
        MessageBoxW(NULL, L"Не удалось определить текущую директорию.", L"Ошибка", MB_OK | MB_ICONERROR);
        return 1;
    }

    // Инициализация COM для диалога выбора папки
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (FAILED(hr)) return 1;

    std::wstring targetFolder;
    if (PickTargetFolder(NULL, targetFolder)) {
        if (!targetFolder.empty()) {
            try {
                fs::path target(targetFolder);
                fs::path current(currentFolder);
                std::wstring folderName = target.filename().wstring();

                fs::path linkPath = current / folderName;

                if (fs::exists(linkPath)) {
                    std::wstring msg = L"В текущей папке уже существует объект с именем:\n" + folderName + L"\n\nОтмена операции.";
                    MessageBoxW(NULL, msg.c_str(), L"Конфликт имен", MB_OK | MB_ICONWARNING);
                } else {
                    std::wstring errMsg;
                    if (CreateLink(exePath, linkPath.wstring(), target.wstring(), errMsg)) {
                        // Оповещаем Проводник об обновлении содержимого папки
                        SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATHW, currentFolder.c_str(), NULL);
                    } else {
                        if (!errMsg.empty()) {
                            std::wstring msg = L"Не удалось создать символическую ссылку.\n\n" + errMsg;
                            MessageBoxW(NULL, msg.c_str(), L"Ошибка", MB_OK | MB_ICONERROR);
                        }
                    }
                }
            } catch (const std::exception& ex) {
                std::string err = ex.what();
                MessageBoxA(NULL, err.c_str(), "Исключение", MB_OK | MB_ICONERROR);
            }
        }
    }

    CoUninitialize();
    return 0;
}
