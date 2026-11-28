#include <iostream>
#include <iomanip>
#include <thread>
#include <chrono>
#include <vector>
#include <mutex>
#include <Windows.h>
#include <Psapi.h>
#include "Memory.hpp"
#include "Glow.hpp"

bool g_enabled = true;
std::thread* g_glowThread = nullptr;
std::mutex g_cleanupMutex;
bool g_cleaned_up = false;

void CleanupEverything() {
    std::lock_guard<std::mutex> lock(g_cleanupMutex);
    
    if (!g_cleaned_up) {
        g_enabled = false;
        
        std::cout << "[+] Завершение потока Glow...\n";
        if (g_glowThread && g_glowThread->joinable()) {
            g_glowThread->join();
        }

        std::cout << "[+] Очистка хэндлов и драйвера (hijacking::exit)...\n";
        hijacking::exit(false);
        
        g_cleaned_up = true;
        std::cout << "[+] Очистка успешно завершена.\n";
    }
}

BOOL WINAPI ConsoleCtrlHandler(DWORD dwCtrlType) {
    switch (dwCtrlType) {
        case CTRL_CLOSE_EVENT:
        case CTRL_C_EVENT:
        case CTRL_BREAK_EVENT:
            std::cout << "[!] Получен сигнал закрытия консоли. Выполняем очистку...\n";
            CleanupEverything();
            ExitProcess(0); 
            return TRUE;
    }
    return FALSE;
}

uintptr_t GetModuleBaseAddress(DWORD pid, const wchar_t* moduleName) {
    if (!pid || !moduleName) return 0;

    HANDLE hProcess = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!hProcess) return 0;

    uintptr_t moduleBase = 0;
    DWORD needed = 0;

    if (EnumProcessModulesEx(hProcess, nullptr, 0, &needed, LIST_MODULES_ALL) && needed > 0) {
        size_t count = needed / sizeof(HMODULE);
        std::vector<HMODULE> modules(count);

        if (EnumProcessModulesEx(hProcess, modules.data(), needed, &needed, LIST_MODULES_ALL)) {
            size_t actualCount = needed / sizeof(HMODULE);
            wchar_t baseName[MAX_PATH]{};

            for (size_t i = 0; i < actualCount; ++i) {
                if (GetModuleBaseNameW(hProcess, modules[i], baseName, static_cast<DWORD>(std::size(baseName)))) {
                    if (_wcsicmp(baseName, moduleName) == 0) {
                        moduleBase = reinterpret_cast<uintptr_t>(modules[i]);
                        break;
                    }
                }
            }
        }
    }

    CloseHandle(hProcess);
    return moduleBase;
}

void PrintLogo() {
    SetConsoleOutputCP(CP_UTF8);
    
    std::cout << R"(
    ██╗    ██╗ █████╗ ██╗  ██╗ ██████╗██╗  ██╗███████╗ █████╗ ████████╗███████╗
    ██║    ██║██╔══██╗╚██╗██╔╝██╔════╝██║  ██║██╔════╝██╔══██╗╚══██╔══╝██╔════╝
    ██║ █╗ ██║███████║ ╚███╔╝ ██║     ███████║█████╗  ███████║   ██║   ███████╗
    ██║███╗██║██╔══██║ ██╔██╗ ██║     ██╔══██║██╔══╝  ██╔══██║   ██║   ╚════██║
    ╚███╔███╔╝██║  ██║██╔╝ ██╗╚██████╗██║  ██║███████╗██║  ██║   ██║   ███████║
     ╚══╝╚══╝ ╚═╝  ╚═╝╚═╝  ╚═╝ ╚═════╝╚═╝  ╚═╝╚══════╝╚═╝  ╚═╝   ╚═╝   ╚══════╝
    )" << '\n';
    
    std::cout << "Made by Waxby\n\n";
}

int main() {
    if (!SetConsoleCtrlHandler(ConsoleCtrlHandler, TRUE)) {
        std::cerr << "[-] Ошибка: не удалось установить обработчик событий консоли.\n";
        return 1;
    }
    
    PrintLogo();

    DWORD pid = 0;
    uintptr_t client_dll_base = 0;
    bool window_found_logged = false;
    bool module_fail_logged = false;

    while (true) {
        if(hijacking::init(WRITE | READ, "Counter-Strike 2", false) != 1) {
            break;
        }
        
        if (HWND hwnd = FindWindowA(nullptr, "Counter-Strike 2")) {
            GetWindowThreadProcessId(hwnd, &pid);
        }

        if (pid && !window_found_logged) {
            std::cout << "[+] Process found! PID: " << pid << "\n";
            window_found_logged = true;
        }

        if (pid) {
            client_dll_base = GetModuleBaseAddress(pid, L"client.dll");
            if (client_dll_base) {
                std::cout << "[+] client.dll found! Base: 0x"
                          << std::hex << std::uppercase << client_dll_base
                          << std::dec << "\n";
                break;
            } else if (!module_fail_logged) {
                std::cout << "[~] Waiting for client.dll to load...\n";
                module_fail_logged = true;
            }
        } else if (window_found_logged || module_fail_logged) {
            std::cout << "[-] Game window lost, searching again...\n";
            pid = 0;
            client_dll_base = 0;
            window_found_logged = false;
            module_fail_logged = false;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    }

    std::cout << "[+] Starting Glow thread (press END to exit)...\n";

    std::thread glow_thread([&]() {
        Glow glow(client_dll_base, g_enabled);
    });
    g_glowThread = &glow_thread;

    while (g_enabled) {
        if (GetAsyncKeyState(VK_END) & 1) {
            std::cout << "[!] END key pressed, shutting down...\n";
            g_enabled = false;
        }

        if (!FindWindowA(nullptr, "Counter-Strike 2")) {
            std::cout << "[-] Game window closed, shutting down...\n";
            g_enabled = false;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    CleanupEverything();
    
    std::cout << "[+] Exited cleanly.\n";
    return 0;
}