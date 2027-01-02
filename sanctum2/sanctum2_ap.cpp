// Sanctum 2 Archipelago mod, loaded as a forwarding dinput8.dll proxy.
// It restricts maps and equipment to the client's state file and reports cleared waves.
// Save data and game files are not modified; every patch is in memory only.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <unknwn.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <map>
#include <set>
#include <string>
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

// Objects can be freed under us during level changes, so every access is guarded.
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
char* OuterOf(const char* object) { return Get<char*>(object, g_outer); }

std::string OutermostName(char* object) {
    for (int depth = 0; depth < 16; ++depth) {
        char* outer = OuterOf(object);
        if (!outer) break;
        object = outer;
    }
    return NameOf(object);
}

std::string Lower(std::string text) {
    for (char& c : text)
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return text;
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
                 NameOf(OuterOf(object)) == "Vector" && OutermostName(object) == "Core")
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
    std::string name;
    size_t offset, size;
    char* object;
};
std::map<char*, std::vector<Property>> g_members;  // class, struct or array property -> own properties

// UProperty's ArrayDim and ElementSize sit together; Vector's floats read 1 and 4.
size_t FindArrayDim() {
    for (int i = 0; i < ObjectCount(); ++i) {
        char* object = ObjectAt(i);
        if (NameOf(object) != "X" || NameOf(ClassOf(object)) != "FloatProperty" ||
            NameOf(OuterOf(object)) != "Vector") continue;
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
        const std::string type = NameOf(ClassOf(object));
        if (type.size() < 8 || type.compare(type.size() - 8, 8, "Property")) continue;
        g_members[OuterOf(object)].push_back(
            {NameOf(object), static_cast<size_t>(Get<int>(object, g_offsetField)),
             static_cast<size_t>(arrayDim ? Get<int>(object, arrayDim + 4) : 4), object});
    }
}

bool g_reindex;

const Property* FindProperty(char* cls, const char* name) {
    for (int depth = 0; cls && depth < 32; ++depth, cls = Get<char*>(cls, g_super)) {
        auto found = g_members.find(cls);
        if (found == g_members.end()) continue;
        for (const Property& property : found->second)
            if (property.name == name) return &property;
    }
    g_reindex = true;  // its package may have loaded since the last index
    return nullptr;
}

const Property* InnerOf(const Property& array) {
    auto found = g_members.find(array.object);
    return found == g_members.end() || found->second.empty() ? nullptr : &found->second.front();
}

// The ScriptStruct a StructProperty holds.
char* StructOf(const Property& property) {
    for (size_t at = g_offsetField + 4; at <= g_offsetField + 0x60; at += 4) {
        char* value = Get<char*>(property.object, at);
        if (value && NameOf(ClassOf(value)) == "ScriptStruct") return value;
    }
    return nullptr;
}

// ---- client state ----

struct State {
    bool active = false;
    std::wstring session;
    std::set<std::string> maps, unlocks;  // maps are lower case
    bool forceFeats = false;
    std::vector<std::string> feats;
    int resources = 0;
};

State g_state;
std::wstring g_root;
std::string g_stateText;

bool ReadText(const std::wstring& path, std::string& text) {
    FILE* file = _wfsopen(path.c_str(), L"rb", _SH_DENYNO);
    if (!file) return false;
    text.clear();
    char buffer[4096];
    for (size_t got; (got = fread(buffer, 1, sizeof(buffer), file)) > 0 && text.size() < 0x100000;)
        text.append(buffer, got);
    fclose(file);
    return true;
}

std::vector<std::string> Words(const std::string& text) {
    std::vector<std::string> words;
    std::string word;
    for (char c : text) {
        if (c == ' ' || c == '\r' || c == '\n') {
            if (!word.empty()) words.push_back(word);
            word.clear();
        } else word += c;
    }
    if (!word.empty()) words.push_back(word);
    return words;
}

bool ParseState(const std::string& text, State& state) {
    bool header = false, complete = false;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::vector<std::string> words = Words(text.substr(start, end - start));
        start = end + 1;
        if (words.empty()) continue;
        if (!header) {
            if (words.size() != 2 || words[0] != "sanctum2-ap" || words[1] != "1") return false;
            header = true;
        } else if (words[0] == "map" && words.size() == 2) state.maps.insert(Lower(words[1]));
        else if (words[0] == "unlock" && words.size() == 2) state.unlocks.insert(words[1]);
        else if (words[0] == "feats") {
            state.forceFeats = true;
            state.feats.assign(words.begin() + 1, words.end());
        } else if (words[0] == "resources" && words.size() == 2) state.resources = atoi(words[1].c_str());
        else if (words[0] == "end") complete = true;
    }
    return header && complete;
}

