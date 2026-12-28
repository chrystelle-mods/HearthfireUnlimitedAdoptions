#include "Homes.h"

#include "Children.h"
#include "Strings.h"

#include <deque>
#include <fstream>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <unordered_set>

namespace HUA::Homes
{
    namespace
    {
        constexpr auto          kHearthfire = "HearthFires.esm"sv;
        constexpr auto          kSkyrim     = "Skyrim.esm"sv;
        constexpr auto          kScript     = "HearthfireUnlimitedAdoptions"sv;
        constexpr int           kOurHome    = 119;
        constexpr std::uint32_t kSerial     = 'HOME';

        struct Marker { RE::FormID type; std::uint32_t count; const char* name; };
        constexpr Marker kRequired[]{
            { 0x425E, 2, "child beds" }, { 0x425D, 1, "child chest" }, { 0x425C, 1, "practice dummy" },
            { 0xD82E, 1, "doll" }, { 0x3F7F, 1, "dining table" }, { 0x4259, 1, "home marker" },
            { 0x425A, 1, "child's room marker" }, { 0x3F30, 2, "chore markers" }, { 0x401B, 2, "scene markers" },
        };
        constexpr RE::FormID kBed           = 0x425E;
        constexpr RE::FormID kArrivalTypes[]{ 0x4259, 0x425A, 0x3F30, 0x401B, 0x3F7F };

        struct Home
        {
            RE::BGSLocation*         location;
            RE::TESObjectCELL*       cell;
            std::vector<RE::FormID>  beds;
            std::vector<RE::FormID>  arrival;
            std::string              missing;
            bool                     scanOnly = false;
        };

        struct Scan
        {
            RE::FormID                                              cell;
            std::unordered_map<RE::FormID, std::vector<RE::FormID>> refs;
        };

        struct State
        {
            bool        owned;
            int         beds;
            int         taken;
            const char* blocked;
        };

        std::deque<Home>                           g_homes;
        std::unordered_map<RE::FormID, Scan>       g_scanned;
        std::unordered_set<RE::FormID>             g_hidden;
        std::shared_mutex                          g_homesLock;
        constexpr std::uint32_t                    kScanSerial   = 'SCAN';
        constexpr std::uint32_t                    kHiddenSerial = 'HIDE';
        constexpr RE::FormID                       kScanTypes[]{ 0x425E, 0x425D, 0x425C, 0xD82E, 0x3F7F, 0x4259, 0x425A, 0x3F30, 0x401B };
        constexpr RE::FormID                       kHomeMarker   = 0x4259;
        std::unordered_map<RE::FormID, RE::FormID> g_parents;
        RE::TESQuest*                              g_adoption = nullptr;
        RE::TESQuest*                              g_adoptable = nullptr;
        RE::TESGlobal*                             g_free  = nullptr;
        RE::TESGlobal*                             g_never = nullptr;
        RE::FormID                                 g_chosen = 0;
        RE::TESQuest*                              g_orphanage = nullptr;
        RE::TESQuest*                              g_marriage = nullptr;
        RE::TESGlobal*                             g_spouseFree = nullptr;
        RE::FormID                                 g_spouseHome = 0;
        constexpr std::uint32_t                    kSpouseSerial = 'SPOU';
        RE::FormID                                 g_orphanHome = 0;
        constexpr std::uint32_t                    kOrphanSerial = 'ORPH';
        std::mutex                                 g_lock;
        std::vector<const Home*>                   g_offered;

        RE::FormID Form(RE::FormID a_id, std::string_view a_file = kHearthfire)
        {
            return RE::TESDataHandler::GetSingleton()->LookupFormID(a_id, a_file);
        }

        RE::FormID VanillaHome(int a_number)
        {
            switch (a_number) {
            case 1: return Form(0x20098, kSkyrim);
            case 2: return Form(0x20555, kSkyrim);
            case 3: return Form(0x1F313, kSkyrim);
            case 4: return Form(0x5E0FD, kSkyrim);
            case 5: return Form(0x1F86F, kSkyrim);
            case 6: return Form(0x3092);
            case 7: return Form(0xBE0A);
            case 8: return Form(0xBE1D);
            default: return 0;
            }
        }

        void ReadParents(const RE::TESFile* a_file, const std::unordered_set<RE::FormID>& a_locations)
        {
            std::ifstream in(std::filesystem::path("Data") / std::string(a_file->GetFilename()), std::ios::binary);
            auto read = [&](auto& a_out) { return static_cast<bool>(in.read(reinterpret_cast<char*>(&a_out), sizeof(a_out))); };
            struct Header { char tag[4]; std::uint32_t size, a, b, c, d; } head;
            if (!in || !read(head)) {
                logger::error("Couldn't read {}.", a_file->GetFilename());
                return;
            }
            in.seekg(head.size, std::ios::cur);
            while (read(head) && std::memcmp(head.tag, "GRUP", 4) == 0) {
                const std::uint64_t end = static_cast<std::uint64_t>(in.tellg()) + head.size - sizeof(Header);
                if (std::memcmp(&head.a, "LCTN", 4) == 0) {
                    while (static_cast<std::uint64_t>(in.tellg()) < end && read(head)) {
                        std::vector<char> data(head.size);
                        if (!in.read(data.data(), data.size())) return;
                        if (!a_locations.contains(a_file->GetRuntimeFormID(head.b))) continue;
                        if (head.a & 0x40000) {
                            logger::warn("{}: location {:08X} is compressed, can't tell which beds need a purchase.", a_file->GetFilename(), head.b);
                            continue;
                        }
                        std::uint32_t wide = 0;
                        for (std::size_t at = 0; at + 6 <= data.size();) {
                            const char*   tag = data.data() + at;
                            std::uint16_t narrow;
                            std::memcpy(&narrow, tag + 4, 2);
                            const std::uint32_t size = wide ? wide : narrow;
                            wide = 0;
                            at += 6;
                            if (at + size > data.size()) break;
                            if (std::memcmp(tag, "XXXX", 4) == 0) {
                                std::memcpy(&wide, data.data() + at, 4);
                            } else if (std::memcmp(tag, "LCEP", 4) == 0 || std::memcmp(tag, "ACEP", 4) == 0) {
                                for (std::uint32_t i = 0; i + 12 <= size; i += 12) {
                                    RE::FormID ids[2];
                                    std::memcpy(ids, data.data() + at + i, 8);
                                    g_parents[a_file->GetRuntimeFormID(ids[0])] = a_file->GetRuntimeFormID(ids[1]);
                                }
                            }
                            at += size;
                        }
                    }
                    return;
                }
                in.seekg(end);
            }
        }

