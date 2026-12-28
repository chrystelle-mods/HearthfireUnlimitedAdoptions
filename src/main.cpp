#include "Children.h"
#include "Dialogue.h"
#include "Homes.h"
#include "Menu.h"

namespace
{
    void InitializeLogging()
    {
        auto path = SKSE::log::log_directory();
        if (!path) SKSE::stl::report_and_fail("Hearthfire Unlimited Adoptions: unable to find the SKSE log folder."sv);
        *path /= "HearthfireUnlimitedAdoptions.log";
        auto log = std::make_shared<spdlog::logger>(
            "Global", std::make_shared<spdlog::sinks::basic_file_sink_mt>(path->string(), true));
        log->set_level(spdlog::level::info);
        log->flush_on(spdlog::level::info);
        spdlog::set_default_logger(std::move(log));
        spdlog::set_pattern("[%H:%M:%S.%e] [%l] %v");
    }

    void OnMessage(SKSE::MessagingInterface::Message* a_msg)
    {
        switch (a_msg->type) {
        case SKSE::MessagingInterface::kDataLoaded:
            HUA::Dialogue::OnData();
            HUA::Homes::OnData();
            HUA::Children::OnData();
            HUA::Menu::Register();
            break;
        case SKSE::MessagingInterface::kPostLoadGame:
        case SKSE::MessagingInterface::kNewGame:
            HUA::Dialogue::Sweep();
            HUA::Children::OnSaveLoaded();
            HUA::Homes::Report();
            break;
        default:
            break;
        }
    }
}

extern "C" DLLEXPORT constinit auto SKSEPlugin_Version = []() {
    SKSE::PluginVersionData v;
    v.PluginVersion(REL::Version("1.2.0.0"sv));
    v.PluginName("HearthfireUnlimitedAdoptions");
    v.UsesAddressLibrary();
    v.UsesNoStructs();
    return v;
}();

extern "C" DLLEXPORT bool SKSEPlugin_Query(const SKSE::QueryInterface*, SKSE::PluginInfo* a_info)
{
    a_info->infoVersion = SKSE::PluginInfo::kVersion;
    a_info->name        = "HearthfireUnlimitedAdoptions";
    a_info->version     = 1;
    return true;
}

extern "C" DLLEXPORT bool SKSEPlugin_Load(const SKSE::LoadInterface* a_skse)
{
    InitializeLogging();
    SKSE::Init(a_skse);
    HUA::Dialogue::Install();
    SKSE::GetPapyrusInterface()->Register(HUA::Homes::RegisterPapyrus);
    auto* cosave = SKSE::GetSerializationInterface();
    cosave->SetUniqueID('HUAd');
    cosave->SetSaveCallback([](SKSE::SerializationInterface* a_out) {
        HUA::Homes::Save(a_out);
        HUA::Children::Save(a_out);
    });
    cosave->SetLoadCallback(HUA::Homes::Load);
    cosave->SetRevertCallback([](SKSE::SerializationInterface*) {
        HUA::Homes::Revert();
        HUA::Children::Revert();
    });
    return SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
}