// Keeps the previous state if the files are mid-replacement or invalid.
void LoadState() {
    std::string session, text;
    if (!ReadText(g_root + L"active.txt", session)) {
        if (GetFileAttributesW((g_root + L"active.txt").c_str()) == INVALID_FILE_ATTRIBUTES && g_state.active) {
            Log("AP session removed; restoring the game");
            g_state = State();
            g_stateText.clear();
        }
        return;
    }
    const std::vector<std::string> name = Words(session);
    if (name.size() != 1 || name[0].find_first_of("\\/.:") != std::string::npos) return;
    const std::wstring folder = g_root + std::wstring(name[0].begin(), name[0].end()) + L"\\";
    if (!ReadText(folder + L"state.txt", text)) return;
    if (folder == g_state.session && text == g_stateText) return;
    State state;
    if (!ParseState(text, state)) return;
    state.active = true;
    state.session = folder;
    g_state = state;
    g_stateText = text;
    Log("AP state: %u maps, %u unlocks, %d bonus resources", static_cast<unsigned>(state.maps.size()),
        static_cast<unsigned>(state.unlocks.size()), state.resources);
}

void Report(const std::string& line) {
    Log("EVENT %s", line.c_str());
    FILE* file = _wfsopen((g_state.session + L"events.txt").c_str(), L"ab", _SH_DENYNO);
    if (!file) {
        Log("could not write events.txt");
        return;
    }
    fprintf(file, "%s\n", line.c_str());
    fclose(file);
}

// ---- object scan ----

enum Kind : unsigned {
    kProgressionInfo = 1, kMapProvider = 2, kDlcManager = 4, kAnyGri = 8,
    kGri = 16, kCampaign = 32, kPri = 64, kProgression = 128,
};

unsigned Classify(char* cls) {
    const std::string own = NameOf(cls);
    unsigned kind = 0;
    if (own == "SGGame") kind |= kCampaign;  // other modes are subclasses
    if (own == "SGGameReplicationInfo") kind |= kGri;
    for (int depth = 0; cls && depth < 32; ++depth, cls = Get<char*>(cls, g_super)) {
        const std::string name = NameOf(cls);
        if (name == "SGProgressionInfo") kind |= kProgressionInfo;
        else if (name == "SGMapProvider") kind |= kMapProvider;
        else if (name == "SGDownloadableContentManager") kind |= kDlcManager;
        else if (name == "GameReplicationInfo") kind |= kAnyGri;
        else if (name == "SGPlayerReplicationInfo") kind |= kPri;
        else if (name == "SGProgression") kind |= kProgression;
    }
    return kind;
}

struct Scan {
    std::vector<char*> unlockOwners, mapProviders, dlcManagers, gris, pris, progressions;
    std::set<std::string> campaignMaps;
    std::map<std::string, char*> functions;  // "Class.Function"
    std::map<std::string, char*> classes;    // classes named SG*
    bool anyGri = false;
};

Scan ScanObjects() {
    static std::map<char*, std::pair<int, unsigned>> kinds;
    static std::map<char*, std::string> metas;  // class objects that are Class or Function
    Scan scan;
    const int count = ObjectCount();
    for (int i = 0; i < count; ++i) {
        char* object = ObjectAt(i);
        if (!object) continue;
        char* cls = ClassOf(object);
        const int nameIndex = Get<int>(cls, g_name);
        auto found = kinds.find(cls);
        if (found == kinds.end() || found->second.first != nameIndex) {
            kinds[cls] = {nameIndex, Classify(cls)};
            found = kinds.find(cls);
            const std::string name = NameOf(cls);
            if (name == "Class" || name == "Function") metas[cls] = name;
            else metas.erase(cls);
        }
        const auto meta = metas.find(cls);
        if (meta != metas.end()) {
            const std::string name = NameOf(object);
            if (meta->second == "Class") {
                if (name.compare(0, 2, "SG") == 0) scan.classes[name] = object;
            } else if (name == "SetupScene" || name == "GetAllUnlocksUntilLevel" || name == "ClientUnlockAchievement" ||
                       name == "GetCompletionForContinent" || name == "SetupWeaponButtons") {
                scan.functions[NameOf(OuterOf(object)) + "." + name] = object;
            }
            continue;
        }
        const unsigned kind = found->second.second;
        if (!kind) continue;
        const bool isDefault = NameOf(object).compare(0, 9, "Default__") == 0;
        if (kind & kDlcManager) scan.dlcManagers.push_back(object);
        if (isDefault) {
            if (kind & kProgressionInfo) scan.unlockOwners.push_back(object);
            if (kind & kMapProvider) scan.mapProviders.push_back(object);
            continue;
        }
        if (kind & kAnyGri) scan.anyGri = true;
        if (kind & kGri) scan.gris.push_back(object);
        if (kind & kCampaign) scan.campaignMaps.insert(Lower(OutermostName(object)));
        if (kind & kPri) scan.pris.push_back(object);
        if (kind & kProgression) scan.progressions.push_back(object);
    }
    return scan;
}