        std::vector<RE::FormID> Scanned(RE::FormID a_location, RE::FormID a_type)
        {
            std::shared_lock lock(g_homesLock);
            const auto scan = g_scanned.find(a_location);
            if (scan == g_scanned.end()) return {};
            const auto refs = scan->second.refs.find(a_type);
            return refs != scan->second.refs.end() ? refs->second : std::vector<RE::FormID>{};
        }

        bool IsScanned(RE::FormID a_location)
        {
            std::shared_lock lock(g_homesLock);
            return g_scanned.contains(a_location);
        }

        bool IsHidden(RE::FormID a_location)
        {
            std::shared_lock lock(g_homesLock);
            return g_hidden.contains(a_location);
        }

        std::vector<const Home*> All()
        {
            std::shared_lock lock(g_homesLock);
            std::vector<const Home*> out;
            for (const auto& home : g_homes) out.push_back(&home);
            return out;
        }

        void Append(std::vector<RE::FormID>& a_to, const std::vector<RE::FormID>& a_from)
        {
            for (const auto id : a_from) {
                if (std::ranges::find(a_to, id) == a_to.end()) a_to.push_back(id);
            }
        }

        std::vector<RE::FormID> Beds(const Home& a_home)
        {
            auto out = a_home.beds;
            Append(out, Scanned(a_home.location->GetFormID(), kBed));
            return out;
        }

        RE::TESObjectREFR* Arrival(const Home& a_home)
        {
            auto ids = a_home.arrival;
            for (const auto type : kArrivalTypes) Append(ids, Scanned(a_home.location->GetFormID(), type));
            for (const auto id : ids) {
                if (auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(id); ref && !ref->IsDeleted()) return ref;
            }
            return nullptr;
        }

        const RE::BSScript::Variable* ScriptVariable(RE::TESQuest* a_quest, const char* a_script, const char* a_variable,
            RE::BSTSmartPointer<RE::BSScript::Object>& a_object)
        {
            auto* vm     = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
            if (!policy || !a_quest) return nullptr;
            const auto handle = policy->GetHandleForObject(RE::TESQuest::FORMTYPE, a_quest);
            if (handle == policy->EmptyHandle() || !vm->FindBoundObject(handle, a_script, a_object) || !a_object) return nullptr;
            return a_object->GetVariable(a_variable);
        }

        bool Built(RE::FormID a_location, const char* a_allowed = "::bAllowChildren_var")
        {
            constexpr std::pair<RE::FormID, RE::FormID> manors[]{ { 0x3092, 0x305E }, { 0xBE0A, 0xBE09 }, { 0xBE1D, 0x10BEE } };
            for (const auto& [location, quest] : manors) {
                if (a_location != Form(location)) continue;
                RE::BSTSmartPointer<RE::BSScript::Object> script;
                const auto* allowed = ScriptVariable(RE::TESForm::LookupByID<RE::TESQuest>(Form(quest)), "BYOHHouseScript", a_allowed, script);
                return allowed && allowed->IsBool() && allowed->GetBool();
            }
            return true;
        }

        RE::FormID CreationHome(int a_number)
        {
            constexpr int kFirst = 101;
            RE::BSTSmartPointer<RE::BSScript::Object> script;
            const auto* homes = ScriptVariable(RE::TESForm::LookupByID<RE::TESQuest>(Form(0xDDB)), "CCHouseQuestScript", "CCHouseInteriorLocs", script);
            const auto  list  = homes && homes->IsArray() ? homes->GetArray() : nullptr;
            if (!list || a_number < kFirst || static_cast<std::uint32_t>(a_number - kFirst) >= list->size()) return 0;
            const auto* home = (*list)[a_number - kFirst].Unpack<RE::BGSLocation*>();
            return home ? home->GetFormID() : 0;
        }

        int Number(RE::FormID a_location)
        {
            for (int i = 1; i <= 8; ++i) {
                if (VanillaHome(i) == a_location) return i;
            }
            return kOurHome;
        }

        bool PlayerOwner(const RE::TESForm* a_owner)
        {
            return a_owner && (a_owner->GetFormID() == 0x7 || a_owner->GetFormID() == 0xDB1);
        }

        bool Owned(const Home& a_home)
        {
            const auto* owner = a_home.cell ? a_home.cell->GetOwner() : nullptr;
            return PlayerOwner(owner) || (!owner && a_home.cell && IsScanned(a_home.location->GetFormID()));
        }

        bool Live(const Home& a_home)
        {
            return !a_home.scanOnly || IsScanned(a_home.location->GetFormID());
        }

        bool ForSpouse(const Home& a_home)
        {
            return Live(a_home) && !IsHidden(a_home.location->GetFormID()) && Owned(a_home) &&
                   Built(a_home.location->GetFormID(), "::bAllowSpouse_var") && Arrival(a_home);
        }

        State Check(const Home& a_home, bool a_showHidden = false)
        {
            State      state{};
            const auto id      = a_home.location->GetFormID();
            const bool scanned = IsScanned(id);
            state.owned = Owned(a_home);
            state.beds  = static_cast<int>(std::ranges::count_if(Beds(a_home), [](RE::FormID a_bed) { return Enabled(a_bed); }));
            state.taken = Children::CountAt(id);
            if (a_home.scanOnly && !scanned)                state.blocked = "not added";
            else if (!scanned && !a_home.missing.empty())   state.blocked = a_home.missing.c_str();
            else if (!a_showHidden && IsHidden(id))         state.blocked = "hidden";
            else if (!state.owned)                          state.blocked = "not yours";
            else if (!Built(a_home.location->GetFormID()))  state.blocked = "children's bedroom not built";
            else if (state.beds <= state.taken)             state.blocked = "no free child bed";
            else if (!Arrival(a_home))                      state.blocked = "no marker to send a child to";
            return state;
        }

