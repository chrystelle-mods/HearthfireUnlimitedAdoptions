#include "Strings.h"

#include <unordered_map>

namespace HUA::Strings
{
    namespace
    {
        std::unordered_map<std::string, std::string> g_strings;

        std::string Language()
        {
            auto*       ini     = RE::INISettingCollection::GetSingleton();
            const auto* setting = ini ? ini->GetSetting("sLanguage:General") : nullptr;
            const bool  set     = setting && setting->GetType() == RE::Setting::Type::kString && setting->data.s && *setting->data.s;
            return set ? setting->data.s : "ENGLISH";
        }

        void Read(const std::string& a_language)
        {
            const auto path = std::format("Interface\\Translations\\HearthfireUnlimitedAdoptions_{}.txt", a_language);
            RE::BSResourceNiBinaryStream stream{ path };
            if (!stream.good()) {
                logger::info("Text: no {}.", path);
                return;
            }
            std::uint16_t bom  = 0;
            std::uint64_t read = 0;
            stream.stream->DoRead(&bom, sizeof(bom), read);
            if (read != sizeof(bom) || bom != 0xFEFF) {
                logger::error("Text: {} must be saved as UTF-16 LE with a BOM.", path);
                return;
            }
            std::wstring text;
            wchar_t      buffer[4096];
            for (;;) {
                stream.stream->DoRead(buffer, sizeof(buffer), read);
                if (read == 0) break;
                text.append(buffer, static_cast<std::size_t>(read / sizeof(wchar_t)));
            }
            int lines = 0;
            for (std::wstring_view rest = text; !rest.empty();) {
                const auto end  = rest.find(L'\n');
                auto       line = rest.substr(0, end);
                rest            = end == std::wstring_view::npos ? std::wstring_view{} : rest.substr(end + 1);
                if (!line.empty() && line.back() == L'\r') line.remove_suffix(1);
                const auto tab = line.find(L'\t');
                if (line.empty() || line.front() != L'$' || tab == std::wstring_view::npos || tab + 1 == line.size()) continue;
                const auto key   = SKSE::stl::utf16_to_utf8(line.substr(0, tab));
                const auto value = SKSE::stl::utf16_to_utf8(line.substr(tab + 1));
                if (!key || !value) continue;
                g_strings[*key] = *value;
                ++lines;
            }
            logger::info("Text: {} lines from {}.", lines, path);
        }

        void Replace(std::string& a_text, std::string_view a_slot, std::string_view a_value)
        {
            if (const auto at = a_text.find(a_slot); at != std::string::npos) a_text.replace(at, a_slot.size(), a_value);
        }

        RE::BSFixedString GetText(RE::StaticFunctionTag*, RE::BSFixedString a_key, RE::BSFixedString a_first, RE::BSFixedString a_second)
        {
            auto text = Get(a_key.c_str());
            Replace(text, "{1}", a_second.c_str());
            Replace(text, "{0}", a_first.c_str());
            return text;
        }
    }

    void Load()
    {
        g_strings.clear();
        Read("ENGLISH");
        if (const auto language = Language(); _stricmp(language.c_str(), "ENGLISH") != 0) Read(language);
    }

    std::string Get(std::string_view a_key)
    {
        const auto it = g_strings.find(std::string(a_key));
        if (it != g_strings.end()) return it->second;
        logger::error("Text: {} is missing.", a_key);
        return {};
    }

    bool RegisterPapyrus(RE::BSScript::IVirtualMachine* a_vm)
    {
        a_vm->RegisterFunction("GetText", "HearthfireUnlimitedAdoptions", GetText);
        return true;
    }
}
