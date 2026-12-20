#include "Children.h"

#include "Homes.h"

#include <array>
#include <atomic>
#include <chrono>
#include <mutex>
#include <random>
#include <ranges>
#include <thread>
#include <unordered_map>

namespace HUA::Children
{
    namespace
    {
        constexpr auto kHearthfire = "HearthFires.esm"sv;
        constexpr auto kScript     = "HearthfireUnlimitedAdoptions"sv;
        constexpr int  kFirstSlot  = 0;
        constexpr int  kTalkSlot   = 14;

        enum Place { kHomeMarker, kRoom, kBed, kTable, kDummy, kDoll, kChores, kOutside, kPlaces };

        struct PlaceInfo
        {
            RE::FormID refType;
            RE::FormID keyword;
        };
        constexpr std::array<PlaceInfo, kPlaces> kPlaceInfo{ {
            { 0x4259, 0x30DE }, { 0x425A, 0x817 }, { 0x425E, 0x816 }, { 0x3F7F, 0x59D3 },
            { 0x425C, 0x180BA }, { 0xD82E, 0x3B98 }, { 0x3F30, 0x59DC }, { 0x425B, 0x8AA9 } } };

        constexpr int PlaceOf(std::uint32_t a_alias)
        {
            switch (a_alias) {
            case 15: case 30: case 31: case 32: return kHomeMarker;
            case 16: return kRoom;
            case 7: case 9: return kBed;
            case 19: return kTable;
            case 11: return kDummy;
            case 26: return kDoll;
            case 21: case 24: return kChores;
            case 14: return kOutside;
            default: return -1;
            }
        }

        struct Routine { RE::FormID id; int links; bool given; };
        constexpr Routine kRoutine[]{
            { 0x14125, 2, true }, { 0x14126, 0, true }, { 0x7F3F, 0, true }, { 0x7B72, 0, true }, { 0x2F64, 0, true }, { 0x4296, 0, true },
            { 0x3F38, 1, true }, { 0x3F37, 1, false }, { 0x3F36, 1, true }, { 0x9EEA, 1, false }, { 0x3F39, 4, true }, { 0x3F3A, 1, true },
            { 0x19133, 1, true }, { 0x19136, 1, true }, { 0xD82C, 1, true }, { 0xD82B, 2, true }, { 0xDDB7, 4, true },
            { 0x4005, 1, true }, { 0x42A4, 1, false }, { 0x42B3, 1, true }, { 0x4004, 1, true }, { 0x42B1, 1, true },
            { 0x676A, 2, true }, { 0x6770, 2, false }, { 0x6771, 2, true }, { 0x6772, 2, false }, { 0x4002, 4, true }, { 0x4003, 1, true }, { 0x42B2, 1, true },
        };

        struct Child
        {
            RE::FormID id;
            RE::FormID home;
            RE::FormID bed;
            float      orderEnds;
            std::uint32_t isNew;
            float         seen;
        };
        using Clock = std::chrono::steady_clock;

        std::unordered_map<RE::FormID, Clock::time_point> g_sent;
        std::recursive_mutex                 g_lock;
        std::vector<Child>                   g_children;
        RE::FormID                           g_firstHome = 0;
        std::vector<RE::TESPackage*>         g_given;
        std::array<RE::BGSKeyword*, kPlaces> g_keywords{};
        RE::TESQuest*                        g_adoption = nullptr;
        RE::TESFaction*                      g_owned = nullptr;
        std::vector<RE::TESFaction*>         g_factions;
        RE::TESFaction*                      g_adoptable = nullptr;
        std::atomic_bool                     g_playing = false;
        std::atomic_bool                     g_queued = false;
        RE::BGSLocation*                     g_playerAt = nullptr;
        RE::FormID                           g_visiting = 0;
        bool                                 g_chestShown = false;
        int                                  g_counted = 0;

