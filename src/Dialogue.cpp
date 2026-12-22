#include "Dialogue.h"

#include "Children.h"
#include "Homes.h"

#include <unordered_set>

namespace HUA::Dialogue
{
    namespace
    {
        constexpr auto kHearthfire = "HearthFires.esm"sv;

        RE::TESQuest*                          g_quest = nullptr;
        RE::TESQuest*                          g_familyLife = nullptr;
        RE::TESFaction*                        g_children = nullptr;
        std::unordered_set<std::uint32_t>      g_aliases;
        std::size_t                            g_changed = 0;

        bool IsChildAlias(std::string_view a_name)
        {
            return a_name.size() > 5 && _strnicmp(a_name.data(), "Child", 5) == 0 &&
                   std::ranges::all_of(a_name.substr(5), [](char c) { return c >= '0' && c <= '9'; });
        }

        void Patch(RE::TESTopicInfo* a_info)
        {
            using Function = RE::FUNCTION_DATA::FunctionID;
            if (!a_info || !a_info->parentTopic || a_info->parentTopic->ownerQuest != g_quest) return;
            for (auto* item = a_info->objConditions.head; item; item = item->next) {
                auto& data = item->data;
                if (data.functionData.function != Function::kGetIsAliasRef) continue;
                if (data.object != RE::CONDITIONITEMOBJECT::kSelf || data.flags.global || data.flags.swapTarget) continue;
                if (data.flags.opCode != RE::CONDITION_ITEM_DATA::OpCode::kEqualTo || data.comparisonValue.f != 1.0f) continue;
                const auto alias = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(data.functionData.params[0]));
                if (!g_aliases.contains(alias)) continue;
                data.functionData.params[0] = g_children;
                data.functionData.function  = Function::kGetInFaction;
                ++g_changed;
            }
        }