// ---- unlock lists ----

// Every element ever seen in each list, so locked ones can come back.
std::map<char*, std::vector<char*>> g_lists;

void FilterList(char* address, bool slots) {
    const Array array = Get<Array>(address);
    if (array.num < 0 || array.num > 1000 || array.max < array.num) return;
    std::vector<char*> current(array.num);
    if (array.num && !Read(array.data, current.data(), array.num * sizeof(char*))) return;
    std::vector<char*>& all = g_lists[address];
    for (char* item : current)  // the two starting weapon slots are identical entries
        if (std::count(all.begin(), all.end(), item) < std::count(current.begin(), current.end(), item))
            all.push_back(item);

    std::vector<char*> wanted;
    for (char* item : all) {
        const std::string name = NameOf(item);
        // Slots all stay, except the one that lets the character's default weapon be swapped out.
        const bool allowed = slots ? name != "SGUnlockablePrimaryWeapon" : g_state.unlocks.count(name) != 0;
        if (!g_state.active || allowed) wanted.push_back(item);
    }
    const int count = static_cast<int>(wanted.size());
    if (count > array.max || wanted == current) return;
    if (count && !Write(array.data, wanted.data(), count * sizeof(char*))) return;
    Write(address + offsetof(Array, num), &count, sizeof(count));
}

void FilterUnlocks(char* owner, const char* propertyName) {
    const Property* outer = FindProperty(ClassOf(owner), propertyName);
    if (!outer) return;
    const Property* inner = InnerOf(*outer);
    char* type = inner ? StructOf(*inner) : nullptr;
    if (!type) return;
    const Array levels = Get<Array>(owner, outer->offset);
    if (levels.num <= 0 || levels.num > 200) return;
    for (const char* name : {"Towers", "Weapons", "Perks", "Characters", "Slots"}) {
        const Property* list = FindProperty(type, name);
        if (!list) continue;
        for (int level = 0; level < levels.num; ++level)
            FilterList(reinterpret_cast<char*>(levels.data) + level * inner->size + list->offset,
                       strcmp(name, "Slots") == 0);
    }
}

// ---- maps ----

struct MapList {
    char* data = nullptr;
    int count = 0;
    std::vector<char> original;
};
std::map<char*, MapList> g_mapLists;

std::string StringAt(const char* address) {
    const Array array = Get<Array>(address);
    std::string text;
    for (int i = 0; i < array.num && i < 64; ++i) {
        const wchar_t c = Get<wchar_t>(array.data, i * sizeof(wchar_t));
        if (!c) break;
        text += static_cast<char>(c);
    }
    return text;
}

// Moves allowed maps to the front and shortens the list; all entries stay in the buffer.
void FilterMaps(char* provider) {
    const Property* property = FindProperty(ClassOf(provider), "mAvailableMaps");
    if (!property) return;
    const Property* inner = InnerOf(*property);
    char* type = inner ? StructOf(*inner) : nullptr;
    const Property* file = type ? FindProperty(type, "Filename") : nullptr;
    if (!file || inner->size < 8 || inner->size > 1024) return;

    char* address = provider + property->offset;
    const Array array = Get<Array>(address);
    MapList& list = g_mapLists[address];
    if (list.data != reinterpret_cast<char*>(array.data)) {
        if (array.num <= 0 || array.num > 200) return;
        list.original.resize(array.num * inner->size);
        if (!Read(array.data, list.original.data(), list.original.size())) return;
        list.data = reinterpret_cast<char*>(array.data);
        list.count = array.num;
    }

    std::vector<int> order;
    std::vector<bool> allowed(list.count);
    for (int i = 0; i < list.count; ++i) {
        const char* entry = list.original.data() + i * inner->size;
        allowed[i] = !g_state.active || g_state.maps.count(Lower(StringAt(entry + file->offset)));
        if (allowed[i]) order.push_back(i);
    }
    const int visible = static_cast<int>(order.size());
    for (int i = 0; i < list.count; ++i)
        if (!allowed[i]) order.push_back(i);

    std::vector<char> wanted(list.original.size()), current(list.original.size());
    for (int i = 0; i < list.count; ++i)
        memcpy(wanted.data() + i * inner->size, list.original.data() + order[i] * inner->size, inner->size);
    if (!Read(list.data, current.data(), current.size())) return;
    if (current == wanted && array.num == visible) return;
    if (current != wanted && !Write(list.data, wanted.data(), wanted.size())) return;
    Write(address + offsetof(Array, num), &visible, sizeof(visible));
    Log("%s: showing %d of %d maps", NameOf(provider).c_str(), visible, list.count);
}