        template <class T>
        T* Form(RE::FormID a_id, std::string_view a_file = kHearthfire)
        {
            return RE::TESDataHandler::GetSingleton()->LookupForm<T>(a_id, a_file);
        }

        template <class... Args>
        void Script(const char* a_function, Args... a_args)
        {
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            if (!vm) return;
            auto* args = RE::MakeFunctionArguments(std::move(a_args)...);
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;
            if (!vm->DispatchStaticCall(kScript, a_function, args, callback)) logger::error("{} couldn't be called.", a_function);
            delete args;
        }

        Child* Find(RE::FormID a_id)
        {
            const auto it = std::ranges::find(g_children, a_id, &Child::id);
            return it != g_children.end() ? &*it : nullptr;
        }

        RE::Actor* Slot(int a_slot)
        {
            auto ref = g_adoption ? g_adoption->GetAliasedRef(a_slot).get() : nullptr;
            return ref ? ref->As<RE::Actor>() : nullptr;
        }

        const char* Name(RE::FormID a_form)
        {
            const auto* form = RE::TESForm::LookupByID(a_form);
            return form ? form->GetName() : "nowhere";
        }

        void IsAdopted(RE::TESConditionItem* a_item)
        {
            a_item->data.functionData.function  = RE::FUNCTION_DATA::FunctionID::kGetInFaction;
            a_item->data.functionData.params[0] = g_owned;
            a_item->data.functionData.params[1] = nullptr;
            a_item->data.object                 = RE::CONDITIONITEMOBJECT::kSelf;
            a_item->data.comparisonValue.f      = 1.0f;
            a_item->data.flags.isOR             = false;
            a_item->data.flags.usesAliases      = false;
            a_item->data.flags.global           = false;
            a_item->data.flags.opCode           = RE::CONDITION_ITEM_DATA::OpCode::kEqualTo;
        }

        template <class F>
        void Aliases(RE::TESCustomPackageData* a_data, F a_visit)
        {
            for (std::uint16_t i = 0; i < a_data->data.dataSize; ++i) {
                auto* entry = a_data->data.data[i];
                if (!entry) continue;
                const std::string_view type = entry->GetTypeName().c_str();
                if (type == "Location") {
                    auto* location = static_cast<RE::BGSPackageDataLocation*>(entry)->pointer;
                    if (location && location->locType == RE::PackageLocation::Type::kAlias_Reference) {
                        a_visit(*reinterpret_cast<std::uint32_t*>(&location->data), [location](RE::BGSKeyword* a_link) {
                            location->data.object = a_link;
                            location->locType     = RE::PackageLocation::Type::kNearLinkedReference;
                        });
                    }
                } else if (type == "SingleRef" || type == "TargetSelector" || type == "Ref") {
                    auto* target = *reinterpret_cast<RE::PackageTarget**>(reinterpret_cast<std::uintptr_t>(entry) + 0x10);
                    constexpr std::int8_t kLinkedRef = 3, kAlias = 4;
                    if (target && target->targType == kAlias) {
                        a_visit(target->target.aliasID, [target](RE::BGSKeyword* a_link) {
                            target->target.object = a_link;
                            target->targType      = kLinkedRef;
                        });
                    }
                }
            }
        }

        constexpr RE::FormID kGreeting = 0x14125;
        void GreetAnywhere(RE::TESCustomPackageData* a_data)
        {
            for (std::uint16_t i = 0; i < a_data->data.dataSize; ++i) {
                auto* entry = a_data->data.data[i];
                if (!entry || std::string_view(entry->GetTypeName().c_str()) != "Location") continue;
                auto* location = static_cast<RE::BGSPackageDataLocation*>(entry)->pointer;
                if (!location || location->locType != RE::PackageLocation::Type::kNearLinkedReference) continue;
                location->locType     = RE::PackageLocation::Type::kNearPackageStartLocation;
                location->data.object = nullptr;
                location->rad         = 2048;
            }
        }

