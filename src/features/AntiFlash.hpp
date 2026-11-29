#pragma once
#include <cstdint>
#include "../Offsets.hpp"
#include "../Memory.hpp"

class AntiFlash {
public:
    explicit AntiFlash(uintptr_t client_dll_base);
    void Update();

private:
    uintptr_t clientBase;
};