// ---- script patches ----

struct Patch {
    char* address = nullptr;
    std::vector<unsigned char> original, patched;
    bool failed = false;
};
std::map<std::string, Patch> g_patches;
size_t g_script;  // offset of UFunction's bytecode array

// Returns the address of the only occurrence of the pattern in the function's bytecode.
char* FindInScript(char* function, const std::vector<unsigned char>& pattern) {
    for (size_t at = g_script ? g_script : 0x30; at <= (g_script ? g_script : 0x100); at += 4) {
        const Array script = Get<Array>(function, at);
        if (script.num < 16 || script.num > 100000 || script.max < script.num) continue;
        std::vector<unsigned char> code(script.num);
        if (!Read(script.data, code.data(), code.size())) continue;
        auto first = std::search(code.begin(), code.end(), pattern.begin(), pattern.end());
        if (first == code.end() || std::search(first + 1, code.end(), pattern.begin(), pattern.end()) != code.end())
            continue;
        g_script = at;
        return reinterpret_cast<char*>(script.data) + (first - code.begin());
    }
    return nullptr;
}

void Apply(const char* label, Patch& patch) {
    if (!patch.address) return;
    std::vector<unsigned char> current(patch.original.size());
    if (!Read(patch.address, current.data(), current.size())) return;
    const auto& wanted = g_state.active ? patch.patched : patch.original;
    if (current == wanted) return;
    if (current != patch.original && current != patch.patched) {
        patch.address = nullptr;  // the function was reloaded
        return;
    }
    if (Write(patch.address, wanted.data(), wanted.size()))
        Log("%s %s", g_state.active ? "patched" : "restored", label);
}

void PatchScript(const Scan& scan, const char* function, const std::vector<unsigned char>& original,
                 const std::vector<unsigned char>& patched) {
    Patch& patch = g_patches[function];
    if (!patch.address && g_state.active) {
        const auto found = scan.functions.find(function);
        if (found != scan.functions.end()) {
            patch.address = FindInScript(found->second, original);
            patch.original = original;
            patch.patched = patched;
            if (!patch.address && !patch.failed) Log("FAILED to find the code to patch in %s", function);
            patch.failed = !patch.address;
        }
    }
    Apply(function, patch);
}

// In memory, script object references are 8 bytes even though the game is 32-bit.
using Code = std::vector<unsigned char>;

Code Local(const Property& property) {
    Code code(9, 0);
    memcpy(code.data() + 1, &property.object, 4);
    return code;
}

Code Join(std::initializer_list<Code> parts) {
    Code code;
    for (const Code& part : parts) code.insert(code.end(), part.begin(), part.end());
    return code;
}

// GetAllUnlocksUntilLevel reads its Level parameter once; make that a constant above every rank.
void PatchLevelCutoff(const Scan& scan) {
    static const char* name = "SGProgression.GetAllUnlocksUntilLevel";
    const auto found = scan.functions.find(name);
    if (found == scan.functions.end()) {
        Apply(name, g_patches[name]);
        return;
    }
    const Property* level = FindProperty(found->second, "Level");
    if (!level) return;
    // 50 + 0, which is exactly as long as the variable reference it replaces.
    PatchScript(scan, name, Join({Local(*level), {0x16}}), {0x92, 0x1D, 50, 0, 0, 0, 0x2C, 0, 0x16, 0x16});
}

