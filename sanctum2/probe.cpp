// Read-only Sanctum 2 probe, loaded as a forwarding dinput8.dll proxy.
// It never writes to game memory. It logs to sanctum2_ap.log and dumps the
// game's SG* classes to sanctum2_classes.txt, both beside the DLL.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <unknwn.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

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
size_t g_nameText, g_index, g_name, g_class, g_outer, g_super, g_offsetField;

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
int ObjectCount() { return Get<Array>(g_objects).num; }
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
    std::vector<char*> sample;
    for (int i = 1; i < ObjectCount() && sample.size() < 400; i += ObjectCount() / 500 + 1)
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
        int matched = 0;
        for (char* object : sample) {
            char* parent = Get<char*>(ClassOf(object), outer);
            if (parent && NameOf(ClassOf(parent)) == "Package") ++matched;
        }
        if (matched * 10 >= static_cast<int>(sample.size()) * 9) {
            g_outer = outer;
            return true;
        }
    }
    return false;
}

// Calibrates property value offsets on Core.Object.Vector's X, Y, Z (0, 4, 8)
// and the superclass pointer on Actor : Object.
bool FindReflection() {
    char* axis[3] = {};
    char* actor = nullptr;
    char* base = nullptr;
    for (int i = 0; i < ObjectCount(); ++i) {
        char* object = ObjectAt(i);
        const std::string name = NameOf(object);
        if (name == "Actor" && NameOf(ClassOf(object)) == "Class") actor = object;
        else if (name == "Object" && NameOf(ClassOf(object)) == "Class") base = object;
        else if ((name == "X" || name == "Y" || name == "Z") && NameOf(ClassOf(object)) == "FloatProperty" &&
                 NameOf(Get<char*>(object, g_outer)) == "Vector" && OutermostName(object) == "Core")
            axis[name[0] - 'X'] = object;
    }
    if (!actor || !base || !axis[0] || !axis[1] || !axis[2]) return false;
    g_super = g_offsetField = 0;
    for (size_t at = 0x30; at <= 0x100 && !g_super; at += 4)
        if (Get<char*>(actor, at) == base) g_super = at;
    for (size_t at = 0x30; at <= 0x100 && !g_offsetField; at += 4)
        if (Get<int>(axis[0], at) == 0 && Get<int>(axis[1], at) == 4 && Get<int>(axis[2], at) == 8) g_offsetField = at;
    return g_super && g_offsetField;
}

struct Property {
    std::string name, type;
    size_t offset, count, size;  // count > 1 for fixed-size arrays
    char* object;
};
std::map<char*, std::vector<Property>> g_members;  // class or struct -> own properties

// UProperty's ArrayDim and ElementSize sit together; Vector's floats read 1 and 4.
size_t FindArrayDim() {
    for (int i = 0; i < ObjectCount(); ++i) {
        char* object = ObjectAt(i);
        if (NameOf(object) != "X" || NameOf(ClassOf(object)) != "FloatProperty" ||
            NameOf(Get<char*>(object, g_outer)) != "Vector") continue;
        for (size_t at = 0x30; at + 4 < g_offsetField; at += 4)
            if (Get<int>(object, at) == 1 && Get<int>(object, at + 4) == 4) return at;
    }
    return 0;
}

void IndexProperties() {
    static const size_t arrayDim = FindArrayDim();
    g_members.clear();
    for (int i = 0; i < ObjectCount(); ++i) {
        char* object = ObjectAt(i);
        if (!object) continue;
        std::string type = NameOf(ClassOf(object));
        if (type.size() < 8 || type.compare(type.size() - 8, 8, "Property")) continue;
        const int count = arrayDim ? Get<int>(object, arrayDim) : 1;
        g_members[Get<char*>(object, g_outer)].push_back(
            {NameOf(object), type, static_cast<size_t>(Get<int>(object, g_offsetField)),
             static_cast<size_t>(count > 0 && count <= 16 ? count : 1),
             static_cast<size_t>(arrayDim ? Get<int>(object, arrayDim + 4) : 4), object});
    }
}

// The ScriptStruct a StructProperty holds.
char* StructOf(const Property& property) {
    for (size_t at = g_offsetField + 4; at <= g_offsetField + 0x60; at += 4) {
        char* value = Get<char*>(property.object, at);
        if (value && NameOf(ClassOf(value)) == "ScriptStruct") return value;
    }
    return nullptr;
}

struct Field {
    std::string name, type;
    size_t offset;
};

