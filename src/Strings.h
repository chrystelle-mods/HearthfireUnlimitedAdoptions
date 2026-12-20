#pragma once

namespace HUA::Strings
{
    void        Load();
    std::string Get(std::string_view a_key);
    bool        RegisterPapyrus(RE::BSScript::IVirtualMachine* a_vm);
}