// The loadout screen only shows the primary weapon as locked below rank 40; apply that at every rank.
void PatchPrimarySlot(const Scan& scan) {
    static const char* name = "SGUIWidgetLoadoutScreen.SetupWeaponButtons";
    const auto found = scan.functions.find(name);
    if (found == scan.functions.end()) {
        Apply(name, g_patches[name]);
        return;
    }
    const Property* level = FindProperty(found->second, "CurrentLevel");
    if (!level) return;
    PatchScript(scan, name, Join({{0x96}, Local(*level), {0x2C, 40, 0x16}}),
                Join({{0x96}, Local(*level), {0x2C, 127, 0x16}}));
}

// An area with every map hidden would otherwise show 0/0 as its completion.
void PatchCompletion(const Scan& scan) {
    static const char* name = "SGUIWidgetWorldMap.GetCompletionForContinent";
    const auto found = scan.functions.find(name);
    if (found == scan.functions.end()) {
        Apply(name, g_patches[name]);
        return;
    }
    const Property* percent = FindProperty(found->second, "Percent");
    const Property* completed = FindProperty(found->second, "completedMaps");
    const Property* feats = FindProperty(found->second, "nrOfFoS");
    const Property* maps = FindProperty(found->second, "nrOfMapsOnContinent");
    if (!percent || !completed || !feats || !maps) return;
    const Code p = Local(*percent), c = Local(*completed), f = Local(*feats), m = Local(*maps);
    const Code half = {0x1E, 0, 0, 0, 0x3F};
    // Percent = completed / maps * 0.5; Percent += feats / (5 * maps) * 0.5;
    const Code original = Join({
        {0x0F}, p, {0xAB, 0xAC, 0x38, 0x3F}, c, {0x38, 0x3F}, m, {0x16}, half, {0x16},
        {0xB8}, p, {0xAB, 0xAC, 0x38, 0x3F}, f, {0x38, 0x3F, 0x90, 0x2C, 5}, m, {0x16, 0x16}, half, {0x16, 0x16},
    });
    // Percent = float(completed * 5 + feats) / (float(Max(maps, 1)) * 10.0);
    Code patched = Join({
        {0x0F}, p, {0xAC, 0x38, 0x3F, 0x92, 0x90}, c, {0x2C, 5, 0x16}, f, {0x16},
        {0xAB, 0x38, 0x3F, 0xFA}, m, {0x26, 0x16}, {0x1E, 0, 0, 0x20, 0x41}, {0x16, 0x16},
    });
    patched.resize(original.size(), 0x0B);
    PatchScript(scan, name, original, patched);
}

// Hidden maps would make "all maps completed" achievements unlock falsely, so block unlocks.
void PatchAchievements(const Scan& scan) {
    static const char* name = "SGPlayerControllerGame.ClientUnlockAchievement";
    Patch& patch = g_patches[name];
    const auto found = scan.functions.find(name);
    if (!patch.address && g_state.active && g_script && found != scan.functions.end()) {
        const Array script = Get<Array>(found->second, g_script);
        if (script.num >= 2 && script.num < 100000) {
            patch.original.resize(2);
            patch.patched = {0x04, 0x0B};  // return nothing
            if (Read(script.data, patch.original.data(), 2) && patch.original != patch.patched)
                patch.address = reinterpret_cast<char*>(script.data);
        }
    }
    Apply(name, patch);
}

// ---- match ----

struct Match {
    int phase = -1, wave = -1, outcome = -1;
    bool seen = false;
};
std::map<std::pair<char*, int>, Match> g_matches;
std::set<std::pair<char*, int>> g_granted;

int Number(char* object, const char* name, size_t bytes) {
    const Property* property = FindProperty(ClassOf(object), name);
    if (!property) return -1;
    return bytes == 1 ? Get<signed char>(object, property->offset) : Get<int>(object, property->offset);
}

std::pair<char*, int> Key(char* object) { return {object, Get<int>(object, g_name + 4)}; }