        bool Share(const Routine& a_routine, RE::TESPackage* a_package)
        {
            auto* data = skyrim_cast<RE::TESCustomPackageData*>(a_package->data);
            if (!data) {
                logger::error("Routine {:06X} isn't a custom package.", a_routine.id);
                return false;
            }
            int  found = 0;
            bool known = true;
            Aliases(data, [&](std::uint32_t a_alias, auto) {
                ++found;
                known = known && PlaceOf(a_alias) >= 0;
            });
            if (found != a_routine.links || !known) {
                logger::error("Routine {:06X}: {} targets, expected {}. Left alone.", a_routine.id, found, a_routine.links);
                return false;
            }
            Aliases(data, [&](std::uint32_t a_alias, auto a_link) { a_link(g_keywords[PlaceOf(a_alias)]); });
            if (a_routine.id == kGreeting) GreetAnywhere(data);
            for (auto* item = a_package->packConditions.head; item; item = item->next) {
                if (item->data.object == RE::CONDITIONITEMOBJECT::kQuestAlias || item->data.flags.usesAliases) IsAdopted(item);
            }
            auto* adopted = new RE::TESConditionItem();
            IsAdopted(adopted);
            adopted->next                  = a_package->packConditions.head;
            a_package->packConditions.head = adopted;
            if (a_routine.links > 0) a_package->ownerQuest = nullptr;
            return true;
        }

        bool GiveRoutine(RE::Actor* a_child)
        {
            auto* base = a_child->GetActorBase();
            if (!base || g_given.empty()) return false;
            auto& list = base->aiPackages.packages;
            for (auto* package : list) {
                if (package == g_given.front()) return false;
            }
            for (auto* package : g_given | std::views::reverse) list.push_front(package);
            return true;
        }

        bool IsGone(RE::FormID a_child)
        {
            const auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_child);
            if (!actor) return a_child >= 0xFF000000;
            return actor->IsDeleted() || actor->IsDead();
        }

        RE::FormID PickBed(const Child& a_child)
        {
            const auto beds  = Homes::Refs(a_child.home, kPlaceInfo[kBed].refType);
            const auto taken = [&](RE::FormID a_bed) {
                return std::ranges::any_of(g_children, [&](const Child& c) { return c.id != a_child.id && c.home == a_child.home && c.bed == a_bed; });
            };
            const auto usable = [&](RE::FormID a_bed) { return Homes::Enabled(a_bed) && !taken(a_bed); };
            if (a_child.bed && std::ranges::find(beds, a_child.bed) != beds.end() && usable(a_child.bed)) return a_child.bed;
            const auto it = std::ranges::find_if(beds, usable);
            return it != beds.end() ? *it : 0;
        }

        bool Link(Child& a_child, RE::Actor* a_actor)
        {
            auto* arrival = Homes::ArrivalAt(a_child.home);
            if (!arrival) return false;
            const auto* location = RE::TESForm::LookupByID<RE::BGSLocation>(a_child.home);
            std::size_t order    = 0;
            for (const auto& child : g_children) {
                if (child.id == a_child.id) break;
                if (child.home == a_child.home) ++order;
            }
            a_child.bed  = PickBed(a_child);
            bool changed = false;
            for (int place = 0; place < kPlaces; ++place) {
                const auto where = place == kOutside && location && location->parentLoc ? location->parentLoc->GetFormID() : a_child.home;
                const auto ids   = place == kBed ? std::vector<RE::FormID>{ a_child.bed } : Homes::Refs(where, kPlaceInfo[place].refType);
                std::vector<RE::TESObjectREFR*> there;
                for (const auto id : ids) {
                    auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(id);
                    if (ref && !ref->IsDeleted() && Homes::Enabled(id)) there.push_back(ref);
                }
                const bool         optional = place == kDummy || place == kDoll;
                RE::TESObjectREFR* target   = !there.empty() ? there[order % there.size()] : optional ? nullptr : arrival;
                if (a_actor->GetLinkedRef(g_keywords[place]) == target) continue;
                a_actor->extraList.SetLinkedRef(target, g_keywords[place]);
                changed = true;
            }
            return changed;
        }

