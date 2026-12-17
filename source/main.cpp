#include <switch.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include <imgui.h>

#include "imgui_nx.h"
#include "player.h"
#include "render.h"

#ifndef NOVA_VERSION
#define NOVA_VERSION "dev"
#endif

extern "C" u32 __nx_applet_exit_mode, __nx_nv_service_type, __nx_nv_transfermem_size;

namespace {

constexpr const char *kTestStream =
    "https://test-streams.mux.dev/x36xhzz/x36xhzz.m3u8";
constexpr const char *kCustomStreamFile = "sdmc:/switch/nova/stream.txt";

struct CustomStream {
    bool ok = false;
    std::string url;
    std::string referer;
};

enum class Screen { Home, Player };

struct AppState {
    Screen screen = Screen::Home;
    CustomStream custom;
    int home_selected = 0;
    std::string title;
    std::string url;
    std::string referer;
};

CustomStream read_custom_stream()
{
    CustomStream out;
    FILE *fp = std::fopen(kCustomStreamFile, "r");
    if (!fp)
        return out;

    char line[2048];
    while (std::fgets(line, sizeof(line), fp)) {
        size_t len = std::strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r' ||
                           line[len - 1] == ' ' || line[len - 1] == '\t'))
            line[--len] = '\0';
        if (len == 0)
            continue;
        if (out.url.empty())
            out.url = line;
        else {
            out.referer = line;
            break;
        }
    }
    std::fclose(fp);
    out.ok = !out.url.empty();
    return out;
}

void setup_style()
{
    ImGuiStyle &style = ImGui::GetStyle();
    style.WindowRounding = 0.0f;
    style.ChildRounding = 12.0f;
    style.FrameRounding = 12.0f;
    style.WindowPadding = ImVec2(72.0f, 64.0f);
    style.FramePadding = ImVec2(24.0f, 18.0f);
    style.ItemSpacing = ImVec2(16.0f, 16.0f);

    ImVec4 *c = style.Colors;
    c[ImGuiCol_WindowBg] = ImVec4(0.05f, 0.07f, 0.11f, 1.0f);
    c[ImGuiCol_Text] = ImVec4(0.95f, 0.96f, 0.98f, 1.0f);
    c[ImGuiCol_TextDisabled] = ImVec4(0.55f, 0.59f, 0.66f, 1.0f);
    c[ImGuiCol_Header] = ImVec4(0.11f, 0.48f, 0.80f, 1.0f);
    c[ImGuiCol_HeaderHovered] = ImVec4(0.15f, 0.56f, 0.92f, 1.0f);
    c[ImGuiCol_HeaderActive] = ImVec4(0.09f, 0.40f, 0.68f, 1.0f);
    c[ImGuiCol_FrameBg] = ImVec4(1.0f, 1.0f, 1.0f, 0.12f);
    c[ImGuiCol_PlotHistogram] = ImVec4(0.20f, 0.68f, 1.0f, 1.0f);
}

std::string format_time(double seconds)
{
    if (seconds < 0.0 || !std::isfinite(seconds))
        return "--:--";
    int total = static_cast<int>(seconds);
    int h = total / 3600;
    int m = (total % 3600) / 60;
    int s = total % 60;
    char buf[32];
    if (h > 0)
        std::snprintf(buf, sizeof(buf), "%d:%02d:%02d", h, m, s);
    else
        std::snprintf(buf, sizeof(buf), "%02d:%02d", m, s);
    return buf;
}

enum class HomeAction { None, Test, Custom, Exit };

void start_playback(AppState &app, NovaPlayer &player, const std::string &title,
                    const std::string &url, const std::string &referer)
{
    app.title = title;
    app.url = url;
    app.referer = referer;
    app.screen = Screen::Player;
    player.load(url, referer);
}

