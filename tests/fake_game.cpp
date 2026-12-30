// Stands in for the game: builds UE3-shaped name/object tables, then loads the probe.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

struct Entry { int flags[2]; int index; void* next; char text[48]; };
struct Object {
    void* vtable; int flags[2]; int pad[5]; int index; int net; Object* outer; int name[2]; Object* cls;
    int propertyOffset;
    char values[64];
};
struct Array { void* data; int num; int max; };

constexpr int kNames = 2000, kObjects = 20000;
static Entry entries[kNames];
static Entry* namePointers[kNames];
static Object objects[kObjects];
static Object* objectPointers[kObjects];

// Exported so the optimizer cannot discard the tables.
extern "C" __declspec(dllexport) Array GNames = {namePointers, kNames, kNames};
extern "C" __declspec(dllexport) Array GObjects = {objectPointers, kObjects, kObjects};

int main() {
    const char* known[] = {"None", "ByteProperty", "Class", "Package", "Core", "Mine",
                           "SanctumPlayerController", "Thing", "SanctumGameReplicationInfo", "FloatProperty",
                           "Vector", "X", "Y", "Z", "mWaveData", "mLife", "mNumberOfFixedWaves",
                           "mDifficulty", "mClearTime", "mMaxLife", "mPlayerSlots", "PlayerSlot", "Rubel",
                           "BoolProperty", "mGameStarted", "mTurbo", "mCheatDetected"};
    constexpr int kKnown = sizeof(known) / sizeof(known[0]);
    for (int i = 0; i < kNames; ++i) {
        strcpy_s(entries[i].text, i < kKnown ? known[i] : "Filler");
        entries[i].index = i * 2;
        namePointers[i] = &entries[i];
    }
    for (int i = 0; i < kObjects; ++i) objectPointers[i] = &objects[i];
    auto set = [](int i, int name, int cls, Object* outer) {
        objects[i].index = i;
        objects[i].name[0] = name;
        objects[i].cls = &objects[cls];
        objects[i].outer = outer;
    };
    set(0, 2, 0, &objects[2]);   // Class
    set(1, 3, 0, &objects[2]);   // Package class
    set(2, 4, 1, nullptr);       // Core package
    set(3, 6, 0, &objects[2]);   // SanctumPlayerController class
    set(4, 5, 1, nullptr);       // Mine map package
    for (int i = 5; i < kObjects; ++i) set(i, 7, 0, &objects[2]);
    set(kObjects - 1, 6, 3, &objects[4]);

    // Vector.X/Y/Z calibrate the property offset field; then the GRI class and its properties.
    set(5, 9, 0, &objects[2]);   // FloatProperty class
    set(6, 10, 0, &objects[2]);  // Vector
    for (int axis = 0; axis < 3; ++axis) {
        set(7 + axis, 11 + axis, 5, &objects[6]);
        objects[7 + axis].propertyOffset = axis * 4;
    }
    set(10, 8, 0, &objects[2]);  // SanctumGameReplicationInfo class
    for (int field = 0; field < 5; ++field) {
        set(11 + field, 14 + field, 7, &objects[10]);
        objects[11 + field].propertyOffset = offsetof(Object, values) + field * 4;
    }
    Object& game = objects[kObjects - 2];
    set(kObjects - 2, 8, 10, &objects[4]);
    int* wave = reinterpret_cast<int*>(game.values);
    int* life = wave + 1;
    wave[2] = 3;  // fixed waves
    *reinterpret_cast<float*>(wave + 3) = 2;
    float* clearTime = reinterpret_cast<float*>(wave + 4);
    *wave = -1;
    *life = 20;

    set(16, 19, 0, &objects[10]);  // mMaxLife
    objects[16].propertyOffset = offsetof(Object, values) + 20;
    set(17, 20, 0, &objects[10]);  // mPlayerSlots
    objects[17].propertyOffset = offsetof(Object, values) + 24;
    set(18, 21, 0, &objects[10]);  // PlayerSlot struct
    set(19, 22, 0, &objects[18]);  // Rubel, second member
    objects[19].propertyOffset = 4;
    set(20, 23, 0, &objects[2]);   // BoolProperty class
    for (int flag = 0; flag < 3; ++flag) {
        set(21 + flag, 24 + flag, 20, &objects[10]);
        objects[21 + flag].propertyOffset = offsetof(Object, values) + 32;
        *reinterpret_cast<int*>(objects[21 + flag].values) = 2 << flag;  // BitMask follows the offset
    }
    int* maxLife = wave + 5;
    int* money = wave + 7;
    unsigned* flags = reinterpret_cast<unsigned*>(wave + 8);
    *maxLife = 20;
    *money = 300;

    HMODULE probe = LoadLibraryW(L"dinput8.dll");
    if (!probe) {
        printf("load failed %lu\n", GetLastError());
        return 1;
    }
    using Create = HRESULT(WINAPI*)(HINSTANCE, DWORD, const GUID&, void**, void*);
    auto create = reinterpret_cast<Create>(GetProcAddress(probe, "DirectInput8Create"));
    const GUID directInput8W = {0xBF798031, 0x483A, 0x4DA2, {0xAA, 0x99, 0x5D, 0x64, 0xED, 0x36, 0x97, 0x00}};
    void* input = nullptr;
    if (!create || FAILED(create(GetModuleHandleW(nullptr), 0x0800, directInput8W, &input, nullptr)) || !input) {
        printf("DirectInput forwarding failed\n");
        return 1;
    }
    Sleep(5000);
    auto step = [] { Sleep(700); };
    *wave = 0;  step();
    *wave = 1;  step();
    *wave = 2;  step();
    *clearTime = 50; step();                 // won
    *wave = 0; *clearTime = 0; step();       // restarted
    *clearTime = 60; step();                 // ended before final wave, still alive
    *clearTime = 0; step();
    *life = 0; *wave = 2; *clearTime = 90; step();  // lost on final wave

    auto cheat = reinterpret_cast<void(__cdecl*)(int)>(GetProcAddress(probe, "SanctumCheat"));
    auto expect = [](bool ok, const char* what) {
        if (!ok) { printf("cheat check failed: %s\n", what); exit(1); }
    };
    *wave = 0; *life = 20; *clearTime = 0; step();
    expect(*money == 300 && *flags == 0, "untouched without a request");
    cheat(3); step();
    expect(*money == 5300 && *life == 2000 && *flags == 8, "money, core and flag");
    *life = 5; step();
    expect(*life == 2000, "core refills");
    cheat(2); step();
    expect(*life == 20, "core off");
    wave[2] = 0; *flags = 0; cheat(3); step();
    expect(*money == 5300 && *life == 20 && *flags == 0, "endless refused");
    return 0;
}