        const Home* Find(RE::FormID a_location)
        {
            std::shared_lock lock(g_homesLock);
            const auto it = std::ranges::find_if(g_homes, [&](const Home& h) { return h.location->GetFormID() == a_location; });
            return it != g_homes.end() ? &*it : nullptr;
        }

        template <class F>
        std::vector<const Home*> Where(F a_test)
        {
            std::vector<const Home*> out;
            if (!g_adoption) return out;
            for (const auto* home : All()) {
                if (a_test(*home)) out.push_back(home);
            }
            std::ranges::sort(out, [](const Home* a, const Home* b) {
                return _stricmp(a->location->GetFullName(), b->location->GetFullName()) < 0;
            });
            return out;
        }

        std::vector<const Home*> Free(RE::FormID a_except = 0)
        {
            return Where([&](const Home& a_home) { return a_home.location->GetFormID() != a_except && !Check(a_home).blocked; });
        }

        std::vector<const Home*> SpouseHomes()
        {
            return Where([](const Home& a_home) { return a_home.location->GetFormID() != g_spouseHome && ForSpouse(a_home); });
        }

        void PointSpouse()
        {
            const auto* home = Find(g_spouseHome);
            if (!home || !home->cell || Number(g_spouseHome) != kOurHome) return;
            for (const auto id : { 0xE69, 0xE7C, 0xE8F, 0xEA2, 0xDEE }) {
                auto* package = RE::TESForm::LookupByID<RE::TESPackage>(Form(id));
                auto* data    = package ? skyrim_cast<RE::TESCustomPackageData*>(package->data) : nullptr;
                int   found   = 0;
                for (std::uint16_t i = 0; data && i < data->data.dataSize; ++i) {
                    auto* entry = data->data.data[i];
                    if (!entry || std::string_view(entry->GetTypeName().c_str()) != "Location") continue;
                    auto* location = static_cast<RE::BGSPackageDataLocation*>(entry)->pointer;
                    if (!location || location->locType != RE::PackageLocation::Type::kInCell) continue;
                    location->data.object = home->cell;
                    ++found;
                }
                if (found != 1) logger::error("Spouse routine {:06X}: {} cells, expected 1.", id, found);
            }
        }

        void Test(RE::TESConditionItem* a_item, RE::TESGlobal* a_global, float a_value)
        {
            a_item->data.functionData.function  = RE::FUNCTION_DATA::FunctionID::kGetGlobalValue;
            a_item->data.functionData.params[0] = a_global;
            a_item->data.functionData.params[1] = nullptr;
            a_item->data.comparisonValue.f      = a_value;
            a_item->data.flags.opCode           = RE::CONDITION_ITEM_DATA::OpCode::kEqualTo;
        }

        const Home* Offered(std::int32_t a_index)
        {
            std::scoped_lock lock(g_lock);
            return a_index >= 0 && static_cast<std::size_t>(a_index) < g_offered.size() ? g_offered[a_index] : nullptr;
        }

        std::vector<std::string> Entries(std::vector<const Home*> a_homes)
        {
            std::scoped_lock lock(g_lock);
            g_offered = std::move(a_homes);
            std::vector<std::string> out;
            for (std::size_t i = 0; i < g_offered.size(); ++i) {
                out.push_back(std::format("{};;-1;;{};;{};;0", g_offered[i]->location->GetFullName(), i, i));
            }
            return out;
        }

        std::vector<std::string> GetHomeEntries(RE::StaticFunctionTag*) { return Entries(Free()); }

        std::vector<std::string> GetNewHomeEntries(RE::StaticFunctionTag*, RE::Actor* a_child)
        {
            return Entries(Free(a_child ? Children::HomeOf(a_child->GetFormID()) : 0));
        }

        void SetOrphanHome(RE::StaticFunctionTag*, RE::BGSLocation* a_home)
        {
            g_orphanHome = a_home ? a_home->GetFormID() : 0;
            logger::info("The orphanage's home: {}.", a_home ? a_home->GetFullName() : "none");
        }

        RE::BGSLocation* GetOrphanHome(RE::StaticFunctionTag*)
        {
            return RE::TESForm::LookupByID<RE::BGSLocation>(g_orphanHome);
        }

        std::vector<std::string> GetSpouseHomeEntries(RE::StaticFunctionTag*) { return Entries(SpouseHomes()); }

        bool CanSpouseLiveIn(RE::StaticFunctionTag*, RE::BGSLocation* a_home)
        {
            const auto* home = a_home ? Find(a_home->GetFormID()) : nullptr;
            return home && ForSpouse(*home);
        }

        void SetSpouseHome(RE::StaticFunctionTag*, RE::BGSLocation* a_home)
        {
            g_spouseHome = a_home ? a_home->GetFormID() : 0;
            PointSpouse();
            logger::info("The spouse's home: {}.", a_home ? a_home->GetFullName() : "none");
        }

        RE::BGSLocation* GetHomeLocation(RE::StaticFunctionTag*, std::int32_t a_index)
        {
            const auto* home = Offered(a_index);
            return home ? home->location : nullptr;
        }

        bool IsHomeFree(RE::StaticFunctionTag*, RE::BGSLocation* a_home)
        {
            return a_home && !Blocked(a_home->GetFormID());
        }

        RE::TESObjectREFR* GetHomeMarker(RE::StaticFunctionTag*, RE::BGSLocation* a_home)
        {
            return a_home ? ArrivalAt(a_home->GetFormID()) : nullptr;
        }

        RE::TESObjectREFR* GetHomeChest(RE::StaticFunctionTag*, RE::BGSLocation* a_home)
        {
            if (!a_home) return nullptr;
            for (const auto id : Refs(a_home->GetFormID(), 0x425D)) {
                if (auto* chest = RE::TESForm::LookupByID<RE::TESObjectREFR>(id); chest && Enabled(id)) return chest;
            }
            return nullptr;
        }

        RE::BGSLocation* GetHomeSurroundings(RE::StaticFunctionTag*, RE::BGSLocation* a_home)
        {
            return a_home ? a_home->parentLoc : nullptr;
        }

