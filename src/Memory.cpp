#include "Memory.hpp"

#include "shellcode/shellcodeRead.h"
#include "shellcode/shellcodeWrite.h"

DWORD targetPid = 0;
NTSTATUS status = 0;
uintptr_t readBufferAddress = 0;
uintptr_t writeBufferAddress = 0;
uintptr_t structAddress = 0;
LPVOID shellCodeReadRegion = 0;
LPVOID shellCodeWriteRegion = 0;
LPVOID readBufferRegion = 0;
LPVOID writeBufferRegion = 0;
LPVOID structRegion = 0;
HANDLE readThread = 0;
HANDLE writeThread = 0;

bool hijacking::enableSeDebugPrivilege() {
    HANDLE hToken;
    TOKEN_PRIVILEGES tp = { 1 };
    if(!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &hToken)) return false;
    LookupPrivilegeValue(NULL, "SeDebugPrivilege", &tp.Privileges[0].Luid);
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    AdjustTokenPrivileges(hToken, FALSE, &tp, sizeof(tp), NULL, NULL);
    CloseHandle(hToken);
    return GetLastError() == ERROR_SUCCESS;
}

int hijacking::findProcessWithHandle(ULONG accessMask, LPCSTR windowName, DWORD* processPIDBuffer, HANDLE* duplicatedHandleBuffer, USHORT* originalHandleValue){
    HWND hwnd = FindWindowA(nullptr, windowName);
    if(!hwnd) return 0;

    DWORD windowPid;
    GetWindowThreadProcessId(hwnd, &windowPid);

    if(!windowPid)
        return 0;

    HMODULE hNtdll = GetModuleHandleA("ntdll.dll");
    fn_NtQuerySystemInformation NtQuerySystemInformation = (fn_NtQuerySystemInformation)GetProcAddress(hNtdll, "NtQuerySystemInformation");
    fn_NtOpenProcess NtOpenProcess = (fn_NtOpenProcess)GetProcAddress(hNtdll, "NtOpenProcess");
    fn_NtClose NtClose = (fn_NtClose)GetProcAddress(hNtdll, "NtClose");

    BYTE buffer[1048576];
    status = NtQuerySystemInformation(0x10, buffer, sizeof(buffer), NULL);
    if(STATUS_SUCCESS != status)
        return 0;

    SYSTEM_HANDLE_INFORMATION* SystemHandleInformation = (SYSTEM_HANDLE_INFORMATION*)buffer;

    for(int i = 0; i < SystemHandleInformation->Count; i++) {
        if((SystemHandleInformation->Handles[i].GrantedAccess & accessMask) == accessMask) {
            HANDLE handle = NULL;
            
            CLIENT_ID cid = {};
            cid.UniqueProcess = (HANDLE)(ULONG_PTR)SystemHandleInformation->Handles[i].UniqueProcessId;
            cid.UniqueThread = NULL;

            OBJECT_ATTRIBUTES oa = {};
            InitializeObjectAttributes(&oa, NULL, 0, NULL, NULL);

            status = NtOpenProcess(&handle, PROCESS_ALL_ACCESS, &oa, &cid);
            if(STATUS_SUCCESS != status || handle == NULL) {
                continue; 
            }

            HANDLE duplicatedHandle = NULL;
            BOOL dupOk = DuplicateHandle(handle, 
                (HANDLE)(ULONG_PTR)SystemHandleInformation->Handles[i].HandleValue, 
                GetCurrentProcess(), 
                &duplicatedHandle, 
                0, 
                FALSE, 
                DUPLICATE_SAME_ACCESS
            );

            if(dupOk && duplicatedHandle) {
                if(GetProcessId(duplicatedHandle) == windowPid) {
                    if(duplicatedHandleBuffer)
                        *duplicatedHandleBuffer = duplicatedHandle;

                    if(processPIDBuffer)
                        *processPIDBuffer = SystemHandleInformation->Handles[i].UniqueProcessId;

                    if(originalHandleValue)
                        *originalHandleValue = SystemHandleInformation->Handles[i].HandleValue;
                        
                    targetPid = SystemHandleInformation->Handles[i].UniqueProcessId;
                    
                    NtClose(handle);
                    return 1;
                }
                CloseHandle(duplicatedHandle);
            }
            NtClose(handle);
        }
    }
    return 0;
} 

