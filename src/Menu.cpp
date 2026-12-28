#include "Menu.h"

#include "Homes.h"

#include "SKSEMenuFramework.h"

#include <mutex>

namespace ImGui = ImGuiMCP;

namespace HUA::Menu
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        std::mutex             g_lock;
        std::vector<Homes::Row> g_rows;
        std::string            g_message;
        std::atomic_bool       g_queued = false;
        Clock::time_point      g_asked;

        void Run(std::function<void()> a_task)
        {
            if (auto* tasks = SKSE::GetTaskInterface()) tasks->AddTask(std::move(a_task));
        }

        void UpdateRows(bool a_now = false)
        {
            if (!a_now && Clock::now() - g_asked < 500ms) return;
            if (g_queued.exchange(true)) return;
            g_asked = Clock::now();
            Run([] {
                auto rows = Homes::Rows();
                std::scoped_lock lock(g_lock);
                g_rows   = std::move(rows);
                g_queued = false;
            });
        }

        bool RightButton(const char* a_label)
        {
            const auto* style = ImGui::GetStyle();
            const float width = ImGui::CalcTextSize(a_label).x + style->FramePadding.x * 2.0f;
            ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - width);
            return ImGui::Button(a_label);
        }

        void HomeLine(const Homes::Row& a_row, const char* a_button, bool a_hide)
        {
            ImGui::PushID(static_cast<int>(a_row.location));
            ImGui::Text("%s (%d %s, %d occupied)", a_row.name.c_str(), a_row.beds, a_row.beds == 1 ? "bed" : "beds", a_row.taken);
            if ((!a_hide || a_row.taken == 0) && RightButton(a_button)) {
                const auto location = a_row.location;
                Run([location, a_hide] {
                    Homes::Hide(location, a_hide);
                    UpdateRows(true);
                });
            }
            ImGui::PopID();
        }

        void __stdcall RenderSettings()
        {
            UpdateRows();
            std::vector<Homes::Row> rows;
            std::string             message;
            {
                std::scoped_lock lock(g_lock);
                rows    = g_rows;
                message = g_message;
            }

            ImGui::SeparatorText("Add a Home");
            ImGui::TextWrapped("Attempt to add a modded location to choices shown in dialog menus.");
            if (ImGui::Button("Scan Current Cell")) {
                Run([] {
                    auto result = Homes::ScanCell();
                    {
                        std::scoped_lock lock(g_lock);
                        g_message = std::move(result);
                    }
                    UpdateRows(true);
                });
            }
            if (!message.empty()) ImGui::TextWrapped("%s", message.c_str());

            ImGui::SeparatorText("Current Homes");
            for (const auto& row : rows) {
                if (!row.hidden) HomeLine(row, "Hide", true);
            }

            if (std::ranges::any_of(rows, &Homes::Row::hidden)) {
                ImGui::SeparatorText("Hidden Homes");
                ImGui::TextWrapped("These homes will not be shown as choices in dialog menus.");
                for (const auto& row : rows) {
                    if (row.hidden) HomeLine(row, "Unhide", false);
                }
            }
        }
    }

    void Register()
    {
        if (!SKSEMenuFramework::IsInstalled()) {
            logger::info("SKSE Menu Framework isn't installed: no settings page.");
            return;
        }
        SKSEMenuFramework::SetSection("Hearthfire Unlimited Adoptions");
        SKSEMenuFramework::AddSectionItem("Settings", RenderSettings);
    }
}
