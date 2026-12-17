#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include <imgui.h>

#include "http.h"
#include "images.h"
#include "models.h"
#include "player.h"
#include "render.h"
#include "task.h"
#include "update.h"

class NovaApp {
public:
    struct Input {
        bool up = false;
        bool down = false;
        bool left = false;
        bool right = false;
        bool accept = false;
        bool back = false;
        bool minus = false;
    };

    NovaApp(NovaRenderer &renderer, NovaPlayer &player, const std::string &argv0 = "");
    ~NovaApp();

    void tick();
    void draw(const Input &in);
    bool on_player_screen() const { return screen == Screen::Player; }
    void shutdown();

private:
    enum class Screen { Home, Detail, Hosters, Player, Update };
    enum class Section { Popular = 0, Alphabet = 1, Genre = 2, Search = 3 };

    // Startseite
    void process_home_tasks();
    void draw_home(const Input &in, float s, float base);
    void load_rows();
    void load_popular_more();
    void load_genres();
    void load_search();
    void load_list(const std::string &context, int page);
    void ensure_list_context(const std::string &context);
    void switch_kind(Kind next);
    void switch_section(Section next);
    void select_row(int index);
    void select_letter(int index);
    void select_genre(int index);
    void trigger_search();
    std::string home_list_context() const;

    // Details
    void open_card(const Card &card);
    void load_details();
    void load_episodes(int season_index);
    void process_detail_tasks();
    void draw_detail(const Input &in, float s, float base);

    // Hoster
    void open_hosters(int episode_index);
    void load_hosters();
    void start_resolve(int hoster_index);
    void process_hoster_tasks();
    void draw_hosters(const Input &in, float s, float base);

    // Player
    void draw_player(const Input &in, float s, float base);

    // Update
    void start_update_check();
    void process_update_tasks();
    void open_update();
    void start_update_download();
    void draw_update(const Input &in, float s, float base);

    // Zeichnen
    void draw_poster(const std::string &url, ImVec2 pos, ImVec2 size, float s);
    int draw_grid(const std::vector<Card> &cards, int focus_index, bool focus_active,
                  const Input &in, float s, float base, int cols);
    bool centered_button(const char *id, const std::string &label, bool focused,
                         bool scroll, float s, float base);
    bool list_row(const char *id_prefix, int index, const std::string &title,
                  const std::string &right_text, bool focused, bool scroll,
                  float s, float base);
    void top_bar(const std::string &title, const std::string &hint, float s, float base);

    NovaRenderer &renderer;
    NovaPlayer &player;
    std::shared_ptr<HttpClient> http;
    ImageStore images;
    Screen screen = Screen::Home;
    bool shutdown_done = false;

    // Startseite: Zustand
    Kind kind = Kind::Anime;
    Section section = Section::Popular;
    int zone = 0; // 0 = Katalog-Wahl, 1 = Bereich, 2 = Steuerleiste, 3 = Karten
    int kind_focus = 0;
    int section_focus = 0;
    int ctrl_focus = 0;
    int grid_focus = 0;
    bool focus_changed = true;

    // Beliebt
    NovaTask<std::vector<PopularRow>> rows_task;
    bool rows_loading = false;
    std::string rows_error;
    std::vector<PopularRow> rows;
    int row_selected = 0;
    int popular_page = 1;
    bool popular_has_more = false;
    NovaTask<std::vector<Card>> popular_more_task;
    bool popular_more_loading = false;
    std::string popular_more_error;

    // A-Z und Genre
    std::string letter = "A";
    NovaTask<std::vector<Genre>> genres_task;
    bool genres_loading = false;
    std::string genres_error;
    std::vector<Genre> genres;
    std::string genre_selected;

    NovaTask<std::vector<Card>> list_task;
    bool list_loading = false;
    std::string list_error;
    std::string list_retry_context;
    int list_retry_page = 1;
    std::string list_pending_context;
    int list_pending_page = 1;
    Kind list_kind = Kind::Anime;
    std::vector<Card> list_cards;
    int list_page = 1;
    bool list_has_more = false;
    std::string list_context_loaded;
    bool list_is_loading_more = false;

    // Suche
    std::string query;
    NovaTask<std::vector<Card>> search_task;
    bool search_loading = false;
    std::string search_error;
    std::vector<Card> search_cards;

    // Details
    Kind detail_kind = Kind::Anime;
    std::string detail_url;
    Details details;
    NovaTask<Details> details_task;
    bool details_loading = false;
    std::string details_error;
    int season_selected = 0;
    int season_focus = 0;
    int ep_focus = 0;
    int detail_zone = 0;
    bool episodes_reset_scroll = false;
    NovaTask<std::vector<Episode>> episodes_task;
    bool episodes_loading = false;
    std::string episodes_error;
    std::vector<Episode> episodes;

    // Hoster
    Kind hosters_kind = Kind::Anime;
    std::string hosters_page_url;
    std::string hosters_title;
    NovaTask<std::vector<Hoster>> hosters_task;
    bool hosters_loading = false;
    std::string hosters_error;
    std::vector<Hoster> hosters;
    int hoster_focus = 0;
    NovaTask<Stream> resolve_task;
    bool resolve_loading = false;
    std::string resolve_error;
    int resolving_index = -1;

    // Player
    std::string player_title;

    // Update
    struct UpdateProgress {
        std::atomic<long long> done{0};
        std::atomic<long long> total{0};
    };
    NovaTask<UpdateRelease> update_check_task;
    bool update_checking = false;
    bool update_available = false;
    bool update_shown_once = false;
    UpdateRelease update_release;
    NovaTask<long long> update_download_task;
    bool update_downloading = false;
    bool update_installed = false;
    std::string update_error;
    int update_focus = 0;
    Screen update_return_screen = Screen::Home;
    std::string update_target;
    std::shared_ptr<UpdateProgress> update_progress;
};