        bool AtHome(const Child& a_child, RE::Actor* a_actor)
        {
            if (a_actor->GetParentCell() && a_actor->GetParentCell() == Homes::CellOf(a_child.home)) return true;
            const auto* at = a_actor->GetCurrentLocation();
            return at && at->GetFormID() == a_child.home;
        }

        bool NearHome(const Child& a_child, RE::Actor* a_actor)
        {
            const auto* home = RE::TESForm::LookupByID<RE::BGSLocation>(a_child.home);
            for (const auto* at = a_actor->GetCurrentLocation(); home && home->parentLoc && at; at = at->parentLoc) {
                if (at == home->parentLoc) return true;
            }
            return AtHome(a_child, a_actor);
        }

        void SendHome(const Child& a_child, RE::Actor* a_actor)
        {
            if (a_actor->Is3DLoaded() || NearHome(a_child, a_actor)) return;
            const auto* cell = a_actor->GetParentCell();
            const auto* from = a_actor->GetCurrentLocation();
            if (!cell && !from) return;
            auto& sent = g_sent[a_child.id];
            if (Clock::now() - sent < 30s) return;
            auto* arrival = Homes::ArrivalAt(a_child.home);
            if (!arrival) return;
            sent = Clock::now();
            logger::info("{} is now at {} (was in {}, cell {:08X}).", a_actor->GetDisplayFullName(), Name(a_child.home),
                         from ? from->GetFullName() : "no location", cell ? cell->GetFormID() : 0);
            a_actor->MoveTo(arrival);
            a_actor->EvaluatePackage(false, true);
        }

        void Join(RE::Actor* a_actor)
        {
            for (auto* faction : g_factions) {
                if (faction && !a_actor->IsInFaction(faction)) a_actor->AddToFaction(faction, 0);
            }
        }

        void Announce(const char* a_event, RE::Actor* a_child, RE::FormID a_home)
        {
            auto* source = SKSE::GetModCallbackEventSource();
            if (!source) return;
            const SKSE::ModCallbackEvent event{ a_event, Name(a_home), 0.0f, a_child };
            source->SendEvent(&event);
            logger::info("Sent {} for {}.", a_event, a_child->GetDisplayFullName());
        }

        void Add(RE::Actor* a_actor, RE::FormID a_home, bool a_new)
        {
            const std::scoped_lock lock(g_lock);
            if (Find(a_actor->GetFormID())) return;
            const float now = RE::Calendar::GetSingleton()->GetCurrentGameTime();
            g_children.push_back({ a_actor->GetFormID(), a_home, 0, 0.0f, a_new, now });
            Link(g_children.back(), a_actor);
            GiveRoutine(a_actor);
            logger::info("{} lives at {}, bed {:08X}.", a_actor->GetDisplayFullName(), Name(a_home), g_children.back().bed);
        }

        void AddChild(RE::StaticFunctionTag*, RE::Actor* a_child, RE::BGSLocation* a_home)
        {
            if (!a_child || !a_home) return;
            Add(a_child, a_home->GetFormID(), true);
            SKSE::GetTaskInterface()->AddTask([id = a_child->GetFormID(), home = a_home->GetFormID()] {
                auto* child = RE::TESForm::LookupByID<RE::Actor>(id);
                if (!child) return;
                Join(child);
                if (g_adoptable) child->AddToFaction(g_adoptable, 25);
                child->EvaluatePackage(false, true);
                Announce("HUA_ChildAdopted", child, home);
                Script("SendVanillaEvent", static_cast<RE::Actor*>(child));
            });
        }

