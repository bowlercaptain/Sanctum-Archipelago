// Experimental Sanctum bridge, loaded as a forwarding dinput8.dll proxy.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <unknwn.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include <map>

#pragma comment(lib, "user32.lib")

namespace {

HMODULE g_self;
FILE* g_log;

void Log(const char* format, ...) {
    if (!g_log) return;
    SYSTEMTIME now;
    GetLocalTime(&now);
    fprintf(g_log, "%02u:%02u:%02u ", now.wHour, now.wMinute, now.wSecond);
    va_list args;
    va_start(args, format);
    vfprintf(g_log, format, args);
    va_end(args);
    fputc('\n', g_log);
    fflush(g_log);
}

// Objects can be freed under us during level changes, so every read is guarded.
bool Read(const void* source, void* target, size_t size) {
    __try {
        memcpy(target, source, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }

}

bool Write(void* target, const void* source, size_t size) {
    __try {
        memcpy(target, source, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Log("ERROR: game memory write failed");
        return false;
    }
}

template <typename T>
T Get(const void* base, size_t offset = 0) {
    T value{};
    if (!base || !Read(static_cast<const char*>(base) + offset, &value, sizeof(T))) return T{};
    return value;
}

struct Array {
    char** data;
    int num;
    int max;
};

Array* g_names;
Array* g_objects;
size_t g_nameText, g_index, g_name, g_class, g_outer;
std::wstring g_bridgeRoot, g_session;
bool g_submissionsBlocked;
bool g_bridgeFailed;
size_t g_scriptOffset;

void Event(const std::string& map, int wave, float difficulty) {
    if (g_session.empty() || !g_submissionsBlocked) return;
    FILE* file = _wfsopen((g_session + L"\\events.txt").c_str(), L"a", _SH_DENYNO);
    if (!file) { Log("ERROR: could not append bridge event"); return; }
    fprintf(file, "%s %d %d\n", map.c_str(), wave, static_cast<int>(difficulty));
    fclose(file);
}

std::string NameAt(int index) {
    Array names = Get<Array>(g_names);
    if (index < 0 || index >= names.num) return {};
    char* entry = Get<char*>(names.data + index);
    if (!entry) return {};
    std::string text;
    for (size_t i = 0; i < 128; ++i) {
        char c = Get<char>(entry, g_nameText + i);
        if (!c) break;
        text += c;
    }
    return text;
}

char* ObjectAt(int index) { return Get<char*>(Get<Array>(g_objects).data + index); }
std::string NameOf(const char* object) { return object ? NameAt(Get<int>(object, g_name)) : std::string(); }
char* ClassOf(const char* object) { return Get<char*>(object, g_class); }

std::string OutermostName(char* object) {
    for (int depth = 0; depth < 16; ++depth) {
        char* outer = Get<char*>(object, g_outer);
        if (!outer) break;
        object = outer;
    }
    return NameOf(object);
}

template <typename Test>
Array* FindArray(int minimum, Test test) {
    char* base = reinterpret_cast<char*>(GetModuleHandleW(nullptr));
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    for (unsigned s = 0; s < nt->FileHeader.NumberOfSections; ++s, ++section) {
        if (!(section->Characteristics & IMAGE_SCN_MEM_WRITE)) continue;
        char* start = base + section->VirtualAddress;
        for (size_t at = 0; at + sizeof(Array) <= section->Misc.VirtualSize; at += 4) {
            Array array = Get<Array>(start + at);
            if (array.num < minimum || array.num > 2000000 || array.max < array.num) continue;
            if (reinterpret_cast<uintptr_t>(array.data) < 0x10000 || (reinterpret_cast<uintptr_t>(array.data) & 3)) continue;
            if (test(array)) return reinterpret_cast<Array*>(start + at);
        }
    }
    return nullptr;
}

bool FindNames() {
    g_names = FindArray(1000, [](const Array& array) {
        char* first = Get<char*>(array.data);
        char* second = Get<char*>(array.data + 1);
        if (!first || !second) return false;
        for (size_t offset = 4; offset <= 0x20; offset += 4) {
            char a[5] = {}, b[13] = {};
            if (Read(first + offset, a, sizeof(a)) && !memcmp(a, "None", 5) &&
                Read(second + offset, b, sizeof(b)) && !memcmp(b, "ByteProperty", 13)) {
                g_nameText = offset;
                return true;
            }
        }
        return false;
    });
    return g_names != nullptr;
}

// GObjects is the large array whose elements store their own position in it.
bool FindObjects() {
    g_objects = FindArray(10000, [](const Array& array) {
        for (size_t offset = 4; offset <= 0x40; offset += 4) {
            int seen = 0, matched = 0;
            for (int i = 1; i < array.num && seen < 64; i += array.num / 97 + 1) {
                char* object = Get<char*>(array.data + i);
                if (!object) continue;
                ++seen;
                if (Get<int>(object, offset) == i) ++matched;
                if (seen - matched > 6) break;
            }
            if (seen >= 32 && matched * 10 >= seen * 9) {
                g_index = offset;
                return true;
            }
        }
        return false;
    });
    return g_objects != nullptr;
}

bool FindOffsets() {
    Array objects = Get<Array>(g_objects);
    std::vector<char*> sample;
    for (int i = 1; i < objects.num && sample.size() < 400; i += objects.num / 500 + 1)
        if (char* object = ObjectAt(i)) sample.push_back(object);
    const size_t enough = sample.size() * 9 / 10;

    bool found = false;
    for (size_t name = 0x10; name <= 0x60 && !found; name += 4) {
        for (size_t cls = 0x10; cls <= 0x60 && !found; cls += 4) {
            if (name == cls || name == g_index || cls == g_index) continue;
            size_t matched = 0, missed = 0;
            for (char* object : sample) {
                char* meta = Get<char*>(Get<char*>(object, cls), cls);
                // UE3's "Class" object is its own class.
                if (meta && Get<char*>(meta, cls) == meta && NameAt(Get<int>(meta, name)) == "Class") ++matched;
                else if (++missed > sample.size() - enough) break;
            }
            if (matched >= enough && matched > 0) {
                g_name = name;
                g_class = cls;
                found = true;
            }
        }
    }
    if (!found) return false;

    // Every class object's outer is a package.
    for (size_t outer = 0x10; outer <= 0x60; outer += 4) {
        if (outer == g_name || outer == g_class) continue;
        int matched = 0, total = 0;
        for (char* object : sample) {
            char* cls = ClassOf(object);
            ++total;
            char* parent = Get<char*>(cls, outer);
            if (parent && NameOf(ClassOf(parent)) == "Package") ++matched;
        }
        if (matched * 10 >= total * 9) {
            g_outer = outer;
            return true;
        }
    }
    return false;
}

struct Fields {
    char* gameClass;
    size_t wave, life, waves, difficulty, clearTime, maxLife, slots;
    size_t offsetField, money, cheatFlag;
    unsigned cheatMask;
};

struct Run {
    char* object;
    int wave, life, waves;
    float difficulty;
    bool ended;
};

// Where UProperty keeps its value offset, calibrated on Core.Object.Vector's X, Y, Z (0, 4, 8).
size_t FindPropertyOffsetField() {
    char* axis[3] = {};
    for (int i = 0; i < Get<Array>(g_objects).num; ++i) {
        char* object = ObjectAt(i);
        std::string name = NameOf(object);
        if (name != "X" && name != "Y" && name != "Z") continue;
        if (NameOf(ClassOf(object)) != "FloatProperty" || NameOf(Get<char*>(object, g_outer)) != "Vector" ||
            OutermostName(object) != "Core") continue;
        axis[name[0] - 'X'] = object;
    }
    if (!axis[0] || !axis[1] || !axis[2]) return 0;
    for (size_t at = 0x30; at <= 0x100; at += 4)
        if (Get<int>(axis[0], at) == 0 && Get<int>(axis[1], at) == 4 && Get<int>(axis[2], at) == 8) return at;
    return 0;
}

bool FindFields(Fields& fields) {
    const size_t offsetField = FindPropertyOffsetField();
    if (!offsetField) return false;
    const char* names[] = {"mWaveData", "mLife", "mNumberOfFixedWaves", "mDifficulty", "mClearTime",
                           "mMaxLife", "mPlayerSlots"};
    size_t* targets[] = {&fields.wave, &fields.life, &fields.waves, &fields.difficulty, &fields.clearTime,
                         &fields.maxLife, &fields.slots};
    fields.offsetField = offsetField;
    int found = 0;
    for (int i = 0; i < Get<Array>(g_objects).num && found != 127; ++i) {
        char* object = ObjectAt(i);
        if (!object) continue;
        char* owner = Get<char*>(object, g_outer);
        if (NameOf(owner) != "SanctumGameReplicationInfo" || NameOf(ClassOf(owner)) != "Class") continue;
        std::string name = NameOf(object);
        for (int n = 0; n < 7; ++n) {
            if (name != names[n]) continue;
            *targets[n] = Get<int>(object, offsetField);  // WaveData.Wave is the struct's first member
            fields.gameClass = owner;
            found |= 1 << n;
        }
    }
    return found == 127;
}

// Money of player slot 0, and the game's own "this run cheated" bit.
bool FindCheatFields(Fields& fields) {
    const char* names[] = {"mGameStarted", "mTurbo", "mCheatDetected"};  // adjacent bit flags
    char* flags[3] = {};
    char* money = nullptr;
    for (int i = 0; i < Get<Array>(g_objects).num; ++i) {
        char* object = ObjectAt(i);
        if (!object) continue;
        char* owner = Get<char*>(object, g_outer);
        if (owner == fields.gameClass) {
            std::string name = NameOf(object);
            for (int n = 0; n < 3; ++n)
                if (name == names[n] && NameOf(ClassOf(object)) == "BoolProperty") flags[n] = object;
        } else if (Get<char*>(owner, g_outer) == fields.gameClass && NameOf(owner) == "PlayerSlot" &&
                   NameOf(object) == "Rubel") {
            money = object;
        }
    }
    if (!money || !flags[0] || !flags[1] || !flags[2]) return false;
    const int offset = Get<int>(flags[2], fields.offsetField);
    for (size_t at = fields.offsetField + 4; at <= fields.offsetField + 0x60; at += 4) {
        unsigned first = Get<unsigned>(flags[0], at), second = Get<unsigned>(flags[1], at),
                 third = Get<unsigned>(flags[2], at);
        if (first && !(first & (first - 1)) && second == first * 2 && third == first * 4 &&
            Get<int>(flags[0], fields.offsetField) == offset) {
            fields.cheatFlag = offset;
            fields.cheatMask = third;
            fields.money = fields.slots + Get<int>(money, fields.offsetField);
            return true;
        }
    }
    return false;
}

constexpr int kMoneyCheat = 1, kCoreCheat = 2, kMoneyAmount = 5000;
volatile LONG g_requested;

bool KeyPressed(int key) {
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return (GetAsyncKeyState(key) & 1) && process == GetCurrentProcessId();
}

template <typename T>
bool Put(char* object, size_t offset, T value) {
    return Write(object + offset, &value, sizeof(T));
}

// Only fixed-wave runs: endless mode (no wave count) posts leaderboard scores.
void Cheat(const Fields& fields, const std::vector<Run>& runs, int requested, char*& protectedRun) {
    bool protectedSeen = false;
    for (const Run& run : runs) {
        if (run.waves <= 0 || run.life <= 0 || run.ended) continue;
        const bool protect = run.object == protectedRun;
        if (!requested && !protect) continue;
        const std::string map = OutermostName(run.object);
        const int maxLife = Get<int>(run.object, fields.maxLife);
        Put(run.object, fields.cheatFlag, Get<unsigned>(run.object, fields.cheatFlag) | fields.cheatMask);
        if (requested & kMoneyCheat) {
            int money = Get<int>(run.object, fields.money) + kMoneyAmount;
            Put(run.object, fields.money, money);
            Log("CHEAT money +%d (now %d) map=%s", kMoneyAmount, money, map.c_str());
        }
        if (requested & kCoreCheat) {
            protectedRun = protect ? nullptr : run.object;
            if (protect) Put(run.object, fields.life, maxLife);
            Log("CHEAT unbreakable core %s map=%s", protect ? "off" : "on", map.c_str());
        }
        if (run.object == protectedRun) {
            protectedSeen = true;
            if (run.life < maxLife * 50) Put(run.object, fields.life, maxLife * 100);
        }
    }
    if (!protectedSeen) protectedRun = nullptr;
}

std::vector<Run> ReadRuns(const Fields& fields) {
    std::vector<Run> runs;
    int count = Get<Array>(g_objects).num;
    for (int i = 0; i < count; ++i) {
        char* object = ObjectAt(i);
        if (!object || ClassOf(object) != fields.gameClass) continue;
        if (NameOf(object).rfind("Default__", 0) == 0) continue;
        runs.push_back({object, Get<int>(object, fields.wave), Get<int>(object, fields.life),
                        Get<int>(object, fields.waves), Get<float>(object, fields.difficulty),
                        Get<float>(object, fields.clearTime) > 0});
    }
    return runs;
}

// Game waves are numbered from 0, so reaching wave N means N waves are cleared.
void Report(const std::vector<Run>& previous, const std::vector<Run>& current) {
    for (const Run& run : current) {
        const Run* before = nullptr;
        for (const Run& old : previous)
            if (old.object == run.object) before = &old;
        const std::string map = OutermostName(run.object);
        if (!before || before->wave != run.wave || before->waves != run.waves ||
            before->difficulty != run.difficulty || before->ended != run.ended)
            Log("run: map=%s wave=%d of %d life=%d difficulty=%g ended=%d", map.c_str(), run.wave, run.waves,
                run.life, run.difficulty, run.ended);
        if (!before || run.life <= 0) continue;
        if (before->wave >= 0 && run.wave == before->wave + 1) {
            Log("EVENT wave-cleared map=%s wave=%d difficulty=%g", map.c_str(), run.wave, run.difficulty);
            Event(map, run.wave, run.difficulty);
        }
        if (!before->ended && run.ended && run.waves > 0 && run.wave == run.waves - 1) {
            Log("EVENT wave-cleared map=%s wave=%d difficulty=%g", map.c_str(), run.waves, run.difficulty);
            Log("EVENT map-complete map=%s difficulty=%g", map.c_str(), run.difficulty);
            Event(map, run.waves, run.difficulty);
            Event(map, 0, run.difficulty);
        }
    }
}

// UnrealScript Return + Nothing + EndOfScript: make the two stat writers no-ops.
// Require the same uniquely identified Script TArray layout on both UFunctions.
bool BlockSubmissions() {
    char* functions[2] = {};
    for (int i = 0; i < Get<Array>(g_objects).num; ++i) {
        char* object = ObjectAt(i);
        if (!object || NameOf(ClassOf(object)) != "Function") continue;
        const std::string name = NameOf(object);
        const std::string owner = NameOf(Get<char*>(object, g_outer));
        if (name == "ClientWriteLeaderboardStats" && owner == "SanctumPlayerController") functions[0] = object;
        if (name == "FlushAllStats" && owner == "SanctumAchievements") functions[1] = object;
    }
    if (!functions[0] || !functions[1]) return false;
    size_t scriptOffset = 0;
    for (size_t at = 0x38; at <= 0x100; at += 4) {
        bool valid = true;
        for (char* function : functions) {
            Array script = Get<Array>(function, at);
            if (script.num < 16 || script.num > 10000 || script.max < script.num ||
                Get<unsigned char>(script.data, script.num - 1) != 0x53) { valid = false; break; }
        }
        if (valid) {
            if (scriptOffset) return false;
            scriptOffset = at;
        }
    }
    if (!scriptOffset) return false;
    const unsigned char code[] = {0x04, 0x0b, 0x53};
    // The leaderboard writer has one optional parameter. The VM runs its default-value
    // block (0x49, uint16 length, value, 0x15) before the body, so the return goes after it.
    const Array leaderboard = Get<Array>(functions[0], scriptOffset);
    const char* bytes = reinterpret_cast<const char*>(leaderboard.data);
    const size_t prefix = 3 + Get<unsigned short>(bytes + 1);
    if (Get<unsigned char>(bytes) != 0x49 || prefix + sizeof(code) > static_cast<size_t>(leaderboard.num) ||
        Get<unsigned char>(bytes + prefix - 1) != 0x15) return false;
    const size_t skip[2] = {prefix, 0};
    for (int i = 0; i < 2; ++i) {
        Array script = Get<Array>(functions[i], scriptOffset);
        char* body = reinterpret_cast<char*>(script.data) + skip[i];
        // Script is a writable byte array, not machine code.
        if (!Write(body, code, sizeof(code))) return false;
        unsigned char actual[3];
        if (!Read(body, actual, sizeof(actual)) || memcmp(actual, code, sizeof(code))) return false;
    }
    Log("Leaderboard and achievement stat writers disabled (Script offset=0x%zx)", scriptOffset);
    g_scriptOffset = scriptOffset;
    return true;
}

Array FunctionScript(const std::string& name, const std::string& owner) {
    for (int i = 0; i < Get<Array>(g_objects).num; ++i) {
        char* object = ObjectAt(i);
        if (!object || NameOf(object) != name || NameOf(ClassOf(object)) != "Function" ||
            NameOf(Get<char*>(object, g_outer)) != owner) continue;
        Array script = Get<Array>(object, g_scriptOffset);
        if (script.num >= 3 && script.num <= 10000 &&
            Get<unsigned char>(script.data, script.num - 1) == 0x53) return script;
    }
    return {};
}

// The HUD waits for three spawned weapons before a match starts; lower that to one.
bool AllowFewerWeapons() {
    Array script = FunctionScript("Tick", "AwaitingData");
    std::vector<unsigned char> code(script.num);
    if (!script.num || !Read(script.data, code.data(), code.size())) return false;
    size_t found = 0, matches = 0;
    // numWeapons >= 3: GreaterEqual_IntInt, local variable (8-byte reference), byte constant, end of parameters.
    for (size_t at = 0; at + 13 <= code.size(); ++at)
        if (code[at] == 0x99 && code[at + 1] == 0x00 && code[at + 10] == 0x2c && code[at + 11] == 3 &&
            code[at + 12] == 0x16) {
            found = at + 11;
            ++matches;
        }
    if (matches != 1) Log("HUD weapon count check: expected 1 match, found %zu", matches);
    const unsigned char one = 1;
    return matches == 1 && Write(reinterpret_cast<char*>(script.data) + found, &one, 1);
}

// Loading a map re-checks the save's campaign progress and returns to the menu.
// Blank that one command; the menu already only offers Archipelago's maps.
void AllowLockedMaps() {
    Array script = FunctionScript("Login", "SanctumGameInfoNormal");
    std::string code(script.num, '\0');
    if (script.num && Read(script.data, &code[0], code.size())) {
        const size_t at = code.find("open SanctumFrontEnd_Blue");
        if (at != std::string::npos && code.find("open SanctumFrontEnd_Blue", at + 1) == std::string::npos) {
            const size_t end = code.find('\0', at);
            const std::string blank(end == std::string::npos ? 0 : end - at, ' ');
            if (!blank.empty() && Write(reinterpret_cast<char*>(script.data) + at, blank.data(), blank.size())) {
                Log("Archipelago maps can load without save progress");
                return;
            }
        }
    }
    Log("ERROR: could not disable the save's map lock; locked maps will return to the menu");
}

// Replace the loadout screen's "every slot must be filled" checks with constants.
void AllowEmptySlots() {
    Array filled = FunctionScript("FilledAllSlots", "SanctumHUDGFxEquipmentSelection");
    Array disabled = FunctionScript("DisableEQAccept", "SanctumHUDGFxEquipmentSelection");
    if (!filled.num || !disabled.num || !AllowFewerWeapons()) {
        Log("ERROR: could not allow empty loadout slots; every slot must be filled");
        return;
    }
    const unsigned char returnTrue[] = {0x04, 0x27, 0x53}, returnFalse[] = {0x04, 0x28, 0x53};
    if (Write(filled.data, returnTrue, 3) && Write(disabled.data, returnFalse, 3))
        Log("Empty loadout slots allowed");
}

size_t PropertyOffset(const std::string& owner, const std::string& name, size_t offsetField) {
    for (int i = 0; i < Get<Array>(g_objects).num; ++i) {
        char* object = ObjectAt(i);
        if (NameOf(object) == name && NameOf(Get<char*>(object, g_outer)) == owner)
            return Get<int>(object, offsetField);
    }
    return 0;
}

// The menu's Flash movie builds the campaign difficulty dropdown and sends the selected
// position as the difficulty. This rewrites two spans of its ActionScript in memory, at
// unchanged size, so that blank names are dropped and the position is corrected.
bool g_difficultyMenu;

bool PatchDifficultyMenu() {
    // Constants: 24 filter, 33 difficultyFilterSP, 1f selectedIndex, 25 modeFilterSP,
    // 42 selected, 3 length, 6f campaignProvider, 3c tempName (reused as a function name).
    static const unsigned char setupOld[] =
        "\x96\x02\x00\x08\x3c\x96\x02\x00\x08\x24\x1c\x96\x02\x00\x08\x30\x4e\x96\x02\x00\x08\x31\x4e"
        "\x96\x02\x00\x08\x3d\x4e\x3c\x96\x02\x00\x08\x24\x1c\x96\x02\x00\x08\x30\x4e\x96\x02\x00\x08"
        "\x31\x4e\x96\x02\x00\x08\x3d\x96\x02\x00\x08\x3e\x96\x02\x00\x08\x3c\x1c\x47\x4f\x96\x02\x00"
        "\x08\x3c\x96\x02\x00\x08\x24\x1c\x96\x02\x00\x08\x35\x4e\x96\x02\x00\x08\x2c\x4e\x1d\x96\x02"
        "\x00\x08\x24\x1c\x96\x02\x00\x08\x35\x4e\x96\x02\x00\x08\x2c\x96\x02\x00\x08\x3e\x96\x02\x00"
        "\x08\x3c\x1c\x47\x4f";
    static const unsigned char setupNew[] =
        // while (!campaignProvider[0]) campaignProvider.shift();
        "\x96\x02\x00\x08\x6f\x1c\x96\x03\x00\x00" "0\x00\x4e\x9d\x02\x00\x1a\x00"
        "\x96\x05\x00\x00" "0\x00\x08\x6f\x1c\x96\x07\x00\x00" "shift\x00\x52\x17\x99\x02\x00\xd4\xff"
        // tempName = function(ab) { return filter.difficultyFilterSP.selectedIndex +
        //     !filter.modeFilterSP.selected * ("4" - campaignProvider.length); };
        "\x96\x02\x00\x08\x3c\x9b\x08\x00\x00\x01\x00" "ab\x00\x3b\x00"
        "\x96\x02\x00\x08\x24\x1c\x96\x02\x00\x08\x33\x4e\x96\x02\x00\x08\x1f\x4e"
        "\x96\x02\x00\x08\x24\x1c\x96\x02\x00\x08\x25\x4e\x96\x02\x00\x08\x42\x4e\x12"
        "\x96\x03\x00\x00" "4\x00\x96\x02\x00\x08\x6f\x1c\x96\x02\x00\x08\x03\x4e\x0b\x0c\x47\x3e\x1d";
    static const unsigned char startOld[] =  // filter.difficultyFilterSP.selectedIndex
        "\x96\x02\x00\x08\x24\x1c\x96\x02\x00\x08\x33\x4e\x96\x02\x00\x08\x1f\x4e";
    static const unsigned char startNew[] =  // tempName()
        "\x96\x09\x00\x06\x00\x00\x00\x00\x00\x00\x00\x00\x96\x02\x00\x08\x3c\x3d";
    constexpr size_t setupSize = sizeof(setupOld) - 1, startSize = sizeof(startOld) - 1, startAt = 1317;
    static_assert(sizeof(setupNew) - 1 == setupSize && sizeof(startNew) - 1 == startSize, "size");

    static char* patched;
    unsigned char probe[setupSize];
    if (patched && Read(patched, probe, setupSize) && !memcmp(probe, setupNew, setupSize)) return true;
    patched = nullptr;
    for (int i = 0; i < Get<Array>(g_objects).num; ++i) {
        char* object = ObjectAt(i);
        if (!object || NameOf(ClassOf(object)) != "SwfMovie") continue;
        for (size_t at = 0x34; at <= 0x80; at += 4) {
            Array raw = Get<Array>(object, at);
            char magic[3];
            if (raw.num < 2000 || raw.num > 8000000 || raw.max < raw.num || !Read(raw.data, magic, 3) ||
                memcmp(magic, "GFX", 3)) continue;
            std::string movie(raw.num, '\0');
            if (!Read(raw.data, &movie[0], movie.size())) continue;
            const std::string original(reinterpret_cast<const char*>(setupOld), setupSize);
            const std::string replaced(reinterpret_cast<const char*>(setupNew), setupSize);
            size_t found = movie.find(original);
            if (found == std::string::npos) {
                found = movie.find(replaced);
                if (found == std::string::npos) continue;
                patched = reinterpret_cast<char*>(raw.data) + found;
                return true;
            }
            char* data = reinterpret_cast<char*>(raw.data);
            if (found + startAt + startSize > movie.size() ||
                memcmp(movie.data() + found + startAt, startOld, startSize)) continue;
            if (Write(data + found + startAt, startNew, startSize) && Write(data + found, setupNew, setupSize)) {
                patched = data + found;
                Log("Difficulty dropdown patched");
                return true;
            }
        }
    }
    return false;
}

struct Config {
    int maps[16], guns[6], towers[16], money, health;
};

// Blank the names of difficulties no open map has unlocked; the patched menu drops them.
void LockDifficulties(const Config& config, size_t offsetField) {
    static char* names;
    static int lengths[4];
    if (!names) {
        const size_t at = PropertyOffset("SanctumGlobals", "Difficulties", offsetField);
        for (int i = 0; at && i < Get<Array>(g_objects).num; ++i) {
            char* object = ObjectAt(i);
            if (!object || NameOf(object) != "Default__SanctumGlobals") continue;
            Array difficulties = Get<Array>(object, at);
            if (difficulties.num != 4) break;
            char* data = reinterpret_cast<char*>(difficulties.data);
            for (int n = 0; n < 4; ++n) lengths[n] = Get<Array>(data, n * sizeof(Array)).num;
            if (lengths[0] > 0 && lengths[1] > 0 && lengths[2] > 0 && lengths[3] > 0) names = data;
            break;
        }
        if (!names) return;
    }
    int access = 1;
    for (int count : config.maps)
        if (count > access) access = count;
    for (int n = 0; n < 4; ++n) {
        const int length = n < 4 - access ? 0 : lengths[n];
        if (Get<int>(names, n * sizeof(Array) + offsetof(Array, num)) != length)
            Put(names, n * sizeof(Array) + offsetof(Array, num), length);
    }
}

std::string Snapshot();
int g_moneyApplied, g_healthApplied;

bool Configuration(Config& config) {
    if (g_bridgeFailed) return false;
    std::ifstream active(g_bridgeRoot + L"\\active.txt");
    std::string token;
    if (!(active >> token) || token.size() != 64 ||
        token.find_first_not_of("0123456789abcdef") != std::string::npos) return false;
    std::wstring session = g_bridgeRoot + L"\\" + std::wstring(token.begin(), token.end());
    std::ifstream file(session + L"\\state.txt");
    int version;
    if (!file) return false;
    bool valid = bool(file >> version) && version == 1;
    for (int& value : config.maps) valid = bool(file >> value) && value >= 0 && value <= 4 && valid;
    for (int& value : config.guns) valid = bool(file >> value) && value >= 0 && value <= 6 && valid;
    for (int& value : config.towers) valid = bool(file >> value) && value >= 0 && value <= 6 && valid;
    valid = bool(file >> config.money >> config.health) && valid;
    if (!valid) {
        Log("ERROR: invalid AP configuration; bridge disabled");
        g_bridgeFailed = true;
        g_session.clear();
        return false;
    }
    if (session != g_session) {
        // Switch slots only in the menu, never retroactively report a running map.
        if (!Snapshot().empty() && Snapshot().find("PlayerController") != std::string::npos) return false;
        g_session = session;
        g_moneyApplied = g_healthApplied = 0;
        std::ifstream applied(session + L"\\applied.txt");
        if (!applied && GetFileAttributesW((session + L"\\applied.txt").c_str()) != INVALID_FILE_ATTRIBUTES) {
            Log("ERROR: unreadable filler ledger; bridge disabled");
            g_bridgeFailed = true; g_session.clear(); return false;
        }
        if (applied && !(applied >> g_moneyApplied >> g_healthApplied)) {
            Log("ERROR: invalid filler ledger; bridge disabled");
            g_bridgeFailed = true; g_session.clear(); return false;
        }
        Log("Activated AP session");
    }
    return true;
}

void ApplyConfiguration(const Fields& fields, const Config& config, const std::vector<Run>& runs) {
    const size_t weapons = PropertyOffset("SanctumPlayerController", "mWeaponsLocked", fields.offsetField);
    const size_t towers = PropertyOffset("SanctumPlayerController", "mTowersLocked", fields.offsetField);
    // Campaign progress from the save, which greys out maps; mLevelsLocked is DLC ownership.
    const size_t levels = PropertyOffset("SanctumMainMenu", "mLevelUnlockedArray", fields.offsetField);
    const size_t chosenGuns = PropertyOffset("SanctumHUDGFxEquipmentSelection", "mWeaponsInt", fields.offsetField);
    const size_t chosenTowers = PropertyOffset("SanctumHUDGFxEquipmentSelection", "mTowersInt", fields.offsetField);
    auto locks = [](char* object, size_t at, const int* counts, int size) {
        if (!at) return;
        Array array = Get<Array>(object, at);
        if (array.num != size) return;
        for (int i = 0; i < size; ++i)
            Put(reinterpret_cast<char*>(array.data), i * sizeof(int), counts[i] ? 0 : 1);
    };
    auto choices = [](char* object, size_t at, const int* counts, int count, int slots) {
        if (!at) return;
        Array array = Get<Array>(object, at);
        bool used[16] = {};
        for (int i = 0; i < slots && i < array.num; ++i) {  // some maps have fewer tower slots
            int index = Get<int>(array.data, i * sizeof(int));
            if (index < 0 || index >= count || !counts[index] || used[index]) {
                index = -1;
                for (int candidate = 0; candidate < count; ++candidate)
                    if (counts[candidate] && !used[candidate]) { index = candidate; break; }
                Put(reinterpret_cast<char*>(array.data), i * sizeof(int), index);
            }
            if (index >= 0) used[index] = true;
        }
    };
    for (int i = 0; i < Get<Array>(g_objects).num; ++i) {
        char* object = ObjectAt(i);
        if (!object || NameOf(object).rfind("Default__", 0) == 0) continue;
        std::string type = NameOf(ClassOf(object));
        if (type == "SanctumPlayerController") {
            locks(object, weapons, config.guns, 6);
            locks(object, towers, config.towers, 16);
        }
        if (type == "SanctumMainMenu" && levels) {
            Array unlocked = Get<Array>(object, levels);
            if (unlocked.num == 16)
                for (int level = 0; level < 16; ++level)
                    Put(reinterpret_cast<char*>(unlocked.data), level * sizeof(int), config.maps[level] ? 1 : 0);
        }
        if (type == "SanctumHUDGFxEquipmentSelection") {
            choices(object, chosenGuns, config.guns, 6, 3);
            choices(object, chosenTowers, config.towers, 16, 8);
        }
    }
    if (g_difficultyMenu) LockDifficulties(config, fields.offsetField);
    for (const Run& run : runs) {
        if (run.wave < 0 || run.waves <= 0 || run.ended || run.life <= 0) continue;
        const int money = config.money - g_moneyApplied;
        const int health = config.health - g_healthApplied;
        if (!money && !health) continue;
        int balance = Get<int>(run.object, fields.money) + money;
        int life = run.life + health;
        int maximum = Get<int>(run.object, fields.maxLife);
        if (life > maximum) life = maximum;
        // Draft traps do not kill the core by raw writes (that bypasses GameOver).
        if (!Put(run.object, fields.cheatFlag, Get<unsigned>(run.object, fields.cheatFlag) | fields.cheatMask) ||
            !Put(run.object, fields.money, balance < 0 ? 0 : balance) ||
            !Put(run.object, fields.life, life < 1 ? 1 : life)) {
            Log("ERROR: filler write failed; bridge disabled; preserve session before restarting");
            g_bridgeFailed = true; g_session.clear(); return;
        }
        g_moneyApplied = config.money; g_healthApplied = config.health;
        std::ofstream ledger(g_session + L"\\applied.txt");
        ledger << g_moneyApplied << ' ' << g_healthApplied << '\n';
        ledger.flush();
        if (!ledger) {
            Log("ERROR: failed to persist filler ledger; bridge disabled; preserve session before restarting");
            g_bridgeFailed = true; g_session.clear(); return;
        }
        Log("AP filler: money=%d health=%d", money, health);
        break;
    }
}

std::string Snapshot() {
    std::string result;
    int count = Get<Array>(g_objects).num;
    for (int i = 0; i < count; ++i) {
        char* object = ObjectAt(i);
        if (!object) continue;
        std::string type = NameOf(ClassOf(object));
        if (type.rfind("Sanctum", 0) != 0) continue;
        bool interesting = type.find("PlayerController") != std::string::npos ||
                           type.find("GameInfo") != std::string::npos ||
                           type.find("MenuInfo") != std::string::npos ||
                           type.find("GameReplicationInfo") != std::string::npos;
        if (!interesting) continue;
        std::string name = NameOf(object);
        if (name.rfind("Default__", 0) == 0) continue;
        result += " [" + type + " in " + OutermostName(object) + "]";
    }
    return result;
}

DWORD WINAPI Probe(void*) {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(g_self, path, MAX_PATH);
    std::wstring logPath(path);
    logPath.erase(logPath.find_last_of(L'\\') + 1);
    logPath += L"sanctum_ap.log";
    g_log = _wfsopen(logPath.c_str(), L"w", _SH_DENYNO);
    Log("probe loaded (cheats: Insert = money, Home = unbreakable core)");

    bool ready = false;
    for (int attempt = 1; attempt <= 90 && !ready; ++attempt) {
        Sleep(2000);
        ready = FindNames() && FindObjects() && FindOffsets();
        if (!ready && (attempt == 1 || attempt % 10 == 0))
            Log("still searching: names=%d objects=%d", g_names != nullptr, g_objects != nullptr);
    }
    if (!ready) {
        Log("FAILED: names=%d objects=%d offsets not resolved", g_names != nullptr, g_objects != nullptr);
        return 0;
    }
    Log("engine tables found: names=%d objects=%d", Get<Array>(g_names).num, Get<Array>(g_objects).num);
    Log("offsets: nameText=0x%zx index=0x%zx name=0x%zx class=0x%zx outer=0x%zx",
        g_nameText, g_index, g_name, g_class, g_outer);
    wchar_t appdata[MAX_PATH];
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", appdata, MAX_PATH))
        g_bridgeRoot = std::wstring(appdata) + L"\\SanctumAP";
    g_submissionsBlocked = BlockSubmissions();
    Log("AP safety gate: %s", g_submissionsBlocked ? "ready" : "FAILED; AP bridge disabled");
    if (g_submissionsBlocked) {
        AllowEmptySlots();
        AllowLockedMaps();
    }

    Fields fields{};
    bool tracking = false, cheats = false;
    char* protectedRun = nullptr;
    std::vector<Run> runs;
    std::string previous;
    for (unsigned tick = 0;; ++tick) {
        if (tick % 8 == 0) {
            if (g_submissionsBlocked) g_difficultyMenu = PatchDifficultyMenu();
            std::string current = Snapshot();
            if (current != previous) {
                Log("state:%s", current.empty() ? " (none)" : current.c_str());
                previous = current;
            }
            if (!tracking && (tracking = FindFields(fields)))
                Log("game fields: wave=0x%zx life=0x%zx waves=0x%zx difficulty=0x%zx clearTime=0x%zx",
                    fields.wave, fields.life, fields.waves, fields.difficulty, fields.clearTime);
            if (tracking && !cheats && (cheats = FindCheatFields(fields)))
                Log("cheats ready: money=0x%zx flag=0x%zx mask=0x%x", fields.money, fields.cheatFlag,
                    fields.cheatMask);
        }
        if (KeyPressed(VK_INSERT)) InterlockedOr(&g_requested, kMoneyCheat);
        if (KeyPressed(VK_HOME)) InterlockedOr(&g_requested, kCoreCheat);
        if (tracking) {
            Config config{};
            const bool active = g_submissionsBlocked && Configuration(config);
            std::vector<Run> latest = ReadRuns(fields);
            Report(runs, latest);
            runs.swap(latest);
            const int requested = InterlockedExchange(&g_requested, 0);
            if (cheats && g_submissionsBlocked) {
                Cheat(fields, runs, requested, protectedRun);
                if (active) ApplyConfiguration(fields, config, runs);
            }
        }
        Sleep(250);
    }
}

}  // namespace

// Lets the test trigger what the hotkeys trigger.
extern "C" void __cdecl SanctumCheat(int which) { InterlockedOr(&g_requested, which); }

extern "C" HRESULT WINAPI DirectInput8Create(HINSTANCE instance, DWORD version, REFIID iid, void** out, IUnknown* outer) {
    using Create = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, void**, IUnknown*);
    static Create real = []() -> Create {
        wchar_t path[MAX_PATH];
        GetSystemDirectoryW(path, MAX_PATH);
        wcscat_s(path, L"\\dinput8.dll");
        HMODULE module = LoadLibraryW(path);
        return module ? reinterpret_cast<Create>(GetProcAddress(module, "DirectInput8Create")) : nullptr;
    }();
    return real ? real(instance, version, iid, out, outer) : E_FAIL;
}

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = module;
        DisableThreadLibraryCalls(module);
        if (HANDLE thread = CreateThread(nullptr, 0, Probe, nullptr, 0, nullptr)) CloseHandle(thread);
    }
    return TRUE;
}
