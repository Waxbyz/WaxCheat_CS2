#pragma once
#include <windows.h>
#include <iostream>
#include <vector>

#define STATUS_SUCCESS (NTSTATUS)0x00000000L

typedef struct _PS_ATTRIBUTE {
    ULONG  Attribute;
    SIZE_T Size;
    union
    {
        ULONG Value;
        PVOID ValuePtr;
    } u1;
    PSIZE_T ReturnLength;
} PS_ATTRIBUTE, *PPS_ATTRIBUTE;

typedef struct _UNICODE_STRING {
    USHORT Length;
    USHORT MaximumLength;
    PWSTR  Buffer;
} UNICODE_STRING, *PUNICODE_STRING;

typedef struct _OBJECT_ATTRIBUTES {
    ULONG           Length;
    HANDLE          RootDirectory;
    PUNICODE_STRING ObjectName;
    ULONG           Attributes;
    PVOID           SecurityDescriptor;
    PVOID           SecurityQualityOfService;
} OBJECT_ATTRIBUTES, *POBJECT_ATTRIBUTES;

#ifndef InitializeObjectAttributes
#define InitializeObjectAttributes( p, n, a, r, s ) { \
    (p)->Length = sizeof( OBJECT_ATTRIBUTES );        \
    (p)->RootDirectory = r;                           \
    (p)->Attributes = a;                              \
    (p)->ObjectName = n;                              \
    (p)->SecurityDescriptor = s;                      \
    (p)->SecurityQualityOfService = NULL;             \
}
#endif

typedef struct _CLIENT_ID {
    HANDLE UniqueProcess;
    HANDLE UniqueThread;
} CLIENT_ID, *PCLIENT_ID;

typedef struct _PS_ATTRIBUTE_LIST {
    SIZE_T       TotalLength;
    PS_ATTRIBUTE Attributes[1];
} PS_ATTRIBUTE_LIST, *PPS_ATTRIBUTE_LIST;

typedef struct {
    USHORT UniqueProcessId;
    USHORT CreatorBackTraceIndex;
    UCHAR  ObjectTypeIndex;
    UCHAR  HandleAttributes;
    USHORT HandleValue;
    PVOID  Object;
    ULONG  GrantedAccess;
} SYSTEM_HANDLE_TABLE_ENTRY_INFO;

typedef struct {
    ULONG Count;
    SYSTEM_HANDLE_TABLE_ENTRY_INFO Handles[1];
} SYSTEM_HANDLE_INFORMATION;

typedef NTSTATUS (NTAPI* fn_NtQuerySystemInformation)(
    ULONG  SystemInformationClass,
    PVOID  SystemInformation,
    ULONG  SystemInformationLength,
    PULONG ReturnLength
);

typedef NTSTATUS (NTAPI* fn_NtOpenProcess)(
    OUT PHANDLE ProcessHandle,
    IN ACCESS_MASK DesiredAccess,
    IN POBJECT_ATTRIBUTES ObjectAttributes,
    IN PCLIENT_ID ClientId OPTIONAL
);

typedef NTSTATUS (NTAPI* fn_NtAllocateVirtualMemory)(
    IN HANDLE ProcessHandle,
    IN OUT PVOID* BaseAddress,
    IN ULONG ZeroBits,
    IN OUT PSIZE_T RegionSize,
    IN ULONG AllocationType,
    IN ULONG Protect
);

typedef NTSTATUS (NTAPI* fn_NtProtectVirtualMemory)(
    _In_      HANDLE ProcessHandle,
    _Inout_   PVOID* BaseAddress,
    _Inout_   PSIZE_T RegionSize,
    _In_      ULONG NewProtect,
    _Out_     PULONG OldProtect
);

typedef NTSTATUS (NTAPI* fn_NtWriteVirtualMemory)(
    IN HANDLE ProcessHandle,
    IN PVOID BaseAddress,
    _In_reads_bytes_(BufferSize) LPCVOID Buffer,
    IN SIZE_T NumberOfBytesToWrite,
    OUT PSIZE_T NumberOfBytesWritten OPTIONAL
);

