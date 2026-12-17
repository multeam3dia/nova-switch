#include <switch.h>

#include <chrono>
#include <cstdio>

#include <imgui.h>

#include "app.h"
#include "imgui_nx.h"
#include "player.h"
#include "render.h"

#ifndef NOVA_VERSION
#define NOVA_VERSION "dev"
#endif

extern "C" u32 __nx_applet_exit_mode, __nx_nv_service_type, __nx_nv_transfermem_size;

namespace {

void setup_style()
{
    ImGuiStyle &style = ImGui::GetStyle();
    style.WindowRounding = 0.0f;
    style.ChildRounding = 0.0f;
    style.FrameRounding = 10.0f;
    style.WindowPadding = ImVec2(32.0f, 22.0f);
    style.ItemSpacing = ImVec2(10.0f, 10.0f);
    style.FramePadding = ImVec2(14.0f, 8.0f);

    ImVec4 *c = style.Colors;
    c[ImGuiCol_WindowBg] = ImVec4(0.055f, 0.075f, 0.115f, 1.0f);
    c[ImGuiCol_Text] = ImVec4(0.93f, 0.95f, 0.97f, 1.0f);
    c[ImGuiCol_TextDisabled] = ImVec4(0.55f, 0.59f, 0.66f, 1.0f);
    c[ImGuiCol_Header] = ImVec4(0.18f, 0.43f, 0.75f, 1.0f);
    c[ImGuiCol_HeaderHovered] = ImVec4(0.24f, 0.52f, 0.85f, 1.0f);
    c[ImGuiCol_HeaderActive] = ImVec4(0.15f, 0.36f, 0.65f, 1.0f);
    c[ImGuiCol_FrameBg] = ImVec4(1.0f, 1.0f, 1.0f, 0.12f);
}

} // namespace

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x20);

    appletLockExit();
    auto applet_type = appletGetAppletType();
    bool application_mode = applet_type == AppletType_Application ||
                            applet_type == AppletType_SystemApplication;
    __nx_nv_service_type = NvServiceType_Factory;
    __nx_nv_transfermem_size = (application_mode ? 16 : 3) * 0x100000;

    romfsInit();
    auto socket_conf = *socketGetDefaultInitConfig();
    socket_conf.bsd_service_type = BsdServiceType_Auto;
    socketInitialize(&socket_conf);

    appletSetWirelessPriorityMode(AppletWirelessPriorityMode_OptimizedForWlan);

    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    auto *renderer = new NovaRenderer();
    renderer->Init_ImGui();
    if (!renderer->initialize()) {
        std::printf("Nova: Renderer konnte nicht gestartet werden.\n");
        delete renderer;
        return 1;
    }
    renderer->Init_ImGui_deko3d();
    setup_style();

    auto *player = new NovaPlayer();
    if (player->ok())
        renderer->create_mpv_render_context(player->get_handle());

    bool running = true;
    {
        NovaApp app(*renderer, *player, argc > 0 && argv ? argv[0] : "");

        auto prev_time = std::chrono::steady_clock::now();
        float rep_up = 0.0f, rep_down = 0.0f, rep_left = 0.0f, rep_right = 0.0f;

        while (running && appletMainLoop()) {
            auto now = std::chrono::steady_clock::now();
            float dt = std::chrono::duration<float>(now - prev_time).count();
            prev_time = now;
            if (dt < 0.0f)
                dt = 0.0f;
            if (dt > 0.25f)
                dt = 0.25f;

            padUpdate(&pad);
            u64 down = padGetButtonsDown(&pad);
            u64 held = padGetButtons(&pad);

            if (down & HidNpadButton_Plus)
                running = false;

            auto direction = [&](u64 mask, float &timer) -> bool {
                if (down & mask) {
                    timer = 0.0f;
                    return true;
                }
                if (held & mask) {
                    timer += dt;
                    if (timer >= 0.38f) {
                        timer -= 0.10f;
                        return true;
                    }
                    return false;
                }
                timer = 0.0f;
                return false;
            };

            NovaApp::Input in;
            in.up = direction(HidNpadButton_Up | HidNpadButton_StickLUp, rep_up);
            in.down = direction(HidNpadButton_Down | HidNpadButton_StickLDown, rep_down);
            in.left = direction(HidNpadButton_Left | HidNpadButton_StickLLeft, rep_left);
            in.right = direction(HidNpadButton_Right | HidNpadButton_StickLRight, rep_right);
            in.accept = (down & HidNpadButton_A) != 0;
            in.back = (down & HidNpadButton_B) != 0;
            in.minus = (down & HidNpadButton_Minus) != 0;

            app.tick();

            imgui::nx::newFrame();
            ImGui::NewFrame();
            app.draw(in);

            renderer->GetFBImage();
            renderer->begin_frame();
            if (app.on_player_screen())
                renderer->UpdateVO();
            ImGui::Render();
            renderer->end_frame();
            ImGui::EndFrame();
        }
        app.shutdown();
    }

    renderer->destroy_mpv_render_context();
    delete player;
    delete renderer;

    nvExit();
    romfsExit();
    socketExit();
    appletUnlockExit();

    return 0;
}
