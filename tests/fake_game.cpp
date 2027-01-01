// Stands in for the game: builds UE3-shaped name/object tables, then loads the probe.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <fstream>
#include <string>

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
static unsigned char scripts[6][32];
static int gunLocks[6], towerLocks[16], mapUnlocked[16];
static int chosenGuns[3] = {0, 1, 2};
static int chosenTowers[8] = {0, 1, 5, 6, 7, 8, 9, 10};

// Exported so the optimizer cannot discard the tables.
extern "C" __declspec(dllexport) Array GNames = {namePointers, kNames, kNames};
extern "C" __declspec(dllexport) Array GObjects = {objectPointers, kObjects, kObjects};

int main(int argc, char** argv) {
    const bool bridge = argc > 1;
    const bool invalidLedger = bridge && strcmp(argv[1], "--invalid-ledger") == 0;
    const char* known[] = {"None", "ByteProperty", "Class", "Package", "Core", "Mine",
                           "SanctumPlayerController", "Thing", "SanctumGameReplicationInfo", "FloatProperty",
                           "Vector", "X", "Y", "Z", "mWaveData", "mLife", "mNumberOfFixedWaves",
                           "mDifficulty", "mClearTime", "mMaxLife", "mPlayerSlots", "PlayerSlot", "Rubel",
                           "BoolProperty", "mGameStarted", "mTurbo", "mCheatDetected", "Function",
                           "SanctumAchievements", "ClientWriteLeaderboardStats", "FlushAllStats",
                           "mWeaponsLocked", "mTowersLocked", "SanctumMainMenu", "mLevelUnlockedArray",
                           "SanctumHUDGFxEquipmentSelection", "mWeaponsInt", "mTowersInt",
                           "FilledAllSlots", "DisableEQAccept", "Tick", "AwaitingData",
                           "Login", "SanctumGameInfoNormal", "SwfMovie", "SanctumGlobals", "Difficulties",
                           "Default__SanctumGlobals"};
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
    set(24, 27, 0, &objects[2]);  // Function class
    set(25, 28, 0, &objects[2]);  // SanctumAchievements class
    for (int i = 0; i < 2; ++i) {
        set(26 + i, 29 + i, 24, &objects[i ? 25 : 3]);
        scripts[i][0] = 0x0f; scripts[i][31] = 0x53;
        if (!i) {
            const unsigned char defaultFalse[] = {0x49, 2, 0, 0x28, 0x15, 0x0f};
            memcpy(scripts[i], defaultFalse, sizeof(defaultFalse));
        }
        Array script = {scripts[i], 32, 32};
        memcpy(objects[26 + i].values + 36, &script, sizeof(script));
    }
    set(28, 31, 0, &objects[3]); objects[28].propertyOffset = offsetof(Object, values);
    set(29, 32, 0, &objects[3]); objects[29].propertyOffset = offsetof(Object, values) + 12;
    set(30, 33, 0, &objects[2]);
    set(31, 34, 0, &objects[30]); objects[31].propertyOffset = offsetof(Object, values) + 24;
    set(32, 35, 0, &objects[2]);
    for (int i = 0; i < 2; ++i) {
        set(33 + i, 36 + i, 0, &objects[32]);
        objects[33 + i].propertyOffset = offsetof(Object, values) + i * 12;
    }
    Array locked[] = {{gunLocks, 6, 6}, {towerLocks, 16, 16}};
    memcpy(objects[kObjects - 1].values, locked, sizeof(locked));
    set(kObjects - 4, 7, 30, &objects[4]);  // main menu instance
    Array unlockedMaps = {mapUnlocked, 16, 16};
    memcpy(objects[kObjects - 4].values + 24, &unlockedMaps, sizeof(unlockedMaps));
    set(35, 41, 0, &objects[32]);  // AwaitingData state
    set(36, 38, 24, &objects[32]);
    set(37, 39, 24, &objects[32]);
    set(38, 40, 24, &objects[35]);
    for (int i = 2; i < 5; ++i) {
        scripts[i][0] = 0x0f; scripts[i][31] = 0x53;
        Array script = {scripts[i], 32, 32};
        memcpy(objects[34 + i].values + 36, &script, sizeof(script));
    }
    const unsigned char threeWeapons[] = {0x99, 0x00, 1, 2, 3, 4, 5, 6, 7, 8, 0x2c, 3, 0x16};
    memcpy(scripts[4] + 4, threeWeapons, sizeof(threeWeapons));
    set(39, 43, 0, &objects[2]);  // SanctumGameInfoNormal class
    set(40, 42, 24, &objects[39]);
    scripts[5][0] = 0x1f; scripts[5][31] = 0x53;
    strcpy_s(reinterpret_cast<char*>(scripts[5] + 1), 30, "open SanctumFrontEnd_Blue?x");
    Array login = {scripts[5], 32, 32};
    memcpy(objects[40].values + 36, &login, sizeof(login));
    // The two spans of the menu movie's ActionScript that the probe rewrites.
    static const unsigned char setup[] =
        "\x96\x02\x00\x08\x3c\x96\x02\x00\x08\x24\x1c\x96\x02\x00\x08\x30\x4e\x96\x02\x00\x08\x31\x4e"
        "\x96\x02\x00\x08\x3d\x4e\x3c\x96\x02\x00\x08\x24\x1c\x96\x02\x00\x08\x30\x4e\x96\x02\x00\x08"
        "\x31\x4e\x96\x02\x00\x08\x3d\x96\x02\x00\x08\x3e\x96\x02\x00\x08\x3c\x1c\x47\x4f\x96\x02\x00"
        "\x08\x3c\x96\x02\x00\x08\x24\x1c\x96\x02\x00\x08\x35\x4e\x96\x02\x00\x08\x2c\x4e\x1d\x96\x02"
        "\x00\x08\x24\x1c\x96\x02\x00\x08\x35\x4e\x96\x02\x00\x08\x2c\x96\x02\x00\x08\x3e\x96\x02\x00"
        "\x08\x3c\x1c\x47\x4f";
    static const unsigned char start[] = "\x96\x02\x00\x08\x24\x1c\x96\x02\x00\x08\x33\x4e\x96\x02\x00\x08\x1f\x4e";
    static unsigned char movie[3000] = "GFX";
    memcpy(movie + 100, setup, sizeof(setup) - 1);
    memcpy(movie + 100 + 1317, start, sizeof(start) - 1);
    set(42, 44, 0, &objects[2]);  // SwfMovie class
    set(43, 7, 42, &objects[4]);
    Array raw = {movie, sizeof(movie), sizeof(movie)};
    memcpy(objects[43].values + 4, &raw, sizeof(raw));
    static Array difficulties[4] = {{nullptr, 5, 5}, {nullptr, 7, 7}, {nullptr, 5, 5}, {nullptr, 7, 7}};
    set(44, 45, 0, &objects[2]);  // SanctumGlobals class
    set(45, 46, 0, &objects[44]);
    objects[45].propertyOffset = offsetof(Object, values);
    set(46, 47, 44, &objects[4]);
    Array names = {difficulties, 4, 4};
    memcpy(objects[46].values, &names, sizeof(names));
    for (int& value : mapUnlocked) value = 1;  // the save's own campaign progress
    set(kObjects - 3, 35, 32, &objects[4]);
    Array selected[] = {{chosenGuns, 3, 3}, {chosenTowers, 8, 8}};
    memcpy(objects[kObjects - 3].values, selected, sizeof(selected));
    if (bridge) {
        wchar_t path[MAX_PATH];
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        std::wstring local(path);
        local.erase(local.find_last_of(L'\\') + 1);
        local += L"fake-local";
        CreateDirectoryW(local.c_str(), nullptr);
        SetEnvironmentVariableW(L"LOCALAPPDATA", local.c_str());
        local += L"\\SanctumAP";
        CreateDirectoryW(local.c_str(), nullptr);
        const std::string token(64, 'a');
        std::ofstream(local + L"\\active.txt") << token;
        local += L"\\" + std::wstring(token.begin(), token.end());
        CreateDirectoryW(local.c_str(), nullptr);
        DeleteFileW((local + L"\\applied.txt").c_str());
        DeleteFileW((local + L"\\events.txt").c_str());
        std::ofstream state(local + L"\\state.txt");
        state << "1 ";
        for (int i = 0; i < 16; ++i) state << (i == 0 ? "1 " : "0 ");
        for (int i = 0; i < 6; ++i) state << (i == 2 ? "1 " : "0 ");
        for (int i = 0; i < 16; ++i) state << (i == 0 || i == 1 || i == 6 ? "1 " : "0 ");
        state << "100 -3\n";
        if (invalidLedger) std::ofstream(local + L"\\applied.txt") << "corrupt\n";
        objectPointers[kObjects - 1] = nullptr;  // menu, before AP slot activation
    }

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
    if (bridge && !invalidLedger && (*money != 400 || *life != 17 || *flags != 8)) {
        printf("AP filler grant failed\n"); return 1;
    }
    objectPointers[kObjects - 1] = &objects[kObjects - 1];
    *wave = 1;  step();
    if (bridge && !invalidLedger) {
        bool valid = gunLocks[2] == 0 && gunLocks[0] == 1 &&
                     towerLocks[6] == 0 && towerLocks[5] == 1 && mapUnlocked[0] == 1 && mapUnlocked[1] == 0 &&
                     chosenGuns[0] == 2 && chosenGuns[1] == -1 && chosenGuns[2] == -1 &&
                     chosenTowers[0] == 0 && chosenTowers[1] == 1 && chosenTowers[2] == 6;
        for (int i = 3; i < 8; ++i) valid = valid && chosenTowers[i] == -1;
        if (!valid) { printf("AP lock/loadout enforcement failed\n"); return 1; }
    }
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
    expect(scripts[0][0] == 0x49 && scripts[0][4] == 0x15 && scripts[0][5] == 0x04 && scripts[0][6] == 0x0b &&
           scripts[1][0] == 0x04 && scripts[1][1] == 0x0b, "stat writers blocked");
    expect(scripts[2][0] == 0x04 && scripts[2][1] == 0x27 && scripts[3][0] == 0x04 && scripts[3][1] == 0x28 &&
           scripts[4][15] == 1, "empty loadout slots allowed");
    expect(scripts[5][0] == 0x1f && scripts[5][1] == ' ' && scripts[5][27] == ' ' && scripts[5][28] == 0 &&
           scripts[5][31] == 0x53, "save map lock disabled");
    expect(movie[104] == 0x6f && movie[100 + 1317 + 3] == 0x06,
           "difficulty dropdown patched");
    // The AP slot has one item for its map, which unlocks only Insane.
    const bool restricted = bridge && !invalidLedger;
    expect(difficulties[0].num == (restricted ? 0 : 5) && difficulties[1].num == (restricted ? 0 : 7) &&
           difficulties[2].num == (restricted ? 0 : 5) && difficulties[3].num == 7, "locked difficulty names");
    *wave = 0; *life = 20; *clearTime = 0; step();
    const int balance = bridge && !invalidLedger ? 400 : 300;
    expect(*money == balance && *flags == (bridge && !invalidLedger ? 8u : 0u),
           "filler is not replayed after a restart");
    cheat(3); step();
    expect(*money == balance + 5000 && *life == 2000 && *flags == 8, "money, core and flag");
    *life = 5; step();
    expect(*life == 2000, "core refills");
    cheat(2); step();
    expect(*life == 20, "core off");
    wave[2] = 0; *flags = 0; cheat(3); step();
    expect(*money == balance + 5000 && *life == 20 && *flags == 0, "endless refused");
    return 0;
}