        class ActivateSink : public RE::BSTEventSink<RE::TESActivateEvent>
        {
        public:
            static ActivateSink* Get() { static ActivateSink s; return &s; }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESActivateEvent* a_event, RE::BSTEventSource<RE::TESActivateEvent>*) override
            {
                if (a_event && a_event->actionRef && a_event->actionRef->IsPlayerRef()) Children::OnActivate(a_event->objectActivated.get());
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        struct InitItem
        {
            static void thunk(RE::TESTopicInfo* a_this)
            {
                func(a_this);
                if (g_quest) Patch(a_this);
                Homes::Patch(a_this);
            }
            static inline REL::Relocation<decltype(thunk)> func;
        };

        const char* NameOf(RE::TESObjectREFR* a_ref)
        {
            const char* name = a_ref->GetDisplayFullName();
            auto*       npc  = a_ref->GetBaseObject() ? a_ref->GetBaseObject()->As<RE::TESNPC>() : nullptr;
            if (npc && !npc->shortName.empty() && name && std::string_view(name) == npc->GetFullName()) {
                return npc->shortName.c_str();
            }
            return name;
        }

        const char* NameFor(const char* a_alias)
        {
            auto* topics = RE::MenuTopicManager::GetSingleton();
            if (topics) {
                auto speaker = topics->speaker.get();
                auto* actor  = speaker ? speaker->As<RE::Actor>() : nullptr;
                if (actor && actor->IsInFaction(g_children)) return NameOf(actor);
            }
            for (auto* alias : g_quest->aliases) {
                if (!alias || _stricmp(alias->aliasName.c_str(), a_alias) != 0) continue;
                auto ref = g_quest->GetAliasedRef(alias->aliasID).get();
                return ref ? NameOf(ref.get()) : nullptr;
            }
            return nullptr;
        }

        const char* EventChildName(const char* a_alias)
        {
            if (_stricmp(a_alias, "EventChild1") != 0 && _stricmp(a_alias, "EventChild2") != 0) return nullptr;
            for (auto* alias : g_familyLife->aliases) {
                if (!alias || _stricmp(alias->aliasName.c_str(), a_alias) != 0) continue;
                auto ref = g_familyLife->GetAliasedRef(alias->aliasID).get();
                return ref ? NameOf(ref.get()) : nullptr;
            }
            return nullptr;
        }

        struct ResolveAlias
        {
            struct Context
            {
                RE::TESQuest*             quest;
                RE::BGSQuestInstanceText* instance;
                RE::BSString              result;
            };

            static const char* thunk(Context* a_context, const char* a_sub, const char* a_alias)
            {
                if (a_context && g_quest && a_context->quest == g_quest && a_alias && IsChildAlias(a_alias) &&
                    (!a_sub || _stricmp(a_sub, "ShortName") == 0)) {
                    if (const char* name = NameFor(a_alias); name && name[0]) {
                        logger::info("<Alias{}{}={}> -> {}", a_sub ? "." : "", a_sub ? a_sub : "", a_alias, name);
                        return name;
                    }
                }
                if (a_context && g_familyLife && a_context->quest == g_familyLife && a_alias &&
                    (!a_sub || _stricmp(a_sub, "ShortName") == 0)) {
                    if (const char* name = EventChildName(a_alias); name && name[0]) {
                        logger::info("<Alias{}{}={}> -> {}", a_sub ? "." : "", a_sub ? a_sub : "", a_alias, name);
                        return name;
                    }
                }
                return func(a_context, a_sub, a_alias);
            }
            static inline REL::Relocation<decltype(thunk)> func;
        };

        class MenuSink : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
        public:
            static MenuSink* Get() { static MenuSink s; return &s; }

            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (a_event && a_event->opening && a_event->menuName == RE::DialogueMenu::MENU_NAME) {
                    Homes::Refresh();
                    SKSE::GetTaskInterface()->AddTask([] {
                        auto* topics = RE::MenuTopicManager::GetSingleton();
                        if (!topics || !topics->dialogueList) return;
                        auto  speaker = topics->speaker.get();
                        auto* actor   = speaker ? speaker->As<RE::Actor>() : nullptr;
                        if (actor) Children::OnActivate(actor);
                        logger::info("Talking to {} (adopted: {})", speaker ? speaker->GetDisplayFullName() : "?",
                                     actor && g_children && actor->IsInFaction(g_children));
                        for (auto* line : *topics->dialogueList) {
                            if (!line) continue;
                            logger::info("  [{:08X}] {}", line->parentTopicInfo ? line->parentTopicInfo->GetFormID() : 0,
                                         line->topicText.c_str() ? line->topicText.c_str() : "");
                        }
                    });
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        class LineSink : public RE::BSTEventSink<RE::TESTopicInfoEvent>
        {
        public:
            static LineSink* Get() { static LineSink s; return &s; }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESTopicInfoEvent* a_event, RE::BSTEventSource<RE::TESTopicInfoEvent>*) override
            {
                static const auto homeInfo = RE::TESDataHandler::GetSingleton()->LookupFormID(Homes::kHomeInfo, kHearthfire);
                static const auto moveInfo = RE::TESDataHandler::GetSingleton()->LookupFormID(Homes::kMoveInfo, kHearthfire);
                if (!a_event || a_event->type != RE::TESTopicInfoEvent::TopicInfoEventType::kTopicBegin) return RE::BSEventNotifyControl::kContinue;
                if (a_event->topicInfoFormID == homeInfo) {
                    logger::info("Choosing a home.");
                    Homes::ChooseHome();
                } else if (a_event->topicInfoFormID == moveInfo || a_event->topicInfoFormID == moveInfo + 1) {
                    if (auto* child = a_event->speakerRef ? a_event->speakerRef->As<RE::Actor>() : nullptr) Homes::ChooseHome(child);
                } else if (Homes::IsSpouseInfo(a_event->topicInfoFormID)) {
                    if (auto* spouse = a_event->speakerRef ? a_event->speakerRef->As<RE::Actor>() : nullptr) Homes::ChooseHome(spouse, true);
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        void InstallNameHook()
        {
            if (!REL::Module::IsAE()) {
                logger::error("Child names: only Skyrim AE is supported so far.");
                return;
            }
            const auto parser  = REL::ID(23899).address();
            const auto resolve = REL::ID(23907).address();
            std::uintptr_t site = 0;
            for (auto at = parser; at < parser + 0x700; ++at) {
                if (*reinterpret_cast<const std::uint8_t*>(at) != 0xE8) continue;
                std::int32_t offset;
                std::memcpy(&offset, reinterpret_cast<const void*>(at + 1), sizeof(offset));
                if (at + 5 + offset != resolve) continue;
                if (site) {
                    logger::error("Child names: found the call twice, not hooking.");
                    return;
                }
                site = at;
            }
            if (!site) {
                logger::error("Child names: the call wasn't found, not hooking.");
                return;
            }
            SKSE::AllocTrampoline(14);
            ResolveAlias::func = SKSE::GetTrampoline().write_call<5>(site, ResolveAlias::thunk);
            logger::info("Child names: hooked at +0x{:X}.", site - parser);
        }
    }

    void Install()
    {
        REL::Relocation<std::uintptr_t> vtable{ RE::TESTopicInfo::VTABLE[0] };
        InitItem::func = vtable.write_vfunc(0x13, InitItem::thunk);
        InstallNameHook();
    }

    void OnData()
    {
        auto* data  = RE::TESDataHandler::GetSingleton();
        auto* quest = data->LookupForm<RE::TESQuest>(0x42B4, kHearthfire);
        g_children  = data->LookupForm<RE::TESFaction>(0x183A8, kHearthfire);
        if (!quest || !g_children) {
            logger::error("Hearthfire's adoption records weren't found.");
            return;
        }
        for (auto* alias : quest->aliases) {
            if (alias && IsChildAlias(alias->aliasName.c_str())) g_aliases.insert(alias->aliasID);
        }
        g_quest = quest;
        g_familyLife = data->LookupForm<RE::TESQuest>(0x800, "IDE Hearthfire.esp"sv);
        logger::info("{} child aliases.{}", g_aliases.size(), g_familyLife ? " Family Life found." : "");
        Sweep();
        RE::UI::GetSingleton()->AddEventSink<RE::MenuOpenCloseEvent>(MenuSink::Get());
        RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESTopicInfoEvent>(LineSink::Get());
        RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESActivateEvent>(ActivateSink::Get());
    }

    void Sweep()
    {
        if (!g_quest) return;
        std::size_t infos = 0;
        for (auto* topic : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESTopic>()) {
            if (!topic || topic->ownerQuest != g_quest || !topic->topicInfos) continue;
            for (std::uint32_t i = 0; i < topic->numTopicInfos; ++i) {
                if (!topic->topicInfos[i]) continue;
                ++infos;
                Patch(topic->topicInfos[i]);
            }
        }
        logger::info("Adoption dialogue: {} lines loaded, {} conditions changed in total.", infos, g_changed);
    }
}