int hijacking::findAddressWithHandle(HANDLE handle, DWORD pid, uintptr_t* foundAtAddress, LPCSTR windowName) {
    HANDLE targetHandle = OpenProcess(PROCESS_ALL_ACCESS, false, pid);

    SYSTEM_INFO sysInfo;
    ULONG_PTR address = (ULONG_PTR)sysInfo.lpMinimumApplicationAddress;
    ULONG_PTR maxAddress = (ULONG_PTR)sysInfo.lpMaximumApplicationAddress;

    MEMORY_BASIC_INFORMATION mbi;
    std::vector<BYTE> buffer;

    HWND gameHWND = FindWindowA(nullptr, windowName);

    if(!gameHWND)
        return 0;

    DWORD gamePID;
    GetWindowThreadProcessId(gameHWND, &gamePID);

    if(!gamePID)
        return 0;

    while(address < maxAddress){
        VirtualQueryEx(targetHandle, (LPCVOID)address, &mbi, sizeof(mbi));

        if(mbi.State == MEM_COMMIT && !(mbi.Protect & PAGE_GUARD) && !(mbi.Protect & PAGE_NOACCESS)) {
            buffer.resize(mbi.RegionSize);
            SIZE_T bytesRead = 0;

            for (SIZE_T i = 0; i + sizeof(ULONG_PTR) <= bytesRead; i += sizeof(ULONG_PTR)) {
                HANDLE found = *(HANDLE*)(buffer.data() + i);

                if(found == handle) {
                    HANDLE dupedHandle = NULL;
                    BOOL ok = DuplicateHandle(targetHandle, found, GetCurrentProcess(), &dupedHandle, 0, FALSE, DUPLICATE_SAME_ACCESS);

                     if(ok && dupedHandle){ 
                        if(gamePID == GetProcessId(dupedHandle)){
                            if(foundAtAddress){
                                *foundAtAddress = address + i;

                                CloseHandle(dupedHandle); 
                                CloseHandle(targetHandle);
                                return 1;
                            }
                        }
                        CloseHandle(dupedHandle); 
                    }
                }
            }
        }
        address += mbi.RegionSize;
    }

    CloseHandle(targetHandle);
    return 0;
}

int hijacking::prepareCodeInjection(DWORD pid, LPVOID* rShellCodeBaseAddress, LPVOID* wShellCodeBaseAddress, LPVOID* rBufferBaseAddress, LPVOID* wBufferBaseAddress, LPVOID* structBaseAddress) {
    HANDLE targetHandle = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid);

    shellCodeReadRegion = VirtualAllocEx(targetHandle, NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    shellCodeWriteRegion = VirtualAllocEx(targetHandle, NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); 
    readBufferRegion = VirtualAllocEx(targetHandle, NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); 
    writeBufferRegion = VirtualAllocEx(targetHandle, NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); 
    structRegion = VirtualAllocEx(targetHandle, NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); 

    if(!shellCodeReadRegion || !shellCodeWriteRegion || !readBufferRegion || !writeBufferRegion || !structRegion) 
        return 0;

    readBufferAddress = (uintptr_t)readBufferRegion;
    writeBufferAddress = (uintptr_t)writeBufferRegion;
    structAddress = (uintptr_t)structRegion;

    if(rShellCodeBaseAddress)
        *rShellCodeBaseAddress = shellCodeReadRegion;

    if(wShellCodeBaseAddress)
        *wShellCodeBaseAddress = shellCodeWriteRegion;

    if(rBufferBaseAddress)
        *rBufferBaseAddress = readBufferRegion;
        
    if(wBufferBaseAddress)
        *wBufferBaseAddress = writeBufferRegion;

    if(structBaseAddress)
        *structBaseAddress = structRegion;
    
    CloseHandle(targetHandle);
    return 1;    
}

