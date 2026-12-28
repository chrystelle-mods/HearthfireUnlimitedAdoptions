#pragma once

namespace HUA::Homes
{
    void OnData();
    void Refresh();
    void Report();
    void Patch(RE::TESTopicInfo* a_info);
    void PatchMove(RE::TESTopicInfo* a_info);
    void PatchOrphanage(RE::TESTopicInfo* a_info);
    void PatchMarriage(RE::TESTopicInfo* a_info);
    void PatchOrphans(RE::TESTopicInfo* a_info);
    void ChooseHome(RE::Actor* a_moving = nullptr, bool a_spouse = false);
    bool IsSpouseInfo(RE::FormID a_info);

    bool                    Enabled(RE::FormID a_ref, int a_depth = 0);
    std::vector<RE::FormID> Refs(RE::FormID a_location, RE::FormID a_type);
    const char*             Blocked(RE::FormID a_location);
    RE::TESObjectREFR*      ArrivalAt(RE::FormID a_location);
    RE::TESObjectCELL*      CellOf(RE::FormID a_location);
    RE::FormID              FamilyHome();
    RE::FormID              SpouseHome();
    bool                    ReopenAdoptions();

    struct Row
    {
        RE::FormID  location;
        std::string name;
        int         beds;
        int         taken;
        bool        hidden;
    };
    std::string      ScanCell();
    std::vector<Row> Rows();
    bool             Hide(RE::FormID a_location, bool a_hide);

    bool RegisterPapyrus(RE::BSScript::IVirtualMachine* a_vm);
    void Save(SKSE::SerializationInterface* a_out);
    void Load(SKSE::SerializationInterface* a_in);
    void Revert();

    inline constexpr RE::FormID kAdoptableQuest = 0x4291;
    inline constexpr RE::FormID kHomeTopic      = 0x85C;
    inline constexpr RE::FormID kHomeInfo       = 0xC77;
    inline constexpr RE::FormID kMoveTopic      = 0x8E5;
    inline constexpr RE::FormID kMoveInfo       = 0xC96;
    inline constexpr RE::FormID kOrphanageTopic = 0xB62;
    inline constexpr RE::FormID kSpouseTopic    = 0x9B9;
    inline constexpr RE::FormID kWeddingTopic   = 0xB76;
}