        std::int32_t GetHomeNumber(RE::StaticFunctionTag*, RE::BGSLocation* a_home)
        {
            return a_home ? Number(a_home->GetFormID()) : 0;
        }

        RE::BGSLocation* GetVanillaHome(RE::StaticFunctionTag*, std::int32_t a_number)
        {
            return RE::TESForm::LookupByID<RE::BGSLocation>(VanillaHome(a_number));
        }

        void SetChosenHome(RE::StaticFunctionTag*, RE::BGSLocation* a_home)
        {
            g_chosen = a_home ? a_home->GetFormID() : 0;
            logger::info("Chosen home: {}.", a_home ? a_home->GetFullName() : "none");
        }

        RE::BGSLocation* GetChosenHome(RE::StaticFunctionTag*)
        {
            return RE::TESForm::LookupByID<RE::BGSLocation>(g_chosen);
        }

        void EndConversation(RE::StaticFunctionTag*)
        {
            logger::info("No home chosen.");
            if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                queue->AddMessage(RE::DialogueMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
            }
        }
    }

    bool Enabled(RE::FormID a_ref, int a_depth)
    {
        auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_ref);
        if (!ref) {
            const auto it = g_parents.find(a_ref);
            return it == g_parents.end() || a_depth > 8 || Enabled(it->second, a_depth + 1);
        }
        if (ref->IsDeleted()) return false;
        if (auto* extra = ref->extraList.GetByType<RE::ExtraEnableStateParent>(); extra && a_depth <= 8) {
            if (auto parent = extra->parent.get()) {
                return Enabled(parent->GetFormID(), a_depth + 1) != ((extra->flags & 1) != 0);
            }
        }
        return !ref->IsDisabled();
    }

    void OnData()
    {
        Strings::Load();
        auto* data  = RE::TESDataHandler::GetSingleton();
        g_adoption  = data->LookupForm<RE::TESQuest>(0x42B4, kHearthfire);
        auto* topic = data->LookupForm<RE::TESTopic>(kHomeTopic, kHearthfire);
        auto* make  = RE::IFormFactory::GetConcreteFormFactoryByType<RE::TESGlobal>();
        if (!g_adoption || !topic || !make) {
            logger::error("Hearthfire's home records weren't found.");
            return;
        }
        g_free  = make->Create();
        g_never = make->Create();
        g_spouseFree = make->Create();
        if (!g_free || !g_never || !g_spouseFree) {
            logger::error("Couldn't create the values the adoption lines test.");
            return;
        }
        g_free->value  = 0.0f;
        g_never->value = 0.0f;
        g_spouseFree->value = 0.0f;
        g_orphanage = data->LookupForm<RE::TESQuest>(0x4286, kHearthfire);
        g_marriage  = data->LookupForm<RE::TESQuest>(0x21382, kSkyrim);
        const auto say = [&](RE::FormID a_topic, const char* a_key, std::string_view a_file = kHearthfire) {
            auto*      line = data->LookupForm<RE::TESTopic>(a_topic, a_file);
            const auto text = Strings::Get(a_key);
            if (line && !text.empty()) line->fullName = text;
        };
        say(kHomeTopic, "$HUA_HomeForChild");
        say(0x3D01, "$HUA_TimeToMove");
        say(kMoveTopic, "$HUA_NewHomeForChild");
        say(kOrphanageTopic, "$HUA_InOneOfMyHomes");
        say(0xC57EE, "$HUA_MoveSomewhereElse", kSkyrim);
        say(kSpouseTopic, "$HUA_NewHomeForSpouse");
        say(kWeddingTopic, "$HUA_HomeForUs");

        if (auto* scheduler = data->LookupForm<RE::TESQuest>(0x401C, kHearthfire)) {
            for (auto* alias : scheduler->aliases) {
                if (alias && alias->aliasName != "Player" && alias->aliasName != "Child1") alias->flags.set(RE::BGSBaseAlias::FLAGS::kOptional);
            }
        }

        std::unordered_set<RE::FormID>         locations;
        std::unordered_set<const RE::TESFile*> files;
        for (auto* location : data->GetFormArray<RE::BGSLocation>()) {
            if (!location) continue;
            std::unordered_map<RE::FormID, std::vector<const RE::SpecialRefData*>> markers;
            for (const auto& ref : location->specialRefs) {
                if (!ref.type) continue;
                auto& known = markers[ref.type->GetFormID()];
                if (std::ranges::none_of(known, [&](const auto* a_known) { return a_known->refData.refID == ref.refData.refID; })) known.push_back(&ref);
            }
            const auto& beds = markers[Form(kBed)];
            if (beds.empty()) continue;

            Home home{ location };
            home.cell = RE::TESForm::LookupByID<RE::TESObjectCELL>(beds.front()->refData.parentSpaceID);
            for (const auto* bed : beds) home.beds.push_back(bed->refData.refID);
            for (const auto type : kArrivalTypes) {
                for (const auto* ref : markers[Form(type)]) home.arrival.push_back(ref->refData.refID);
            }
            for (const auto& need : kRequired) {
                if (markers[Form(need.type)].size() < need.count) {
                    home.missing += std::format("{}{}", home.missing.empty() ? "missing: " : ", ", need.name);
                }
            }
            locations.insert(location->GetFormID());
            if (location->sourceFiles.array) {
                for (const auto* file : *location->sourceFiles.array) files.insert(file);
            }
            g_homes.push_back(std::move(home));
        }
        for (const auto* file : files) ReadParents(file, locations);
        logger::info("{} homes with child beds, {} references that depend on another.", g_homes.size(), g_parents.size());
        if (!data->LookupModByName("UIExtensions.esp")) logger::error("UIExtensions isn't installed: homes can't be chosen.");

        g_adoptable = data->LookupForm<RE::TESQuest>(kAdoptableQuest, kHearthfire);
        for (auto* each : data->GetFormArray<RE::TESTopic>()) {
            if (!each || !each->ownerQuest || !each->topicInfos) continue;
            if (each->ownerQuest != g_adoptable && each->ownerQuest != g_adoption && each->ownerQuest != g_orphanage && each->ownerQuest != g_marriage) continue;
            for (std::uint32_t i = 0; i < each->numTopicInfos; ++i) {
                if (each->topicInfos[i]) Patch(each->topicInfos[i]);
            }
        }
    }

    static void TestAll(RE::TESTopicInfo* a_info, RE::TESGlobal* a_global, float a_value, bool a_faction = false)
    {
        using Function = RE::FUNCTION_DATA::FunctionID;
        for (auto* item = a_info->objConditions.head; item; item = item->next) {
            const auto function = item->data.functionData.function.get();
            if (function != Function::kGetVMQuestVariable && !(a_faction && function == Function::kGetInFaction)) continue;
            item->data.object = RE::CONDITIONITEMOBJECT::kSelf;
            Test(item, a_global, a_value);
        }
    }

    static std::unordered_set<RE::FormID> Forms(std::initializer_list<RE::FormID> a_hearthfire, std::initializer_list<RE::FormID> a_skyrim = {})
    {
        std::unordered_set<RE::FormID> out;
        for (const auto id : a_hearthfire) out.insert(Form(id));
        for (const auto id : a_skyrim) out.insert(Form(id, kSkyrim));
        return out;
    }

    void PatchOrphanage(RE::TESTopicInfo* a_info)
    {
        static const auto houseLines = Forms({ 0x3D33, 0x3D34, 0x3D35, 0x3D36, 0x3D37, 0x3D46, 0x3D47, 0x3D48, 0xB61, 0xB63, 0xB64, 0xB65, 0xB66, 0xB67,
            0xB68, 0xB69, 0xB6A, 0xB6B, 0xB6C, 0xB6D, 0xB6E, 0xB6F, 0xB70, 0xB71, 0xB72, 0xB73, 0xB74 });
        static const auto needHome   = Forms({ 0xC62, 0x3DCA, 0x3DB6, 0x3D81 });
        static const std::unordered_map<RE::FormID, int> noHome{ { Form(0x3E17), 2 }, { Form(0x3D8E), 1 }, { Form(0xC5D), 1 } };
        const auto id = a_info->GetFormID();
        if (houseLines.contains(a_info->parentTopic->GetFormID())) {
            TestAll(a_info, g_never, 1.0f);
        } else if (needHome.contains(id)) {
            TestAll(a_info, g_free, 1.0f);
        } else if (id == Form(0x3DD4)) {
            TestAll(a_info, g_free, 0.0f);
        } else if (const auto it = noHome.find(id); it != noHome.end()) {
            auto* item = a_info->objConditions.head;
            for (int i = 0; item && i < it->second; ++i) item = item->next;
            if (item && item->data.functionData.function == RE::FUNCTION_DATA::FunctionID::kGetVMQuestVariable) Test(item, g_free, 0.0f);
        }
    }

    void PatchMarriage(RE::TESTopicInfo* a_info)
    {
        static const auto houseLines = Forms(
            { 0x9AD, 0x9EE, 0x9EF, 0x9F4, 0x9F9, 0xA07, 0xA0A, 0xA15, 0xA16, 0xA1A, 0xB4B, 0xB4C, 0xB4E, 0xB50, 0xB52, 0xB53, 0xB56, 0xB5F, 0xB60,
                0xB75, 0xB77, 0xB78, 0xB79, 0xB7A, 0xB7B, 0xB7C, 0xB7D, 0xBC1, 0xBC4, 0xBCB, 0xBD8, 0xBD9, 0xC1D, 0xC42, 0xC43, 0xC56, 0xC57, 0xC58,
                0x3D6B, 0x3D6C, 0x3D6D, 0x3D6E, 0x3D6F, 0x3D70 },
            { 0xC57E0, 0xC57E1, 0xC57E2, 0xC57E3, 0xC57E5, 0xC57E8, 0xC57E9, 0xC57EA, 0xC57EB, 0xC57ED });
        static const auto ours = Forms({ kSpouseTopic, kWeddingTopic }, { 0xC57EE });
        const auto topic = a_info->parentTopic->GetFormID();
        if (houseLines.contains(topic)) TestAll(a_info, g_never, 1.0f, true);
        if (ours.contains(topic)) TestAll(a_info, g_spouseFree, 1.0f, true);
    }

    void PatchOrphans(RE::TESTopicInfo* a_info)
    {
        if (a_info->GetFormID() == Form(0x3E09)) TestAll(a_info, g_free, 1.0f);
    }

    void PatchMove(RE::TESTopicInfo* a_info)
    {
        using Function = RE::FUNCTION_DATA::FunctionID;
        static const auto ask  = Form(0x3D01);
        static const auto ours = Form(kMoveTopic);
        static const std::unordered_set<RE::FormID> houseLines = [] {
            std::unordered_set<RE::FormID> out;
            for (const auto id : { 0x8E3, 0x8ED, 0x8EE, 0x8F0, 0x8F1, 0x8F9, 0x91C, 0x91D, 0x91E, 0x91F, 0x920, 0x96D, 0x96E, 0x99A, 0x9A5,
                     0x9A6, 0x9A7, 0x9A8, 0x9A9, 0x3D03, 0x3D04, 0x3D05, 0x3D06, 0x3D07, 0x3D73, 0x3D74, 0x3D75 }) {
                out.insert(Form(id));
            }
            return out;
        }();
        const auto topic = a_info->parentTopic->GetFormID();
        const bool house = houseLines.contains(topic);
        if (topic != ask && topic != ours && !house) return;
        for (auto* item = a_info->objConditions.head; item; item = item->next) {
            const auto function = item->data.functionData.function.get();
            if (item->data.flags.isOR) continue;
            if (topic == ask) {
                if (function == Function::kGetQuestRunning) Test(item, g_free, 1.0f);
            } else if (function == Function::kGetVMQuestVariable) {
                Test(item, house ? g_never : g_free, 1.0f);
            }
        }
    }

    void Patch(RE::TESTopicInfo* a_info)
    {
        using Function = RE::FUNCTION_DATA::FunctionID;
        if (!g_adoptable || !a_info || !a_info->parentTopic) return;
        if (a_info->parentTopic->ownerQuest == g_adoption) {
            PatchMove(a_info);
            return;
        }
        if (a_info->parentTopic->ownerQuest == g_orphanage) {
            PatchOrphanage(a_info);
            return;
        }
        if (a_info->parentTopic->ownerQuest == g_marriage) {
            PatchMarriage(a_info);
            return;
        }
        if (a_info->parentTopic->ownerQuest != g_adoptable) return;
        PatchOrphans(a_info);
        static const std::unordered_set<RE::FormID> houseLines = [] {
            std::unordered_set<RE::FormID> out;
            for (const auto id : { 0x3D1C, 0x3D1D, 0x3D20, 0x3D1E, 0x3D1F, 0x3D42, 0x3D43, 0x3D44, 0x8E2, 0x8D5, 0x8D4, 0x8C1, 0x894,
                     0x88F, 0x878, 0x86F, 0x86E, 0x86D, 0x867, 0x863, 0x862, 0x861, 0x860, 0x85F, 0x85E, 0x85D, 0x85B }) {
                out.insert(Form(id));
            }
            return out;
        }();
        static const std::unordered_map<RE::FormID, int> noHomeLines = [] {
            std::unordered_map<RE::FormID, int> out;
            for (const auto& [id, index] : { std::pair{ 0x3DCC, 2 }, { 0xCD3, 2 }, { 0x3DCD, 0 }, { 0xCD4, 0 }, { 0x3D9E, 1 }, { 0xCAF, 1 },
                     { 0x3D9F, 1 }, { 0xCB0, 1 } }) {
                out[Form(id)] = index;
            }
            return out;
        }();

        const bool ours  = a_info->GetFormID() == Form(kHomeInfo);
        const bool house = houseLines.contains(a_info->parentTopic->GetFormID());
        if (ours || house) {
            for (auto* item = a_info->objConditions.head; item; item = item->next) {
                const auto function = item->data.functionData.function.get();
                if (function == Function::kGetVMQuestVariable && !item->data.flags.isOR) {
                    Test(item, ours ? g_free : g_never, 1.0f);
                } else if (ours && function == Function::kGetQuestRunning) {
                    Test(item, g_free, 1.0f);
                }
            }
        } else if (const auto it = noHomeLines.find(a_info->GetFormID()); it != noHomeLines.end()) {
            auto* item = a_info->objConditions.head;
            for (int i = 0; item && i < it->second; ++i) item = item->next;
            if (item && item->data.functionData.function == Function::kGetVMQuestVariable) Test(item, g_free, 0.0f);
        }
    }

    void Refresh()
    {
        if (!g_free || !g_spouseFree) return;
        g_free->value       = Free().empty() ? 0.0f : 1.0f;
        g_spouseFree->value = SpouseHomes().empty() ? 0.0f : 1.0f;
    }

    void Report()
    {
        if (!g_adoption) return;
        PointSpouse();
        Refresh();
        for (const auto* home : All()) {
            if (!Live(*home)) continue;
            const auto state = Check(*home);
            logger::info("Home: {} ({} of {} beds free): {}", home->location->GetFullName(), state.beds - state.taken, Beds(*home).size(),
                         state.blocked ? state.blocked : "offered");
        }
    }

    RE::FormID SpouseHome() { return g_spouseHome; }

    bool IsSpouseInfo(RE::FormID a_info)
    {
        static const auto move    = Form(0xD9B);
        static const auto wedding = Form(0xDC5);
        return (a_info >= move && a_info < move + 7) || (a_info >= wedding && a_info < wedding + 7);
    }

    void ChooseHome(RE::Actor* a_moving, bool a_spouse)
    {
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        if (!vm) return;
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;
        auto*      args = a_moving ? RE::MakeFunctionArguments(std::move(a_moving)) : RE::MakeFunctionArguments();
        const bool sent = vm->DispatchStaticCall(kScript, a_spouse ? "ChooseSpouseHome" : a_moving ? "ChooseNewHome" : "ChooseHome", args, callback);
        if (!sent) logger::error("HearthfireUnlimitedAdoptions.pex is missing or old.");
        delete args;
    }

    std::vector<RE::FormID> Refs(RE::FormID a_location, RE::FormID a_type)
    {
        std::vector<RE::FormID> out;
        const auto* location = RE::TESForm::LookupByID<RE::BGSLocation>(a_location);
        const auto  type     = Form(a_type);
        if (!location) return out;
        for (const auto& ref : location->specialRefs) {
            if (ref.type && ref.type->GetFormID() == type && std::ranges::find(out, ref.refData.refID) == out.end()) out.push_back(ref.refData.refID);
        }
        Append(out, Scanned(a_location, a_type));
        return out;
    }

    const char* Blocked(RE::FormID a_location)
    {
        const auto* home = Find(a_location);
        return home ? Check(*home).blocked : "not a home for children";
    }

    RE::TESObjectREFR* ArrivalAt(RE::FormID a_location)
    {
        const auto* home = Find(a_location);
        return home ? Arrival(*home) : nullptr;
    }

    RE::TESObjectCELL* CellOf(RE::FormID a_location)
    {
        const auto* home = Find(a_location);
        return home ? home->cell : nullptr;
    }

    RE::FormID FamilyHome()
    {
        RE::BSTSmartPointer<RE::BSScript::Object> script;
        const auto* value = ScriptVariable(g_adoption, "BYOHRelationshipAdoptionScript", "::newHome_var", script);
        const int   home  = value && value->IsInt() ? value->GetSInt() : 0;
        if (const auto vanilla = VanillaHome(home)) return vanilla;
        if (home == kOurHome && g_chosen) return g_chosen;
        const auto location = CreationHome(home);
        return Find(location) ? location : 0;
    }

    bool ReopenAdoptions()
    {
        using Flag = RE::QUEST_STAGE_DATA::Flag;
        constexpr std::uint16_t kClosed = 255;
        constexpr std::uint8_t  kDone   = 1;
        if (!g_adoptable || g_adoptable->GetCurrentStageID() != kClosed) return false;
        for (auto* quest : { g_adoptable, g_orphanage }) {
            if (!quest || quest->GetCurrentStageID() != kClosed) continue;
            std::uint16_t last = 0;
            const auto visit = [&](RE::TESQuestStage& a_stage) {
                const auto flags = a_stage.data.flags.underlying();
                if (!(flags & kDone)) return;
                if (a_stage.data.index == kClosed) {
                    a_stage.data.flags = static_cast<Flag>(flags & ~kDone);
                } else {
                    last = std::max<std::uint16_t>(last, a_stage.data.index);
                }
            };
            if (quest->executedStages) {
                for (auto& stage : *quest->executedStages) visit(stage);
            }
            if (quest->waitingStages) {
                for (auto* stage : *quest->waitingStages) {
                    if (stage) visit(*stage);
                }
            }
            quest->currentStage = last;
            quest->AddChange(RE::TESQuest::ChangeFlags::kQuestStages);
            logger::info("{} is open again, at stage {}.", quest->GetFormEditorID(), last);
        }
        return true;
    }

    bool RegisterPapyrus(RE::BSScript::IVirtualMachine* a_vm)
    {
        a_vm->RegisterFunction("GetHomeEntries", kScript, GetHomeEntries);
        a_vm->RegisterFunction("GetNewHomeEntries", kScript, GetNewHomeEntries);
        a_vm->RegisterFunction("SetOrphanHome", kScript, SetOrphanHome);
        a_vm->RegisterFunction("GetOrphanHome", kScript, GetOrphanHome);
        a_vm->RegisterFunction("GetSpouseHomeEntries", kScript, GetSpouseHomeEntries);
        a_vm->RegisterFunction("CanSpouseLiveIn", kScript, CanSpouseLiveIn);
        a_vm->RegisterFunction("SetSpouseHome", kScript, SetSpouseHome);
        a_vm->RegisterFunction("IsHomeFree", kScript, IsHomeFree);
        a_vm->RegisterFunction("GetVanillaHome", kScript, GetVanillaHome);
        a_vm->RegisterFunction("GetChosenHome", kScript, GetChosenHome);
        a_vm->RegisterFunction("GetHomeMarker", kScript, GetHomeMarker);
        a_vm->RegisterFunction("GetHomeLocation", kScript, GetHomeLocation);
        a_vm->RegisterFunction("GetHomeChest", kScript, GetHomeChest);
        a_vm->RegisterFunction("GetHomeSurroundings", kScript, GetHomeSurroundings);
        a_vm->RegisterFunction("GetHomeNumber", kScript, GetHomeNumber);
        a_vm->RegisterFunction("SetChosenHome", kScript, SetChosenHome);
        a_vm->RegisterFunction("EndConversation", kScript, EndConversation);
        Children::RegisterPapyrus(a_vm);
        Strings::RegisterPapyrus(a_vm);
        return true;
    }

    std::string ScanCell()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* cell   = player ? player->GetParentCell() : nullptr;
        if (!g_adoption || !cell) return "Load a game first.";
        if (!cell->IsInteriorCell()) return "Scan from inside the home.";
        auto* location = cell->GetLocation();
        if (!location) return std::format("{} has no location, so it can't be added.", cell->GetFullName());
        if (auto* owner = cell->GetOwner(); owner && !PlayerOwner(owner)) {
            return std::format("{} belongs to {}.", location->GetFullName(), owner->GetName());
        }

        Scan scan{ cell->GetFormID() };
        const auto add = [&](RE::FormID a_type, RE::FormID a_ref) {
            auto& list = scan.refs[a_type];
            if (std::ranges::find(list, a_ref) == list.end()) list.push_back(a_ref);
        };
        cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
            if (!a_ref || a_ref->IsDeleted()) return RE::BSContainer::ForEachResult::kContinue;
            if (auto* extra = a_ref->extraList.GetByType<RE::ExtraLocationRefType>(); extra && extra->locRefType) {
                for (const auto type : kScanTypes) {
                    if (extra->locRefType->GetFormID() == Form(type)) add(type, a_ref->GetFormID());
                }
            }
            auto* base      = a_ref->GetBaseObject();
            auto* furniture = base ? base->As<RE::TESFurniture>() : nullptr;
            if (furniture && furniture->furnFlags.all(RE::TESFurniture::ActiveMarker::kCanSleep) &&
                (furniture->GetFormFlags() & RE::TESFurniture::RecordFlags::kChildCanUse)) {
                add(kBed, a_ref->GetFormID());
            }
            return RE::BSContainer::ForEachResult::kContinue;
        });
        if (scan.refs[kBed].empty()) return std::format("No child beds in {}.", location->GetFullName());

        const auto id = location->GetFormID();
        {
            std::shared_lock lock(g_homesLock);
            if (const auto old = g_scanned.find(id); old != g_scanned.end()) {
                for (const auto& [type, refs] : old->second.refs) Append(scan.refs[type], refs);
            }
        }
        const auto* known   = Find(id);
        const auto  lasting = [](RE::FormID a_ref) {
            const auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_ref);
            return ref && !ref->IsDeleted() && (ref->GetFormFlags() & RE::TESForm::RecordFlags::kPersistent);
        };
        bool marker = known && std::ranges::any_of(known->arrival, lasting);
        for (const auto type : kArrivalTypes) {
            if (const auto it = scan.refs.find(type); it != scan.refs.end()) marker = marker || std::ranges::any_of(it->second, lasting);
        }
        if (!marker) {
            auto* xmarker = RE::TESForm::LookupByID<RE::TESBoundObject>(0x3B);
            auto  placed  = xmarker ? player->PlaceObjectAtMe(xmarker, true) : nullptr;
            if (!placed) return std::format("Couldn't place a marker to send children to in {}.", location->GetFullName());
            add(kHomeMarker, placed->GetFormID());
        }

        const auto beds = scan.refs[kBed].size();
        {
            std::unique_lock lock(g_homesLock);
            g_scanned[id] = std::move(scan);
            if (std::ranges::none_of(g_homes, [&](const Home& h) { return h.location == location; })) {
                Home home{ location, cell };
                home.scanOnly = true;
                g_homes.push_back(std::move(home));
            }
        }
        Refresh();
        logger::info("Added {} ({:08X}, cell {:08X}) with {} child beds{}.", location->GetFullName(), id, cell->GetFormID(), beds,
                     marker ? "" : " and a new home marker");
        return std::format("Added {} ({} child {}).", location->GetFullName(), beds, beds == 1 ? "bed" : "beds");
    }

    std::vector<Row> Rows()
    {
        std::vector<Row> out;
        if (!g_adoption) return out;
        for (const auto* home : All()) {
            if (!Live(*home)) continue;
            const auto id     = home->location->GetFormID();
            const auto state  = Check(*home, true);
            const bool usable = !state.blocked || std::string_view(state.blocked) == "no free child bed";
            if (!usable && state.taken == 0) continue;
            out.push_back({ id, home->location->GetFullName(), state.beds, state.taken, IsHidden(id) });
        }
        std::ranges::sort(out, [](const Row& a, const Row& b) { return _stricmp(a.name.c_str(), b.name.c_str()) < 0; });
        return out;
    }

    bool Hide(RE::FormID a_location, bool a_hide)
    {
        if (a_hide && Children::CountAt(a_location) > 0) return false;
        {
            std::unique_lock lock(g_homesLock);
            if (a_hide) g_hidden.insert(a_location);
            else g_hidden.erase(a_location);
        }
        Refresh();
        const auto* location = RE::TESForm::LookupByID<RE::BGSLocation>(a_location);
        logger::info("{} {}.", location ? location->GetFullName() : "A home", a_hide ? "hidden" : "shown again");
        return true;
    }

    void Save(SKSE::SerializationInterface* a_out)
    {
        {
            std::shared_lock lock(g_homesLock);
            bool ok = a_out->OpenRecord(kScanSerial, 1) && a_out->WriteRecordData(static_cast<std::uint32_t>(g_scanned.size()));
            for (const auto& [location, scan] : g_scanned) {
                ok = ok && a_out->WriteRecordData(location) && a_out->WriteRecordData(scan.cell) &&
                     a_out->WriteRecordData(static_cast<std::uint32_t>(scan.refs.size()));
                for (const auto& [type, refs] : scan.refs) {
                    ok = ok && a_out->WriteRecordData(type) && a_out->WriteRecordData(static_cast<std::uint32_t>(refs.size()));
                    for (const auto ref : refs) ok = ok && a_out->WriteRecordData(ref);
                }
            }
            ok = ok && a_out->OpenRecord(kHiddenSerial, 1) && a_out->WriteRecordData(static_cast<std::uint32_t>(g_hidden.size()));
            for (const auto location : g_hidden) ok = ok && a_out->WriteRecordData(location);
            if (!ok) logger::error("Couldn't save the added and hidden homes.");
        }
        if (!a_out->WriteRecord(kSerial, 1, g_chosen)) logger::error("Couldn't save the chosen home.");
        if (!a_out->WriteRecord(kSpouseSerial, 1, g_spouseHome)) logger::error("Couldn't save the spouse's home.");
        if (!a_out->WriteRecord(kOrphanSerial, 1, g_orphanHome)) logger::error("Couldn't save the orphanage's home.");
    }

    static void LoadScanned(SKSE::SerializationInterface* a_in)
    {
        std::uint32_t count = 0;
        if (!a_in->ReadRecordData(count)) return;
        for (std::uint32_t i = 0; i < count; ++i) {
            RE::FormID    location = 0;
            Scan          scan{};
            std::uint32_t types = 0;
            if (!a_in->ReadRecordData(location) || !a_in->ReadRecordData(scan.cell) || !a_in->ReadRecordData(types)) return;
            for (std::uint32_t t = 0; t < types; ++t) {
                RE::FormID    type = 0;
                std::uint32_t refs = 0;
                if (!a_in->ReadRecordData(type) || !a_in->ReadRecordData(refs)) return;
                for (std::uint32_t r = 0; r < refs; ++r) {
                    RE::FormID ref = 0;
                    if (!a_in->ReadRecordData(ref)) return;
                    if (a_in->ResolveFormID(ref, ref)) scan.refs[type].push_back(ref);
                }
            }
            const bool found = a_in->ResolveFormID(location, location) && a_in->ResolveFormID(scan.cell, scan.cell);
            auto*      home  = found ? RE::TESForm::LookupByID<RE::BGSLocation>(location) : nullptr;
            auto*      cell  = found ? RE::TESForm::LookupByID<RE::TESObjectCELL>(scan.cell) : nullptr;
            if (!home || !cell || scan.refs[kBed].empty()) continue;
            std::unique_lock lock(g_homesLock);
            g_scanned[location] = std::move(scan);
            if (std::ranges::none_of(g_homes, [&](const Home& h) { return h.location == home; })) {
                Home added{ home, cell };
                added.scanOnly = true;
                g_homes.push_back(std::move(added));
            }
        }
    }

    void Load(SKSE::SerializationInterface* a_in)
    {
        std::uint32_t type, version, length;
        while (a_in->GetNextRecordInfo(type, version, length)) {
            RE::FormID id = 0;
            if (type == Children::kSerial) {
                Children::Load(a_in, version);
                continue;
            }
            if (type == kScanSerial && version == 1) {
                LoadScanned(a_in);
                continue;
            }
            if (type == kHiddenSerial && version == 1) {
                std::uint32_t count = 0;
                if (!a_in->ReadRecordData(count)) continue;
                std::unique_lock lock(g_homesLock);
                for (std::uint32_t i = 0; i < count; ++i) {
                    RE::FormID location = 0;
                    if (!a_in->ReadRecordData(location)) break;
                    if (a_in->ResolveFormID(location, location)) g_hidden.insert(location);
                }
                continue;
            }
            if ((type != kSerial && type != kSpouseSerial && type != kOrphanSerial) || version != 1 || a_in->ReadRecordData(id) != sizeof(id)) continue;
            auto& home = type == kSerial ? g_chosen : type == kSpouseSerial ? g_spouseHome : g_orphanHome;
            if (!id || !a_in->ResolveFormID(id, home)) home = 0;
        }
    }

    void Revert()
    {
        g_chosen     = 0;
        g_spouseHome = 0;
        g_orphanHome = 0;
        {
            std::unique_lock lock(g_homesLock);
            g_scanned.clear();
            g_hidden.clear();
        }
        std::scoped_lock lock(g_lock);
        g_offered.clear();
    }
}
