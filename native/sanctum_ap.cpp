// Proof-of-load probe: a dinput8.dll proxy that only reads game memory and logs.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <unknwn.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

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
void Put(char* object, size_t offset, T value) {
    __try {
        memcpy(object + offset, &value, sizeof(T));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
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
        if (before->wave >= 0 && run.wave == before->wave + 1)
            Log("EVENT wave-cleared map=%s wave=%d difficulty=%g", map.c_str(), run.wave, run.difficulty);
        if (!before->ended && run.ended && run.waves > 0 && run.wave == run.waves - 1) {
            Log("EVENT wave-cleared map=%s wave=%d difficulty=%g", map.c_str(), run.waves, run.difficulty);
            Log("EVENT map-complete map=%s difficulty=%g", map.c_str(), run.difficulty);
        }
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

    Fields fields{};
    bool tracking = false, cheats = false;
    char* protectedRun = nullptr;
    std::vector<Run> runs;
    std::string previous;
    for (unsigned tick = 0;; ++tick) {
        if (tick % 8 == 0) {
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
            std::vector<Run> latest = ReadRuns(fields);
            Report(runs, latest);
            runs.swap(latest);
            const int requested = InterlockedExchange(&g_requested, 0);
            if (cheats) Cheat(fields, runs, requested, protectedRun);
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