// Camera and network values that change constantly and say nothing about the game.
bool IsNoise(const std::string& name) {
    static const char* prefixes[] = {"mLastPingSent", "CalcView", "mCachedLookAtLocation", "mLastVelocity",
                                     "mLastRotation", "mLastPathingTime", "mStartedInactiveTime"};
    for (const char* prefix : prefixes)
        if (name.compare(0, strlen(prefix), prefix) == 0) return true;
    return false;
}

void AddFields(char* owner, const std::string& prefix, size_t base, int depth, std::vector<Field>& fields) {
    for (const Property& property : g_members[owner]) {
        if (IsNoise(property.name)) continue;
        for (size_t i = 0; i < property.count; ++i) {
            const std::string name =
                prefix + property.name + (property.count > 1 ? "[" + std::to_string(i) + "]" : "");
            const size_t offset = base + property.offset + i * property.size;
            if (property.type == "StructProperty") {
                if (depth < 2)
                    if (char* inner = StructOf(property)) AddFields(inner, name + ".", offset, depth + 1, fields);
            } else if (property.type == "IntProperty" || property.type == "ByteProperty" ||
                       property.type == "FloatProperty" || property.type == "BoolProperty" ||
                       property.type == "ArrayProperty" || property.type == "ClassProperty" ||
                       property.type == "ObjectProperty") {
                fields.push_back({name, property.type, offset});
            }
        }
    }
}

bool IsGameClass(const std::string& name) { return name.compare(0, 2, "SG") == 0; }

struct ClassInfo {
    std::string name;
    bool tracked = false;
    std::vector<Field> fields;
};

ClassInfo Describe(char* cls) {
    ClassInfo info;
    info.name = NameOf(cls);
    std::vector<char*> chain;
    for (char* at = cls; at && chain.size() < 32; at = Get<char*>(at, g_super)) chain.push_back(at);
    for (char* at : chain) {
        const std::string name = NameOf(at);
        if (name == "GameInfo" || name == "GameReplicationInfo" || name == "PlayerController" ||
            name == "PlayerReplicationInfo" || name == "SGCore" || name == "SGProgression")
            info.tracked = true;
    }
    if (info.tracked && IsGameClass(NameOf(cls)))
        for (char* at : chain)
            if (IsGameClass(NameOf(at))) AddFields(at, "", 0, 0, info.fields);
    return info;
}

std::vector<char*> GameClasses() {
    std::vector<char*> classes;
    for (int i = 0; i < ObjectCount(); ++i) {
        char* object = ObjectAt(i);
        if (object && NameOf(ClassOf(object)) == "Class" && IsGameClass(NameOf(object))) classes.push_back(object);
    }
    return classes;
}

void DumpClasses(const std::wstring& path, const std::vector<char*>& classes) {
    FILE* file = _wfsopen(path.c_str(), L"w", _SH_DENYNO);
    if (!file) return;
    for (char* cls : classes) {
        fprintf(file, "class %s : %s\n", NameOf(cls).c_str(), NameOf(Get<char*>(cls, g_super)).c_str());
        for (const Property& property : g_members[cls])
            fprintf(file, "  %s %s @0x%x\n", property.type.c_str(), property.name.c_str(),
                    static_cast<unsigned>(property.offset));
    }
    fclose(file);
}

// The object's name if the pointer is a live object, otherwise empty.
std::string ObjectName(char* object) {
    if (!object) return {};
    const int index = Get<int>(object, g_index);
    return index >= 0 && index < ObjectCount() && ObjectAt(index) == object ? NameOf(object) : std::string();
}

std::string Value(const char* object, const Field& field) {
    if (field.type == "ByteProperty") return std::to_string(Get<unsigned char>(object, field.offset));
    if (field.type == "IntProperty") return std::to_string(Get<int>(object, field.offset));
    if (field.type == "ClassProperty" || field.type == "ObjectProperty")
        return ObjectName(Get<char*>(object, field.offset));
    if (field.type == "ArrayProperty") {
        const Array array = Get<Array>(object, field.offset);
        if (array.num <= 0 || array.num > 100000) return {};
        std::string text = std::to_string(array.num), items;
        for (int i = 0; i < array.num && i < 24; ++i) {
            const std::string name = ObjectName(Get<char*>(array.data + i));
            if (!name.empty()) items += (items.empty() ? "" : ", ") + name;
        }
        return items.empty() ? text : text + " [" + items + "]";
    }
    char text[32];
    if (field.type == "FloatProperty") sprintf_s(text, "%g", Get<float>(object, field.offset));
    // Neighbouring bools share one word; see the class dump for their order.
    else sprintf_s(text, "bits 0x%08x", Get<unsigned>(object, field.offset));
    return text;
}