HomeAction draw_home(AppState &app, NovaPlayer &player, bool activate_selected)
{
    ImGuiIO &io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::Begin("##home", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                 ImGuiWindowFlags_NoSavedSettings);

    ImGui::SetWindowFontScale(2.6f);
    ImGui::TextUnformatted("NOVA");
    ImGui::SetWindowFontScale(1.0f);
    ImGui::TextUnformatted("Filme, Serien und Anime auf der Nintendo Switch");
    ImGui::TextDisabled("Homebrew-Port " NOVA_VERSION);
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    ImGui::Spacing();

    const ImVec2 row_size(620.0f, 68.0f);
    HomeAction action = HomeAction::None;
    int index = 0;

    auto row = [&](const char *label, HomeAction value) {
        bool selected = (app.home_selected == index);
        if (ImGui::Selectable(label, selected, 0, row_size))
            action = value;
        if (activate_selected && selected)
            action = value;
        ImGui::Spacing();
        index++;
    };

    row("Player-Test starten", HomeAction::Test);
    if (app.custom.ok)
        row("Eigene URL abspielen", HomeAction::Custom);
    row("Beenden", HomeAction::Exit);

    if (app.custom.ok)
        ImGui::TextDisabled("Eigene URL: %s", app.custom.url.c_str());
    else
        ImGui::TextDisabled("Eigene URL: /switch/nova/stream.txt anlegen");

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if (!player.ok()) {
        ImGui::TextColored(ImVec4(1.0f, 0.42f, 0.42f, 1.0f),
                           "mpv konnte nicht gestartet werden.");
    } else {
        ImGui::TextDisabled("mpv %s  |  FFmpeg %s",
                            player.mpv_version().c_str(),
                            player.ffmpeg_version().c_str());
    }
    ImGui::TextDisabled("A: Auswaehlen  |  D-Pad: Navigieren  |  +: Beenden");

    ImGui::End();

    switch (action) {
    case HomeAction::Test:
        start_playback(app, player, "Teststream", kTestStream, "");
        break;
    case HomeAction::Custom:
        start_playback(app, player, "Eigene URL", app.custom.url, app.custom.referer);
        break;
    case HomeAction::Exit:
        break;
    case HomeAction::None:
        break;
    }
    return action;
}

void draw_player_overlay(const AppState &app, const NovaPlayer &player)
{
    ImGuiIO &io = ImGui::GetIO();
    const ImVec2 size = io.DisplaySize;

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::Begin("##player_overlay", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoInputs);

    ImGui::SetCursorPos(ImVec2(32.0f, 24.0f));
    ImGui::Text("%s", app.title.c_str());

    std::string status;
    ImVec4 color(0.95f, 0.96f, 0.98f, 1.0f);
    switch (player.state()) {
    case NovaPlayer::State::Idle:
        status = "Bereit";
        break;
    case NovaPlayer::State::Loading:
        status = "Lade Stream ...";
        break;
    case NovaPlayer::State::Playing:
        status = player.paused() ? "Pausiert" : "Wiedergabe";
        break;
    case NovaPlayer::State::Ended:
        status = "Stream beendet. B: Zurueck";
        break;
    case NovaPlayer::State::Error:
        status = "Fehler: " + player.error();
        color = ImVec4(1.0f, 0.42f, 0.42f, 1.0f);
        break;
    }
    ImGui::SetCursorPos(ImVec2(32.0f, 60.0f));
    ImGui::TextColored(color, "%s", status.c_str());

    ImGui::SetCursorPos(ImVec2(32.0f, size.y - 110.0f));
    double pos = player.time_pos();
    double dur = player.duration();
    if (dur > 0.5) {
        ImGui::Text("%s / %s", format_time(pos).c_str(), format_time(dur).c_str());
        ImGui::ProgressBar(static_cast<float>(pos / dur),
                           ImVec2(size.x - 64.0f, 10.0f), "");
    }
    ImGui::TextDisabled("A: Pause  |  Links/Rechts: 10 s  |  B: Zurueck  |  +: Beenden");

    ImGui::End();
    ImGui::PopStyleColor();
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

    AppState app;
    app.custom = read_custom_stream();

    bool running = true;
    while (running && appletMainLoop()) {
        padUpdate(&pad);
        u64 down = padGetButtonsDown(&pad);

        if (down & HidNpadButton_Plus)
            running = false;

        player->update();

        bool activate_selected = false;
        if (app.screen == Screen::Home) {
            int count = app.custom.ok ? 3 : 2;
            if (down & (HidNpadButton_Down | HidNpadButton_StickLDown))
                app.home_selected = (app.home_selected + 1) % count;
            if (down & (HidNpadButton_Up | HidNpadButton_StickLUp))
                app.home_selected = (app.home_selected + count - 1) % count;
            activate_selected = (down & HidNpadButton_A) != 0;
        } else {
            if (down & HidNpadButton_B) {
                player->stop();
                app.screen = Screen::Home;
                app.home_selected = 0;
            }
            if (down & HidNpadButton_A)
                player->toggle_pause();
            if (down & HidNpadButton_Left)
                player->seek_relative(-10.0);
            if (down & HidNpadButton_Right)
                player->seek_relative(10.0);
        }

        imgui::nx::newFrame();
        ImGui::NewFrame();

        if (app.screen == Screen::Home) {
            HomeAction action = draw_home(app, *player, activate_selected);
            if (action == HomeAction::Exit)
                running = false;
        } else {
            draw_player_overlay(app, *player);
        }

        renderer->GetFBImage();
        renderer->begin_frame();
        if (app.screen == Screen::Player)
            renderer->UpdateVO();
        ImGui::Render();
        renderer->end_frame();
        ImGui::EndFrame();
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