        bool MoveChild(RE::StaticFunctionTag*, RE::Actor* a_child, RE::BGSLocation* a_home)
        {
            const std::scoped_lock lock(g_lock);
            auto* child = a_child && a_home ? Find(a_child->GetFormID()) : nullptr;
            if (!child || child->home == a_home->GetFormID() || Homes::Blocked(a_home->GetFormID())) return false;
            child->home = a_home->GetFormID();
            child->bed  = 0;
            g_sent.erase(child->id);
            Link(*child, a_child);
            logger::info("{} moves to {}, bed {:08X}.", a_child->GetDisplayFullName(), Name(child->home), child->bed);
            SKSE::GetTaskInterface()->AddTask([id = child->id, home = child->home] {
                auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
                if (!actor) return;
                actor->EvaluatePackage(false, true);
                Announce("HUA_ChildMoved", actor, home);
            });
            return true;
        }

        RE::BGSLocation* GetChildHome(RE::StaticFunctionTag*, RE::Actor* a_child)
        {
            return a_child ? RE::TESForm::LookupByID<RE::BGSLocation>(HomeOf(a_child->GetFormID())) : nullptr;
        }

        RE::TESObjectREFR* GetChildBed(RE::StaticFunctionTag*, RE::Actor* a_child)
        {
            const std::scoped_lock lock(g_lock);
            const auto* child = a_child ? Find(a_child->GetFormID()) : nullptr;
            return child ? RE::TESForm::LookupByID<RE::TESObjectREFR>(child->bed) : nullptr;
        }