void WatchMatches(const Scan& scan) {
    for (char* gri : scan.gris) {
        const std::string map = OutermostName(gri);
        const bool campaign = scan.campaignMaps.count(Lower(map)) != 0;
        const int phase = Number(gri, "mCurrentPhase", 1);
        const int wave = Number(gri, "mCurrentWave", 4);
        const int outcome = Number(gri, "mGameOutcome", 1);
        Match& match = g_matches[Key(gri)];
        if (match.seen && (phase != match.phase || wave != match.wave || outcome != match.outcome))
            Log("%s: phase %d, wave %d, outcome %d%s", map.c_str(), phase, wave, outcome,
                campaign ? "" : " (not campaign)");
        if (match.seen && campaign && g_state.active && g_state.maps.count(Lower(map))) {
            if (match.phase == 1 && phase == 0 && wave >= 1 && outcome != 2)
                Report("wave " + map + " " + std::to_string(wave));
            if (match.outcome != 1 && outcome == 1) Report("win " + map);
        }
        match = {phase, wave, outcome, true};

        // The bonus is added once, after the game has handed out the starting resources.
        if (!campaign || !g_state.active || g_state.resources <= 0 || phase == 1 || wave > 0 || outcome > 0) continue;
        for (char* pri : scan.pris) {
            if (g_granted.count(Key(pri)) || Lower(OutermostName(pri)) != Lower(map)) continue;
            const Property* resources = FindProperty(ClassOf(pri), "mResources");
            if (!resources) continue;
            const int money = Get<int>(pri, resources->offset);
            if (money <= 0) continue;
            const int total = money + g_state.resources;
            if (Write(pri + resources->offset, &total, sizeof(total))) {
                g_granted.insert(Key(pri));
                Log("%s: added %d resources", map.c_str(), g_state.resources);
            }
        }
    }
}

// Writes only into the game's own buffer, so a list can't grow past what it has held before.
void ForceFeats(const Scan& scan) {
    static std::string reported;
    if (!g_state.active || !g_state.forceFeats) return;
    std::vector<char*> wanted;
    for (const std::string& name : g_state.feats) {
        const auto found = scan.classes.find(name);
        if (found == scan.classes.end()) return;
        wanted.push_back(found->second);
    }
    for (char* progression : scan.progressions) {
        const Property* property = FindProperty(ClassOf(progression), "mLastUsedFoS");
        if (!property) continue;
        char* address = progression + property->offset;
        const Array array = Get<Array>(address);
        const int count = static_cast<int>(wanted.size());
        if (array.num < 0 || array.num > 16 || array.max < array.num) continue;
        std::vector<char*> current(array.num);
        if (array.num && !Read(array.data, current.data(), array.num * sizeof(char*))) continue;
        if (current == wanted) continue;
        if (count > array.max) {
            if (reported != g_stateText)
                Log("can't force %d feats; pick that many in the game once, then retry", count);
            reported = g_stateText;
            continue;
        }
        if (count && !Write(array.data, wanted.data(), count * sizeof(char*))) continue;
        Write(address + offsetof(Array, num), &count, sizeof(count));
        Log("forced %d feats", count);
    }
}

void Tick() {
    static unsigned tick, indexed;
    static int indexedCount;
    ++tick;
    LoadState();
    const int count = ObjectCount();
    if (!indexedCount || abs(count - indexedCount) > 500 || (g_reindex && tick - indexed > 40)) {
        IndexProperties();
        indexed = tick;
        indexedCount = count;
        g_reindex = false;
    }
    const Scan scan = ScanObjects();
    // Nothing is touched until a level is up, by which point DLC content is registered.
    static bool ready;
    ready = ready || scan.anyGri;
    if (!ready) return;

    for (char* owner : scan.unlockOwners) FilterUnlocks(owner, "mThingsToUnlock");
    for (char* owner : scan.dlcManagers) FilterUnlocks(owner, "mAdditionalUnlocks");
    for (char* provider : scan.mapProviders) FilterMaps(provider);
    PatchLevelCutoff(scan);
    // Jump past the "previous level completed" checks.
    PatchScript(scan, "SGUIWidgetLevelSelect.SetupScene", {0x07, 0x33, 0x10}, {0x06, 0x33, 0x10});
    PatchScript(scan, "SGUIWidgetWorldMap.SetupScene", {0x07, 0x6A, 0x05}, {0x06, 0x6A, 0x05});
    PatchPrimarySlot(scan);
    PatchCompletion(scan);
    PatchAchievements(scan);
    ForceFeats(scan);
    WatchMatches(scan);
}

DWORD WINAPI Run(void*) {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(g_self, path, MAX_PATH);
    std::wstring folder(path);
    folder.erase(folder.find_last_of(L'\\') + 1);
    g_log = _wfsopen((folder + L"sanctum2_ap.log").c_str(), L"w", _SH_DENYNO);
    Log("Sanctum 2 AP mod loaded");

    wchar_t local[MAX_PATH];
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH)) {
        Log("FAILED: LOCALAPPDATA is not set");
        return 0;
    }
    g_root = std::wstring(local) + L"\\Sanctum2AP\\";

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
    Log("engine tables found");
    for (;; Sleep(250)) Tick();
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
        if (HANDLE thread = CreateThread(nullptr, 0, Run, nullptr, 0, nullptr)) CloseHandle(thread);
    }
    return TRUE;
}