// Timers and the like would drown the log.
constexpr int kFloatLimit = 60, kLimit = 2000;

void Watch(const std::wstring& dumpPath) {
    std::map<char*, ClassInfo> classes;
    std::map<std::pair<char*, std::string>, std::map<std::string, std::string>> values;
    std::map<std::string, int> changes;
    size_t dumped = 0;

    for (unsigned tick = 0;; ++tick, Sleep(500)) {
        if (tick % 20 == 0) {
            classes.clear();  // a class may have been described while still loading
            const std::vector<char*> game = GameClasses();
            if (game.size() != dumped) {  // more packages loaded (DLC, maps)
                IndexProperties();
                DumpClasses(dumpPath, game);
                dumped = game.size();
                Log("%u game classes; dumped", static_cast<unsigned>(dumped));
            }
        }

        std::set<std::pair<char*, std::string>> live;
        for (int i = 0; i < ObjectCount(); ++i) {
            char* object = ObjectAt(i);
            if (!object) continue;
            char* cls = ClassOf(object);
            auto found = classes.find(cls);
            if (found == classes.end()) found = classes.emplace(cls, Describe(cls)).first;
            if (!found->second.tracked) continue;
            const std::string className = NameOf(cls);
            if (className != found->second.name) {  // the address was reused
                classes.erase(found);
                continue;
            }
            const std::string name = NameOf(object);
            if (name.compare(0, 9, "Default__") == 0) continue;

            const auto key = std::make_pair(object, className + " " + name + " " +
                                            std::to_string(Get<int>(object, g_name + 4)));
            live.insert(key);
            const bool fresh = !values.count(key);
            std::map<std::string, std::string>& previous = values[key];
            if (fresh) Log("+ %s %s in %s", className.c_str(), name.c_str(), OutermostName(object).c_str());

            for (const Field& field : found->second.fields) {
                const std::string value = Value(object, field);
                const auto known = previous.find(field.name);
                const bool first = known == previous.end();
                if (!first && known->second == value) continue;
                previous[field.name] = value;
                if (first && (value.empty() || value == "0" || value == "bits 0x00000000")) continue;

                if (!first) {
                    const int count = ++changes[className + "." + field.name];
                    const int limit = field.type == "FloatProperty" ? kFloatLimit : kLimit;
                    if (count == limit) Log("muting noisy %s.%s", className.c_str(), field.name.c_str());
                    if (count >= limit) continue;
                }
                Log("  %s.%s = %s", className.c_str(), field.name.c_str(), value.empty() ? "None" : value.c_str());
            }
        }
        for (auto it = values.begin(); it != values.end();) {
            if (live.count(it->first)) ++it;
            else {
                Log("- %s", it->first.second.c_str());
                it = values.erase(it);
            }
        }
    }
}

DWORD WINAPI Probe(void*) {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(g_self, path, MAX_PATH);
    std::wstring folder(path);
    folder.erase(folder.find_last_of(L'\\') + 1);
    g_log = _wfsopen((folder + L"sanctum2_ap.log").c_str(), L"w", _SH_DENYNO);
    Log("Sanctum 2 probe loaded (read-only)");

    bool ready = false;
    for (int attempt = 0; attempt < 90 && !ready; ++attempt) {
        Sleep(2000);
        ready = FindNames() && FindObjects() && FindOffsets() && FindReflection();
    }
    if (!ready) {
        Log("FAILED to find engine tables: names=%p objects=%p name=0x%x class=0x%x outer=0x%x",
            g_names, g_objects, static_cast<unsigned>(g_name), static_cast<unsigned>(g_class),
            static_cast<unsigned>(g_outer));
        return 0;
    }
    Log("offsets: nameText=0x%x index=0x%x name=0x%x class=0x%x outer=0x%x super=0x%x property=0x%x",
        static_cast<unsigned>(g_nameText), static_cast<unsigned>(g_index), static_cast<unsigned>(g_name),
        static_cast<unsigned>(g_class), static_cast<unsigned>(g_outer), static_cast<unsigned>(g_super),
        static_cast<unsigned>(g_offsetField));
    Watch(folder + L"sanctum2_classes.txt");
    return 0;
}

}  // namespace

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