typedef NTSTATUS (NTAPI* fn_NtCreateThreadEx)(
    OUT PHANDLE ThreadHandle,
    IN ACCESS_MASK DesiredAccess,
    IN POBJECT_ATTRIBUTES ObjectAttributes OPTIONAL,
    IN HANDLE ProcessHandle,
    IN PVOID StartRoutine,
    IN PVOID Argument OPTIONAL,
    IN ULONG CreateFlags,
    IN SIZE_T ZeroBits,
    IN SIZE_T StackSize,
    IN SIZE_T MaximumStackSize,
    IN PPS_ATTRIBUTE_LIST AttributeList OPTIONAL
);

typedef NTSTATUS (NTAPI* fn_NtClose)(
    IN HANDLE Handle
);

typedef NTSTATUS (NTAPI *fnNtReadVirtualMemory_t)(
    HANDLE,    // ProcessHandle
    PVOID,     // BaseAddress
    PVOID,     // Buffer
    SIZE_T,    // NumberOfBytesToRead
    PSIZE_T    // NumberOfBytesRead
);

typedef NTSTATUS (NTAPI *fnNtWriteVirtualMemory_t)(
    HANDLE,    // ProcessHandle
    PVOID,     // BaseAddress
    PVOID,     // Buffer
    SIZE_T,    // NumberOfBytesToWrite
    PSIZE_T    // NumberOfBytesWritten
);

struct payloadStruct {
    // both
    uintptr_t handleAddress;
    uintptr_t targetAddress;
    SIZE_T size;

    // read
    uintptr_t readBuffer;
    fnNtReadVirtualMemory_t read;
    volatile int readSignal;

    // write
    fnNtWriteVirtualMemory_t write;
    uintptr_t writeBuffer;
    volatile int writeSignal;
};

enum accessType {
    TERMINATE         = 0x0001,
    CREATE_THREAD     = 0x0002,
    OPERATION         = 0x0008,
    READ              = 0x0010,
    WRITE             = 0x0020,
    DUP_HANDLE        = 0x0040,
    QUERY_INFORMATION = 0x0400,
    ALL_ACCESS        = 0x1FFFFF
};


namespace hijacking {
    bool enableSeDebugPrivilege();
    int findProcessWithHandle(ULONG accessMask, LPCSTR windowName, DWORD* processPIDBuffer, HANDLE* duplicatedHandleBuffer, USHORT* originalHandleValue);
    int findAddressWithHandle(HANDLE handle, DWORD pid, uintptr_t* foundAtAddress, LPCSTR windowName);
    int prepareCodeInjection(DWORD pid, LPVOID* rShellCodeBaseAddress, LPVOID* wShellCodeBaseAddress, LPVOID* rBufferBaseAddress, LPVOID* wBufferBaseAddress, LPVOID* structBaseAddress);

    int load(DWORD pid, uintptr_t readShellCodeBaseAddress, uintptr_t handleAddress, uintptr_t readBufferAddress, uintptr_t structBaseAddress, uintptr_t writeShellCodeBaseAddress, uintptr_t writeBufferAddress);
    uintptr_t pread(DWORD pid, uintptr_t address, uintptr_t addressOfReadBuffer, uintptr_t structBaseAddress, SIZE_T size);
    uintptr_t pwrite(DWORD pid, uintptr_t address, uintptr_t valueToWrite, uintptr_t addressOfWriteBuffer, uintptr_t structBaseAddress, SIZE_T size);
    int init(ULONG accessMask, LPCSTR windowName, bool debug);
    int exit(bool debug);
    uintptr_t read(uintptr_t address, SIZE_T size);
    uintptr_t write(uintptr_t address, uintptr_t value, SIZE_T size);
}