int hijacking::load(DWORD pid, uintptr_t readShellCodeBaseAddress, uintptr_t handleAddress, uintptr_t readBufferAddress, uintptr_t structBaseAddress, uintptr_t writeShellCodeBaseAddress, uintptr_t writeBufferAddress) {
    HANDLE targetHandle = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid);

    if(!WriteProcessMemory(targetHandle, (LPVOID)readShellCodeBaseAddress, bin_shellcodeRead_bin, bin_shellcodeRead_bin_len, 0))
        return 0;

    if(!WriteProcessMemory(targetHandle, (LPVOID)writeShellCodeBaseAddress, bin_shellcodeWrite_bin, bin_shellcodeWrite_bin_len, 0))
        return 0;

    HMODULE ntdll = GetModuleHandleA("ntdll.dll");
    payloadStruct pd = {};
    pd.handleAddress = handleAddress;

    pd.readBuffer = readBufferAddress;
    pd.readSignal = 0;
    pd.read = (fnNtReadVirtualMemory_t) GetProcAddress(ntdll, "NtReadVirtualMemory");

    pd.writeBuffer = writeBufferAddress;
    pd.writeSignal = 0;
    pd.write = (fnNtWriteVirtualMemory_t) GetProcAddress(ntdll, "NtWriteVirtualMemory");

    if(!WriteProcessMemory(targetHandle, (LPVOID)structBaseAddress, &pd, sizeof(pd), 0))
        return 0;

    readThread = CreateRemoteThread(targetHandle, NULL, 0, (LPTHREAD_START_ROUTINE)readShellCodeBaseAddress, (LPVOID)structBaseAddress, 0, NULL);
    writeThread = CreateRemoteThread(targetHandle, NULL, 0, (LPTHREAD_START_ROUTINE)writeShellCodeBaseAddress, (LPVOID)structBaseAddress, 0, NULL);

    CloseHandle(targetHandle);

    if(!readThread || !writeThread)
        return 0;

    return 1;
}

uintptr_t hijacking::pread(DWORD pid, uintptr_t address, uintptr_t addressOfReadBuffer, uintptr_t structBaseAddress, SIZE_T size) {
    HANDLE targetHandle = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid);

    payloadStruct pd = {};
    ReadProcessMemory(targetHandle, (LPVOID)structBaseAddress, &pd, sizeof(pd), 0);
    pd.targetAddress = address;
    pd.readSignal = 1;
    pd.size = size;
    WriteProcessMemory(targetHandle, (LPVOID)structBaseAddress, &pd, sizeof(pd), 0);

    int signal = 1;
    while(signal){
        ReadProcessMemory(targetHandle, (LPVOID)structBaseAddress, &pd, sizeof(pd), 0);
        signal = pd.readSignal;
    }

     uintptr_t result;
    
    if(ReadProcessMemory(targetHandle, (LPVOID)addressOfReadBuffer, &result, size, 0)){
        CloseHandle(targetHandle);
        return result;
    }

    CloseHandle(targetHandle);
    return 0;
}

uintptr_t hijacking::pwrite(DWORD pid, uintptr_t address, uintptr_t valueToWrite, uintptr_t addressOfWriteBuffer, uintptr_t structBaseAddress, SIZE_T size) {
    HANDLE targetHandle = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid);

    WriteProcessMemory(targetHandle, (LPVOID)addressOfWriteBuffer, &valueToWrite, size, 0);

    payloadStruct pd = {};
    ReadProcessMemory(targetHandle, (LPVOID)structBaseAddress, &pd, sizeof(pd), 0);
    pd.targetAddress = address;
    pd.writeSignal = 1;
    pd.size = size;
    WriteProcessMemory(targetHandle, (LPVOID)structBaseAddress, &pd, sizeof(pd), 0);

    int signal = 1;
    while(signal){
        ReadProcessMemory(targetHandle, (LPVOID)structBaseAddress, &pd, sizeof(pd), 0);
        signal = pd.writeSignal;
    }

    CloseHandle(targetHandle);
    return 1;
}

