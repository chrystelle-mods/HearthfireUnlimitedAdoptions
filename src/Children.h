#pragma once

namespace HUA::Children
{
    void OnData();
    void OnSaveLoaded();
    void OnActivate(RE::TESObjectREFR* a_ref);
    void Tick();

    int        CountAt(RE::FormID a_home);
    RE::FormID HomeOf(RE::FormID a_child);
    std::uint32_t List(RE::FormID* a_out, std::uint32_t a_max);

    void RegisterPapyrus(RE::BSScript::IVirtualMachine* a_vm);
    void Save(SKSE::SerializationInterface* a_out);
    void Load(SKSE::SerializationInterface* a_in, std::uint32_t a_version);
    void Revert();

    inline constexpr std::uint32_t kSerial = 'KIDS';
}