        void RejoinFamily(RE::StaticFunctionTag*)
        {
            SKSE::GetTaskInterface()->AddTask([] {
                const std::scoped_lock lock(g_lock);
                for (const auto& child : g_children) {
                    if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(child.id)) Join(actor);
                }
            });
        }

        std::vector<RE::Actor*> GetChildren(RE::StaticFunctionTag*)
        {
            const std::scoped_lock  lock(g_lock);
            std::vector<RE::Actor*> out;
            for (const auto& child : g_children) {
                if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(child.id)) out.push_back(actor);
            }
            return out;
        }

        void EndOrder(Child& a_child, RE::Actor* a_actor, float a_now)
        {
            if (Slot(kFirstSlot) == a_actor) return;
            auto*       values = a_actor->AsActorValueOwner();
            const float order  = values->GetActorValue(RE::ActorValue::kVariable06);
            if (order <= 0.0f || order == 10.0f) {
                a_child.orderEnds = 0.0f;
            } else if (a_child.orderEnds == 0.0f) {
                a_child.orderEnds = a_now + (order < 2.0f ? 1.0f : 3.0f) / 24.0f;
            } else if (a_now >= a_child.orderEnds) {
                a_child.orderEnds = 0.0f;
                values->SetActorValue(RE::ActorValue::kVariable06, 0.0f);
                a_actor->EvaluatePackage(false, true);
            }
        }

        void JoinFamily()
        {
            for (const auto& child : g_children) {
                if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(child.id)) Join(actor);
            }
        }

        void ComeHome(RE::FormID a_home, float a_now)
        {
            bool away = false, greeting = false;
            for (auto& child : g_children) {
                if (child.home != a_home) continue;
                away     = away || a_now - child.seen > 1.0f;
                greeting = greeting || child.isNew != 0;
            }
            if (!away || greeting) return;

            auto*                   first = Slot(kFirstSlot);
            bool                    family = false;
            std::vector<RE::Actor*> there;
            for (auto& child : g_children) {
                auto* actor = RE::TESForm::LookupByID<RE::Actor>(child.id);
                if (!actor) continue;
                auto* values = actor->AsActorValueOwner();
                if (values->GetActorValue(RE::ActorValue::kVariable07) != 0.0f) {
                    values->SetActorValue(RE::ActorValue::kVariable07, 0.0f);
                    actor->EvaluatePackage(false, true);
                }
                if (child.home != a_home || actor->IsDisabled() || !NearHome(child, actor)) continue;
                if (values->GetActorValue(RE::ActorValue::kVariable06) == 10.0f) continue;
                if (actor == first) family = a_home == g_firstHome;
                there.push_back(actor);
            }
            if (there.empty()) return;

            static std::mt19937 random{ std::random_device{}() };
            std::ranges::shuffle(there, random);
            auto*      home  = RE::TESForm::LookupByID<RE::BGSLocation>(a_home);
            RE::Actor* child   = there.front();
            RE::Actor* sibling = there.size() > 1 ? there[1] : nullptr;
            if (family) {
                const auto sibling = std::ranges::find_if(there, [&](const auto* a_actor) { return a_actor != first; });
                child              = sibling != there.end() ? *sibling : nullptr;
            }
            const bool chest = family && !g_chestShown && !Homes::Refs(a_home, 0x425D).empty();
            g_chestShown     = g_chestShown || chest;
            logger::info("Back at {}: {} ({} there).", home->GetName(), chest ? "the chest" : family ? "a family event" : child->GetDisplayFullName(), there.size());
            Script("ComeHome", static_cast<RE::BGSLocation*>(home), static_cast<RE::Actor*>(child), static_cast<RE::Actor*>(sibling), static_cast<bool>(family), static_cast<bool>(chest));
        }

        void PlayerAt(RE::BGSLocation* a_location, float a_now)
        {
            if (a_location != g_playerAt) {
                g_playerAt = a_location;
                RE::FormID at = 0;
                for (const auto& child : g_children) {
                    const auto* home = a_location ? RE::TESForm::LookupByID<RE::BGSLocation>(child.home) : nullptr;
                    if (home == a_location && home) {
                        at = child.home;
                        break;
                    }
                    if (home && a_location == home->parentLoc && (!at || child.home == g_visiting)) at = child.home;
                }
                if (at != g_visiting) {
                    g_visiting = at;
                    if (auto* home = RE::TESForm::LookupByID<RE::BGSLocation>(at)) {
                        Script("PlayerAtHome", static_cast<RE::BGSLocation*>(home), static_cast<RE::BGSLocation*>(home->parentLoc));
                        ComeHome(at, a_now);
                    }
                }
            }
            for (auto& child : g_children) {
                if (child.home == g_visiting) child.seen = a_now;
            }
        }
    }

    int CountAt(RE::FormID a_home)
    {
        const std::scoped_lock lock(g_lock);
        return static_cast<int>(std::ranges::count(g_children, a_home, &Child::home));
    }

    std::uint32_t List(RE::FormID* a_out, std::uint32_t a_max)
    {
        const std::scoped_lock lock(g_lock);
        for (std::uint32_t i = 0; a_out && i < a_max && i < g_children.size(); ++i) a_out[i] = g_children[i].id;
        return static_cast<std::uint32_t>(g_children.size());
    }

    RE::FormID HomeOf(RE::FormID a_child)
    {
        const std::scoped_lock lock(g_lock);
        const auto* child = Find(a_child);
        return child ? child->home : 0;
    }

    void OnData()
    {
        g_adoption  = Form<RE::TESQuest>(0x42B4);
        g_owned     = Form<RE::TESFaction>(0x183A8);
        g_adoptable = Form<RE::TESFaction>(0x4290);
        g_factions  = { g_owned, Form<RE::TESFaction>(0x42B0), Form<RE::TESFaction>(0xDB1, "Skyrim.esm"sv) };
        for (int i = 0; i < kPlaces; ++i) g_keywords[i] = Form<RE::BGSKeyword>(kPlaceInfo[i].keyword);
        if (!g_adoption || !g_owned || std::ranges::find(g_keywords, nullptr) != g_keywords.end()) {
            logger::error("Hearthfire's routine records weren't found.");
            g_adoption = nullptr;
            return;
        }
        int shared = 0;
        for (const auto& routine : kRoutine) {
            auto* package = Form<RE::TESPackage>(routine.id);
            if (!package) {
                logger::error("Routine {:06X} is missing.", routine.id);
                continue;
            }
            if (!Share(routine, package)) continue;
            ++shared;
            if (routine.given) g_given.push_back(package);
        }
        logger::info("{} of {} routines shared.", shared, std::size(kRoutine));

        std::thread([] {
            for (;;) {
                std::this_thread::sleep_for(2s);
                if (!g_playing || g_queued.exchange(true)) continue;
                SKSE::GetTaskInterface()->AddTask([] {
                    g_queued = false;
                    if (g_playing) Tick();
                });
            }
        }).detach();
    }

    void OnSaveLoaded()
    {
        {
            const std::scoped_lock lock(g_lock);
            g_playerAt = nullptr;
            g_visiting = 0;
            for (auto& child : g_children) {
                if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(child.id)) {
                    GiveRoutine(actor);
                    Link(child, actor);
                    actor->EvaluatePackage(false, true);
                }
            }
        }
        g_playing = true;
        if (Homes::ReopenAdoptions()) Script("ReopenAdoptions");
        Tick();
    }

    void OnActivate(RE::TESObjectREFR* a_ref)
    {
        const std::scoped_lock lock(g_lock);
        auto* child = a_ref ? a_ref->As<RE::Actor>() : nullptr;
        if (!child || !Find(child->GetFormID())) return;
        auto*       first = Slot(kFirstSlot);
        const float event = first ? first->AsActorValueOwner()->GetActorValue(RE::ActorValue::kVariable07) : 0.0f;
        const bool  scene = event == 6.0f || event == 7.0f;
        if (first != child && Slot(kTalkSlot) != child && !scene) g_adoption->ForceRefIntoAlias(kTalkSlot, child);
        JoinFamily();
    }

    void Tick()
    {
        const std::scoped_lock lock(g_lock);
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!g_adoption || !player || !player->Is3DLoaded()) return;

        for (const int slot : { kFirstSlot, kTalkSlot }) {
            auto* child = Slot(slot);
            if (!child || IsGone(child->GetFormID()) || Find(child->GetFormID())) continue;
            const auto home = Homes::FamilyHome();
            if (!home) continue;
            if (slot == kFirstSlot) g_firstHome = home;
            g_chestShown = true;
            Add(child, home, false);
        }

        std::erase_if(g_children, [](const Child& a_child) {
            if (!IsGone(a_child.id)) return false;
            logger::info("Child {:08X} is gone; a bed at {} is free again.", a_child.id, Name(a_child.home));
            return true;
        });

        if (auto* old = Slot(kFirstSlot); g_adoption->IsRunning() && !g_children.empty() && (!old || IsGone(old->GetFormID()))) {
            if (auto* next = RE::TESForm::LookupByID<RE::Actor>(g_children.front().id)) {
                g_adoption->ForceRefIntoAlias(kFirstSlot, next);
                g_firstHome = 0;
                logger::info("{} now counts as the first child.", next->GetDisplayFullName());
            }
        }

        const bool  talking = RE::UI::GetSingleton()->IsMenuOpen(RE::DialogueMenu::MENU_NAME);
        const float now     = RE::Calendar::GetSingleton()->GetCurrentGameTime();
        for (auto& child : g_children) {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(child.id);
            if (!actor || actor->IsDisabled()) continue;
            Join(actor);
            const bool given = GiveRoutine(actor);
            if (Link(child, actor) || given) actor->EvaluatePackage(false, true);
            EndOrder(child, actor, now);
            SendHome(child, actor);
            if (child.isNew == 1 && AtHome(child, actor)) child.isNew = 2;
            if (child.isNew == 2 && actor->Is3DLoaded() && NearHome(child, actor) && !talking &&
                actor->GetPosition().GetDistance(player->GetPosition()) < 1500.0f) {
                child.isNew = 0;
                logger::info("{} greets the player.", actor->GetDisplayFullName());
                actor->AsActorValueOwner()->SetActorValue(RE::ActorValue::kVariable07, 1.0f);
                actor->EvaluatePackage(false, true);
            }
        }

        auto*       first = Slot(kFirstSlot);
        const auto* child = first ? Find(first->GetFormID()) : nullptr;
        if (child && child->home != g_firstHome && AtHome(*child, first)) {
            g_firstHome = child->home;
            Script("FirstChildMoved", RE::TESForm::LookupByID<RE::BGSLocation>(child->home));
        }
        PlayerAt(player->GetCurrentLocation(), now);

        const int count = g_children.size() > 1 ? 2 : static_cast<int>(g_children.size());
        if (count > 0 && count != g_counted) {
            g_counted = count;
            Script("SetChildCount", static_cast<int>(count));
        }
    }

    void RegisterPapyrus(RE::BSScript::IVirtualMachine* a_vm)
    {
        a_vm->RegisterFunction("AddChild", kScript, AddChild);
        a_vm->RegisterFunction("MoveChild", kScript, MoveChild);
        a_vm->RegisterFunction("GetChildHome", kScript, GetChildHome);
        a_vm->RegisterFunction("GetChildBed", kScript, GetChildBed);
        a_vm->RegisterFunction("GetChildren", kScript, GetChildren);
        a_vm->RegisterFunction("RejoinFamily", kScript, RejoinFamily);
    }

    void Save(SKSE::SerializationInterface* a_out)
    {
        const std::scoped_lock lock(g_lock);
        const auto count = static_cast<std::uint32_t>(g_children.size());
        if (!a_out->OpenRecord(kSerial, 3) || !a_out->WriteRecordData(g_firstHome) || !a_out->WriteRecordData(g_chestShown) || !a_out->WriteRecordData(count)) {
            logger::error("Couldn't save the children.");
            return;
        }
        for (const auto& child : g_children) {
            if (!a_out->WriteRecordData(child)) logger::error("Couldn't save child {:08X}.", child.id);
        }
    }

    void Load(SKSE::SerializationInterface* a_in, std::uint32_t a_version)
    {
        const std::scoped_lock lock(g_lock);
        std::uint32_t count = 0;
        RE::FormID    first = 0;
        if (a_version < 1 || a_version > 3 || !a_in->ReadRecordData(first) || (a_version > 2 && !a_in->ReadRecordData(g_chestShown)) || !a_in->ReadRecordData(count)) return;
        if (!first || !a_in->ResolveFormID(first, g_firstHome)) g_firstHome = 0;
        for (std::uint32_t i = 0; i < count; ++i) {
            Child child{};
            const std::uint32_t size = a_version == 1 ? offsetof(Child, isNew) : a_version == 2 ? offsetof(Child, seen) : sizeof(Child);
            if (a_in->ReadRecordData(&child, size) != size) return;
            if (a_version < 3) child.seen = RE::Calendar::GetSingleton()->GetCurrentGameTime();
            if (!a_in->ResolveFormID(child.id, child.id) || !a_in->ResolveFormID(child.home, child.home)) {
                logger::warn("A child or their home is gone (plugin removed?).");
                continue;
            }
            if (child.bed && !a_in->ResolveFormID(child.bed, child.bed)) child.bed = 0;
            g_children.push_back(child);
        }
    }

    void Revert()
    {
        const std::scoped_lock lock(g_lock);
        g_playing   = false;
        g_firstHome = 0;
        g_playerAt  = nullptr;
        g_visiting  = 0;
        g_chestShown = false;
        g_counted = 0;
        g_sent.clear();
        g_children.clear();
    }
}

extern "C" DLLEXPORT std::uint32_t HUA_GetChildren(RE::FormID* a_out, std::uint32_t a_max)
{
    return HUA::Children::List(a_out, a_max);
}

extern "C" DLLEXPORT RE::FormID HUA_GetChildHome(RE::FormID a_child)
{
    return HUA::Children::HomeOf(a_child);
}

extern "C" DLLEXPORT RE::FormID HUA_GetSpouseHome()
{
    return HUA::Homes::SpouseHome();
}