int hijacking::init(ULONG accessMask, LPCSTR windowName, bool debug) {
    if(!enableSeDebugPrivilege()){
        if(debug)
            std::cout << "failed at enabling privilege" << std::endl;

        return 2;
    }

    else if(debug) {
        std::cout << "privilege enabled" << std::endl;
    }

    DWORD targetProcessPID;
    USHORT originalHandle;
    if(!hijacking::findProcessWithHandle(accessMask, windowName, &targetProcessPID, 0, &originalHandle)){
        if(debug)
            std::cout << "failed at finding a process with the desired handle" << std::endl;

        return 3;
    }

    else if(debug){
        std::cout << "found the handle " << originalHandle << " in the process with PID " << targetProcessPID << std::endl; 
    }

    uintptr_t handleAddress;
    if(!hijacking::findAddressWithHandle((HANDLE)(uintptr_t)originalHandle, targetProcessPID, &handleAddress, windowName)){
        if(debug)
            std::cout << "failed at finding the address of the handle" << std::endl;

        return 4;
    }

     else if(debug){
        std::cout << "found the handle " << originalHandle << " in the address 0x" << std::hex << handleAddress << std::dec << " of the process with PID " << targetProcessPID << std::endl;
    }

    LPVOID readShellCodeBaseAddress, writeShellCodeBaseAddress, readBufferBaseAddress, writeBufferBaseAddress, structBaseAddress;
    if(!hijacking::prepareCodeInjection(targetProcessPID, &readShellCodeBaseAddress, &writeShellCodeBaseAddress, &readBufferBaseAddress, &writeBufferBaseAddress, &structBaseAddress)){
        if(debug)
            std::cout << "failed at preparing the code injection" << std::endl;
            
        return 5;
    }
        

    else if(debug){
        std::cout << "successfully allocated four memory pages in the process with PID " << targetProcessPID << std::endl;
        std::cout << "read shell code base address: " << readShellCodeBaseAddress << std::endl;
        std::cout << "write shell code base address: " << writeShellCodeBaseAddress << std::endl;
        std::cout << "read buffer base address: " << readBufferBaseAddress << std::endl;
        std::cout << "write buffer base address: " << writeBufferBaseAddress << std::endl;
        std::cout << "struct base address: " << structBaseAddress << std::endl;
    }

    if(!hijacking::load(targetProcessPID, (uintptr_t)readShellCodeBaseAddress, handleAddress, (uintptr_t)readBufferBaseAddress, (uintptr_t)structBaseAddress, (uintptr_t)writeShellCodeBaseAddress, uintptr_t(writeBufferBaseAddress))){
        if(debug)
            std::cout << "[payload] failed at injecting the payload" << std::endl;
        return 6;
    }
        

    else if(debug){
        std::cout << "[payload] successfully writted shell code" << std::endl;
        std::cout << "[payload] successfully writted struct" << std::endl;
        std::cout << "[payload] successfully created read and write threads" << std::endl;
        std::cout << "[payload] successfully injected" << std::endl;
    }

    return 1;
}

int hijacking::exit(bool debug){
    BOOL t1 = TerminateThread(readThread, 0);
    BOOL t2 = TerminateThread(writeThread, 0);
    if(debug) std::cout << "[exit] TerminateThread read: " << t1 << " write: " << t2 << std::endl;

    CloseHandle(readThread);
    CloseHandle(writeThread);

    HANDLE targetHandle = OpenProcess(PROCESS_ALL_ACCESS, false, targetPid);
    if(debug) std::cout << "[exit] OpenProcess: " << targetHandle << std::endl;

    BOOL f1 = VirtualFreeEx(targetHandle, shellCodeReadRegion, 0, MEM_RELEASE);
    BOOL f2 = VirtualFreeEx(targetHandle, shellCodeWriteRegion, 0, MEM_RELEASE);
    BOOL f3 = VirtualFreeEx(targetHandle, readBufferRegion, 0, MEM_RELEASE);
    BOOL f4 = VirtualFreeEx(targetHandle, writeBufferRegion, 0, MEM_RELEASE);
    BOOL f5 = VirtualFreeEx(targetHandle, structRegion, 0, MEM_RELEASE);
    if(debug) std::cout << "[exit] VirtualFreeEx: " << f1 << f2 << f3 << f4 << f5 << std::endl;

    CloseHandle(targetHandle);
    return 1;
}

uintptr_t hijacking::read(uintptr_t address, SIZE_T size) {
    uintptr_t result = hijacking::pread(targetPid, address, readBufferAddress, structAddress, size);
    return result;
}

uintptr_t hijacking::write(uintptr_t address, uintptr_t value, SIZE_T size) {
    uintptr_t result = hijacking::pwrite(targetPid, address, value, writeBufferAddress, structAddress, size);
    return result;
}