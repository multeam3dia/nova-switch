#include "app.h"

#include <switch.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <imgui.h>

#include "sources.h"

namespace {

const ImU32 kTextColor = IM_COL32(238, 242, 248, 255);
const ImU32 kMutedColor = IM_COL32(150, 163, 184, 255);
const ImU32 kErrorColor = IM_COL32(255, 120, 120, 255);
const ImU32 kAccentColor = IM_COL32(80, 170, 255, 255);
const ImU32 kPanelColor = IM_COL32(27, 35, 52, 255);
const ImU32 kPanelBorder = IM_COL32(52, 64, 86, 255);
const ImU32 kFocusFill = IM_COL32(46, 63, 92, 255);
const ImU32 kSelectedFill = IM_COL32(46, 110, 190, 255);

const Kind kKindOrder[3] = {Kind::Anime, Kind::Series, Kind::Movie};

const char *kLetterValues[27] = {"0-9", "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K",
                                 "L",   "M", "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W",
                                 "X",   "Y", "Z"};
const char *kLetterLabels[27] = {"#", "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K",
                                 "L", "M", "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W",
                                 "X", "Y", "Z"};

const char *kSectionLabels[4] = {"Beliebt", "A–Z", "Genre", "Suche"};

int kind_index(Kind k)
{
    for (int i = 0; i < 3; ++i) {
        if (kKindOrder[i] == k)
            return i;
    }
    return 0;
}

int clamp_int(int v, int lo, int hi)
{
    if (hi < lo)
        return lo;
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

size_t utf8_char_len(unsigned char c)
{
    if (c < 0x80)
        return 1;
    if ((c & 0xE0) == 0xC0)
        return 2;
    if ((c & 0xF0) == 0xE0)
        return 3;
    if ((c & 0xF8) == 0xF0)
        return 4;
    return 1;
}

float text_width(const std::string &text, float size)
{
    if (text.empty())
        return 0.0f;
    return ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str()).x;
}

std::string truncate_text(const std::string &text, float size, float max_width)
{
    if (text_width(text, size) <= max_width)
        return text;
    const std::string ell = "…";
    float ell_w = text_width(ell, size);
    if (max_width <= ell_w)
        return ell;
    std::string out;
    size_t i = 0;
    while (i < text.size()) {
        size_t len = utf8_char_len(static_cast<unsigned char>(text[i]));
        if (i + len > text.size())
            break;
        std::string next = out + text.substr(i, len);
        if (text_width(next, size) + ell_w > max_width)
            break;
        out = next;
        i += len;
    }
    return out + ell;
}

std::vector<std::string> wrap_lines(const std::string &text, float size, float max_width,
                                    int max_lines)
{
    std::vector<std::string> lines;
    if (text.empty() || max_lines <= 0)
        return lines;
    std::string current;
    auto push_line = [&](const std::string &line) {
        if (!line.empty())
            lines.push_back(line);
    };
    auto flush = [&]() {
        if (!current.empty()) {
            push_line(current);
            current.clear();
        }
    };
    size_t i = 0;
    bool truncated = false;
    while (i < text.size()) {
        while (i < text.size() && text[i] == ' ')
            ++i;
        if (i >= text.size())
            break;
        if (text[i] == '\n') {
            flush();
            ++i;
            continue;
        }
        size_t j = i;
        while (j < text.size() && text[j] != ' ' && text[j] != '\n')
            ++j;
        std::string word = text.substr(i, j - i);
        i = j;
        if ((int)lines.size() >= max_lines) {
            truncated = true;
            break;
        }
        if (text_width(word, size) > max_width)
            word = truncate_text(word, size, max_width);
        std::string candidate = current.empty() ? word : current + " " + word;
        if (text_width(candidate, size) <= max_width) {
            current = candidate;
        } else {
            push_line(current);
            current = word;
            if ((int)lines.size() >= max_lines) {
                truncated = true;
                current.clear();
                break;
            }
        }
    }
    if ((int)lines.size() < max_lines && !current.empty())
        lines.push_back(current);
    if (truncated && !lines.empty()) {
        std::string &last = lines.back();
        while (!last.empty() && text_width(last + "…", size) > max_width) {
            size_t k = last.size() - 1;
            while (k > 0 && (static_cast<unsigned char>(last[k]) & 0xC0) == 0x80)
                --k;
            last.erase(k);
        }
        last += "…";
    }
    return lines;
}

void draw_paragraph(const std::string &text, float size, ImU32 color, float line_factor,
                    int max_lines)
{
    float avail = ImGui::GetContentRegionAvail().x;
    auto lines = wrap_lines(text, size, avail, max_lines);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 pos = ImGui::GetCursorScreenPos();
    float lh = size * line_factor;
    for (size_t i = 0; i < lines.size(); ++i)
        dl->AddText(ImGui::GetFont(), size, ImVec2(pos.x, pos.y + i * lh), color, lines[i].c_str());
    ImGui::Dummy(ImVec2(1.0f, std::max(1.0f, lines.size() * lh)));
}

void draw_waiting(const std::string &text, float s, float base)
{
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float avail = ImGui::GetContentRegionAvail().x;
    ImVec2 pos = ImGui::GetCursorScreenPos();
    float tw = text_width(text, base);
    dl->AddText(ImGui::GetFont(), base, ImVec2(pos.x + std::max(0.0f, (avail - tw) * 0.5f), pos.y + 10.0f * s),
                kMutedColor, text.c_str());
    ImGui::Dummy(ImVec2(1.0f, base * 2.2f));
}

void draw_section_label(const std::string &label, float fs, float s)
{
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 pos = ImGui::GetCursorScreenPos();
    dl->AddText(ImGui::GetFont(), fs, pos, IM_COL32(125, 180, 245, 255), label.c_str());
    ImGui::Dummy(ImVec2(1.0f, fs * 1.65f + 2.0f * s));
}

struct Flow {
    float start_x = 0.0f, x = 0.0f, y = 0.0f, max_x = 0.0f, h = 0.0f, gap = 0.0f;

    void begin(float height, float gap_) {
        ImVec2 local = ImGui::GetCursorPos();
        start_x = local.x;
        x = local.x;
        y = local.y;
        max_x = local.x + ImGui::GetContentRegionAvail().x;
        h = height;
        gap = gap_;
    }

    bool chip(int id, const std::string &label, bool selected, bool focused, float s,
              bool scroll, float base) {
        ImFont *font = ImGui::GetFont();
        ImVec2 ts = font->CalcTextSizeA(base, FLT_MAX, 0.0f, label.c_str());
        float w = ts.x + 32.0f * s;
        if (x + w > max_x && x > start_x) {
            x = start_x;
            y += h + gap;
        }
        ImGui::SetCursorPos(ImVec2(x, y));
        ImGui::PushID(id);
        ImVec2 pos = ImGui::GetCursorScreenPos();
        bool clicked = ImGui::InvisibleButton("chip", ImVec2(w, h));
        ImDrawList *dl = ImGui::GetWindowDrawList();
        ImVec2 p1(pos.x + w, pos.y + h);
        float rounding = std::min(h * 0.5f, 12.0f * s);
        ImU32 bg = selected ? kSelectedFill : (focused ? kFocusFill : kPanelColor);
        if (ImGui::IsItemHovered() && !selected && !focused)
            bg = IM_COL32(36, 47, 70, 255);
        dl->AddRectFilled(pos, p1, bg, rounding);
        if (focused)
            dl->AddRect(pos, p1, kAccentColor, rounding, 0, 2.5f * s);
        else
            dl->AddRect(pos, p1, kPanelBorder, rounding, 0, 1.0f * s);
        dl->AddText(font, base, ImVec2(pos.x + (w - ts.x) * 0.5f, pos.y + (h - ts.y) * 0.5f),
                    (selected || focused) ? IM_COL32(255, 255, 255, 255) : IM_COL32(222, 230, 242, 255),
                    label.c_str());
        if (focused && scroll)
            ImGui::SetScrollHereY(0.5f);
        ImGui::PopID();
        x += w + gap;
        return clicked;
    }

    void end(float s) { ImGui::SetCursorPos(ImVec2(start_x, y + h + 10.0f * s)); }
};

} // namespace

NovaApp::NovaApp(NovaRenderer &renderer_, NovaPlayer &player_, const std::string &argv0)
    : renderer(renderer_), player(player_), http(std::make_shared<HttpClient>()), images(renderer_)
{
    update_target = update_target_path(argv0.c_str());
    std::remove((update_target + ".new").c_str());
    load_rows();
    start_update_check();
}

NovaApp::~NovaApp()
{
    shutdown();
}

void NovaApp::shutdown()
{
    if (shutdown_done)
        return;
    shutdown_done = true;
    images.shutdown();
}

void NovaApp::tick()
{
    player.update();
    images.update();
}

// ---------------------------------------------------------------------------
// Update
// ---------------------------------------------------------------------------

void NovaApp::start_update_check()
{
    update_checking = true;
    update_check_task.reset();
    update_check_task.start([]() {
        auto h = std::make_shared<HttpClient>();
        return update_check(*h);
    });
}

void NovaApp::process_update_tasks()
{
    if (update_checking && update_check_task.done()) {
        update_checking = false;
        if (update_check_task.ok()) {
            UpdateRelease rel = update_check_task.take();
            if (version_is_newer(rel.tag, nova_current_version())) {
                update_available = true;
                update_release = std::move(rel);
            }
        }
        // Fehler bei der automatischen Pruefung bleiben still.
    }
    if (update_downloading && update_download_task.done()) {
        update_downloading = false;
        if (update_download_task.ok()) {
            update_download_task.take();
            update_installed = true;
            update_error.clear();
        } else {
            update_error = update_download_task.error();
        }
    }
}

void NovaApp::open_update()
{
    if (!update_available || screen == Screen::Player || screen == Screen::Update)
        return;
    update_shown_once = true;
    update_return_screen = screen;
    update_focus = 0;
    screen = Screen::Update;
    focus_changed = true;
}

void NovaApp::start_update_download()
{
    if (!update_available || update_downloading || update_installed)
        return;
    update_error.clear();
    update_downloading = true;
    update_progress = std::make_shared<UpdateProgress>();
    auto prog = update_progress;
    UpdateRelease rel = update_release;
    std::string target = update_target;
    update_download_task.reset();
    update_download_task.start([rel, target, prog]() -> long long {
        auto h = std::make_shared<HttpClient>();
        return update_download_and_install(
            *h, rel, target, [prog](long long done, long long total) {
                prog->done.store(done);
                prog->total.store(total);
            });
    });
}

// ---------------------------------------------------------------------------
// Startseite: Laden
// ---------------------------------------------------------------------------

void NovaApp::load_rows()
{
    rows_loading = true;
    rows_error.clear();
    popular_more_task.reset();
    popular_more_loading = false;
    popular_more_error.clear();
    popular_has_more = false;
    popular_page = 1;
    Kind k = kind;
    auto h = http;
    rows_task.reset();
    rows_task.start([h, k]() { return source_popular_rows(*h, k); });
}

void NovaApp::load_popular_more()
{
    if (rows.empty() || rows_error.size() > 0 || row_selected >= (int)rows.size() || popular_more_loading)
        return;
    const PopularRow &row = rows[row_selected];
    if (row.more_url.empty())
        return;
    popular_more_loading = true;
    popular_more_error.clear();
    std::string url = row.more_url;
    int page = popular_page + 1;
    Kind k = kind;
    auto h = http;
    popular_more_task.reset();
    popular_more_task.start([h, k, url, page]() {
        PopularRow tmp;
        tmp.more_url = url;
        return source_popular_page(*h, k, tmp, page);
    });
}

void NovaApp::load_genres()
{
    genres_loading = true;
    genres_error.clear();
    Kind k = kind;
    auto h = http;
    genres_task.reset();
    genres_task.start([h, k]() { return source_genres(*h, k); });
}

void NovaApp::load_search()
{
    if (query.empty())
        return;
    search_loading = true;
    search_error.clear();
    search_cards.clear();
    grid_focus = 0;
    Kind k = kind;
    std::string q = query;
    auto h = http;
    search_task.reset();
    search_task.start([h, k, q]() {
        auto cards = source_search(*h, k, q);
        return search_rank(std::move(cards), q);
    });
}

void NovaApp::load_list(const std::string &context, int page)
{
    list_loading = true;
    list_error.clear();
    list_pending_context = context;
    list_pending_page = page;
    list_retry_context = context;
    list_retry_page = page;
    list_is_loading_more = page > 1;
    list_kind = kind;
    Kind k = kind;
    std::string ctx = context;
    auto h = http;
    list_task.reset();
    list_task.start([h, k, ctx, page]() -> std::vector<Card> {
        if (ctx.rfind("letter:", 0) == 0)
            return source_by_letter(*h, k, ctx.substr(7), page);
        return source_by_genre(*h, k, ctx.substr(6), page);
    });
}

void NovaApp::ensure_list_context(const std::string &context)
{
    if (context.empty() || list_context_loaded == context)
        return;
    list_context_loaded = context;
    list_cards.clear();
    list_page = 1;
    list_has_more = false;
    list_error.clear();
    grid_focus = 0;
    load_list(context, 1);
}

std::string NovaApp::home_list_context() const
{
    if (section == Section::Alphabet)
        return "letter:" + letter;
    if (section == Section::Genre && !genre_selected.empty())
        return "genre:" + genre_selected;
    return {};
}

void NovaApp::switch_kind(Kind next)
{
    if (next == kind)
        return;
    kind = next;
    section = Section::Popular;
    section_focus = 0;
    zone = 0;
    ctrl_focus = 0;
    grid_focus = 0;
    focus_changed = true;

    rows.clear();
    rows_task.reset();
    rows_loading = false;
    rows_error.clear();
    popular_more_task.reset();
    popular_more_loading = false;
    popular_more_error.clear();
    popular_has_more = false;
    popular_page = 1;

    letter = "A";
    genres.clear();
    genres_task.reset();
    genres_loading = false;
    genres_error.clear();
    genre_selected.clear();

    list_task.reset();
    list_loading = false;
    list_error.clear();
    list_cards.clear();
    list_page = 1;
    list_has_more = false;
    list_context_loaded.clear();

    query.clear();
    search_task.reset();
    search_loading = false;
    search_error.clear();
    search_cards.clear();

    load_rows();
}

void NovaApp::switch_section(Section next)
{
    if (next == section)
        return;
    section = next;
    section_focus = (int)next;
    zone = 2;
    grid_focus = 0;
    focus_changed = true;
    if (next == Section::Popular) {
        ctrl_focus = clamp_int(row_selected, 0, std::max(0, (int)rows.size() - 1));
        if (rows.empty() && rows_error.empty() && !rows_loading)
            load_rows();
    } else if (next == Section::Alphabet) {
        int idx = 0;
        for (int i = 0; i < 27; ++i) {
            if (letter == kLetterValues[i]) {
                idx = i;
                break;
            }
        }
        ctrl_focus = idx;
        ensure_list_context("letter:" + letter);
    } else if (next == Section::Genre) {
        if (genres.empty() && genres_error.empty() && !genres_loading)
            load_genres();
        ctrl_focus = 0;
        for (int i = 0; i < (int)genres.size(); ++i) {
            if (genres[i].slug == genre_selected) {
                ctrl_focus = i;
                break;
            }
        }
        if (!genre_selected.empty())
            ensure_list_context("genre:" + genre_selected);
    } else {
        ctrl_focus = 0;
    }
}

void NovaApp::select_row(int index)
{
    if (index < 0 || index >= (int)rows.size() || index == row_selected)
        return;
    row_selected = index;
    grid_focus = 0;
    popular_page = 1;
    popular_more_task.reset();
    popular_more_loading = false;
    popular_more_error.clear();
    popular_has_more = !rows[index].more_url.empty();
}

void NovaApp::select_letter(int index)
{
    if (index < 0 || index > 26)
        return;
    letter = kLetterValues[index];
    ctrl_focus = index;
    ensure_list_context("letter:" + letter);
}

void NovaApp::select_genre(int index)
{
    if (index < 0 || index >= (int)genres.size())
        return;
    ctrl_focus = index;
    std::string slug = genres[index].slug;
    if (slug == genre_selected && list_context_loaded == "genre:" + slug && !list_cards.empty() &&
        list_error.empty())
        return;
    genre_selected = slug;
    list_context_loaded.clear();
    ensure_list_context("genre:" + genre_selected);
}

void NovaApp::trigger_search()
{
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0)))
        return;
    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetHeaderText(&kbd, "Suche");
    swkbdConfigSetGuideText(&kbd, "Titel eingeben");
    swkbdConfigSetInitialText(&kbd, query.c_str());
    char out[256] = {0};
    Result rc = swkbdShow(&kbd, out, sizeof(out));
    swkbdClose(&kbd);
    if (R_FAILED(rc))
        return;
    std::string q = trim_str(out);
    if (q.empty())
        return;
    query = q;
    load_search();
}

void NovaApp::process_home_tasks()
{
    if (rows_loading && rows_task.done()) {
        rows_loading = false;
        if (rows_task.ok()) {
            rows = rows_task.take();
            row_selected = 0;
            popular_page = 1;
            grid_focus = 0;
            popular_has_more = !rows.empty() && !rows[0].more_url.empty();
        } else {
            rows_error = rows_task.error();
        }
    }
    if (popular_more_loading && popular_more_task.done()) {
        popular_more_loading = false;
        if (popular_more_task.ok()) {
            auto next = popular_more_task.take();
            if (!rows.empty() && row_selected < (int)rows.size()) {
                auto &dest = rows[row_selected].cards;
                int added = 0;
                for (auto &c : next) {
                    bool seen = false;
                    for (const auto &x : dest) {
                        if (x.url == c.url) {
                            seen = true;
                            break;
                        }
                    }
                    if (!seen) {
                        dest.push_back(c);
                        ++added;
                    }
                }
                if (added == 0)
                    popular_has_more = false;
                else {
                    popular_page++;
                    popular_has_more = true;
                }
            }
        } else {
            popular_more_error = popular_more_task.error();
        }
    }
    if (genres_loading && genres_task.done()) {
        genres_loading = false;
        if (genres_task.ok())
            genres = genres_task.take();
        else
            genres_error = genres_task.error();
    }
    if (list_loading && list_task.done()) {
        list_loading = false;
        if (list_task.ok()) {
            auto next = list_task.take();
            if (list_pending_page <= 1) {
                list_cards = std::move(next);
                list_page = 1;
                list_has_more = !list_cards.empty();
                grid_focus = 0;
            } else {
                int added = 0;
                for (auto &c : next) {
                    bool seen = false;
                    for (const auto &x : list_cards) {
                        if (x.url == c.url) {
                            seen = true;
                            break;
                        }
                    }
                    if (!seen) {
                        list_cards.push_back(c);
                        ++added;
                    }
                }
                if (added == 0)
                    list_has_more = false;
                else {
                    list_page = list_pending_page;
                    list_has_more = !next.empty();
                }
            }
        } else {
            list_error = list_task.error();
        }
    }
    if (search_loading && search_task.done()) {
        search_loading = false;
        if (search_task.ok()) {
            search_cards = search_task.take();
            grid_focus = 0;
        } else {
            search_error = search_task.error();
        }
    }
}

// ---------------------------------------------------------------------------
// Startseite: Zeichnen
// ---------------------------------------------------------------------------

void NovaApp::top_bar(const std::string &title, const std::string &hint, float s, float base)
{
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 pos = ImGui::GetCursorScreenPos();
    float avail = ImGui::GetContentRegionAvail().x;
    float h1 = base * 1.55f;
    std::string shown = truncate_text(title.empty() ? std::string("NOVA") : title, h1, avail * 0.62f);
    dl->AddText(ImGui::GetFont(), h1, ImVec2(pos.x, pos.y), kTextColor, shown.c_str());
    float small = base * 0.8f;
    float hw = text_width(hint, small);
    dl->AddText(ImGui::GetFont(), small, ImVec2(pos.x + avail - hw, pos.y + (h1 - small) * 0.55f),
                kMutedColor, hint.c_str());
    ImGui::Dummy(ImVec2(avail, h1 * 1.12f));
    ImDrawList *dl2 = ImGui::GetWindowDrawList();
    ImVec2 sep = ImGui::GetCursorScreenPos();
    dl2->AddLine(ImVec2(sep.x, sep.y), ImVec2(sep.x + avail, sep.y), IM_COL32(44, 54, 74, 255), 1.5f * s);
    ImGui::Dummy(ImVec2(avail, 8.0f * s));
}

bool NovaApp::centered_button(const char *id, const std::string &label, bool focused, bool scroll,
                              float s, float base)
{
    ImFont *font = ImGui::GetFont();
    ImVec2 ts = font->CalcTextSizeA(base, FLT_MAX, 0.0f, label.c_str());
    float w = ts.x + 56.0f * s;
    float h = base * 2.3f;
    float avail = ImGui::GetContentRegionAvail().x;
    ImVec2 local = ImGui::GetCursorPos();
    if (avail > w)
        ImGui::SetCursorPos(ImVec2(local.x + (avail - w) * 0.5f, local.y));
    ImGui::PushID(id);
    ImVec2 pos = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton("button", ImVec2(w, h));
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 p1(pos.x + w, pos.y + h);
    float rounding = std::min(h * 0.5f, 12.0f * s);
    ImU32 bg = focused ? kFocusFill : kPanelColor;
    if (ImGui::IsItemHovered() && !focused)
        bg = IM_COL32(36, 47, 70, 255);
    dl->AddRectFilled(pos, p1, bg, rounding);
    if (focused)
        dl->AddRect(pos, p1, kAccentColor, rounding, 0, 2.5f * s);
    else
        dl->AddRect(pos, p1, kPanelBorder, rounding, 0, 1.0f * s);
    dl->AddText(font, base, ImVec2(pos.x + (w - ts.x) * 0.5f, pos.y + (h - ts.y) * 0.5f),
                focused ? IM_COL32(255, 255, 255, 255) : IM_COL32(222, 230, 242, 255), label.c_str());
    if (focused && scroll)
        ImGui::SetScrollHereY(0.5f);
    ImGui::PopID();
    return clicked;
}

void NovaApp::draw_poster(const std::string &url, ImVec2 pos, ImVec2 size, float s)
{
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 p1(pos.x + size.x, pos.y + size.y);
    dl->AddRectFilled(pos, p1, IM_COL32(28, 34, 48, 255), 12.0f * s);
    const Texture *tex = images.get(url);
    if (tex && tex->width > 0 && tex->height > 0) {
        float tex_aspect = (float)tex->width / (float)tex->height;
        float box_aspect = size.x / size.y;
        ImVec2 uv0(0.0f, 0.0f), uv1(1.0f, 1.0f);
        if (tex_aspect > box_aspect) {
            float sw = box_aspect / tex_aspect;
            uv0.x = (1.0f - sw) * 0.5f;
            uv1.x = uv0.x + sw;
        } else {
            float sh = tex_aspect / box_aspect;
            uv0.y = (1.0f - sh) * 0.5f;
            uv1.y = uv0.y + sh;
        }
        dl->AddImage((ImTextureID)(intptr_t)tex->id, pos, p1, uv0, uv1, IM_COL32_WHITE);
    } else {
        const char *ph = "NOVA";
        float fs = ImGui::GetFontSize() * 0.9f;
        float tw = text_width(ph, fs);
        dl->AddText(ImGui::GetFont(), fs,
                    ImVec2(pos.x + (size.x - tw) * 0.5f, pos.y + (size.y - fs) * 0.5f),
                    IM_COL32(78, 92, 118, 255), ph);
    }
    dl->AddRect(pos, p1, IM_COL32(48, 60, 82, 255), 12.0f * s, 0, 1.5f * s);
}

int NovaApp::draw_grid(const std::vector<Card> &cards, int focus_index, bool focus_active,
                       const Input &in, float s, float base, int cols)
{
    (void)in;
    if (cards.empty())
        return -1;
    int activated = -1;
    float gap = 14.0f * s;
    float avail_w = ImGui::GetContentRegionAvail().x;
    if (cols < 1)
        cols = 1;
    float card_w = (avail_w - gap * (cols - 1)) / cols;
    if (card_w < 40.0f * s)
        card_w = 40.0f * s;
    float poster_h = card_w * 1.42f;
    float title_fs = base * 0.92f;
    float title_lh = title_fs * 1.22f;
    float card_h = poster_h + title_lh * 2.0f + 8.0f * s;

    int count = (int)cards.size();
    int lo = std::max(0, focus_index - cols);
    int hi = std::min(count, focus_index + cols * 3);
    std::vector<std::string> urls;
    for (int i = lo; i < hi; ++i) {
        if (!cards[i].poster.empty())
            urls.push_back(cards[i].poster);
    }
    images.prefetch(urls);

    ImVec2 start = ImGui::GetCursorPos();
    float origin_x = start.x;
    float origin_y = start.y;
    ImDrawList *dl = ImGui::GetWindowDrawList();

    for (int i = 0; i < count; ++i) {
        int col = i % cols;
        int row = i / cols;
        ImGui::SetCursorPos(ImVec2(origin_x + col * (card_w + gap), origin_y + row * (card_h + gap)));
        ImGui::PushID(2000 + i);
        bool clicked = ImGui::InvisibleButton("card", ImVec2(card_w, card_h));
        bool focused = focus_active && focus_index == i;
        bool hovered = ImGui::IsItemHovered();
        ImVec2 pmin = ImGui::GetItemRectMin();
        ImVec2 pmax = ImGui::GetItemRectMax();
        ImVec2 poster_min(pmin.x, pmin.y);
        ImVec2 poster_max(pmin.x + card_w, pmin.y + poster_h);

        dl->AddRectFilled(poster_min, poster_max, IM_COL32(28, 34, 48, 255), 10.0f * s);
        const Texture *tex = images.get(cards[i].poster);
        if (tex && tex->width > 0 && tex->height > 0) {
            float tex_aspect = (float)tex->width / (float)tex->height;
            float box_aspect = card_w / poster_h;
            ImVec2 uv0(0.0f, 0.0f), uv1(1.0f, 1.0f);
            if (tex_aspect > box_aspect) {
                float sw = box_aspect / tex_aspect;
                uv0.x = (1.0f - sw) * 0.5f;
                uv1.x = uv0.x + sw;
            } else {
                float sh = tex_aspect / box_aspect;
                uv0.y = (1.0f - sh) * 0.5f;
                uv1.y = uv0.y + sh;
            }
            dl->AddImage((ImTextureID)(intptr_t)tex->id, poster_min, poster_max, uv0, uv1,
                         IM_COL32_WHITE);
        } else {
            const char *ph = "NOVA";
            float ph_fs = base * 0.85f;
            float tw = text_width(ph, ph_fs);
            dl->AddText(ImGui::GetFont(), ph_fs,
                        ImVec2(poster_min.x + (card_w - tw) * 0.5f,
                               poster_min.y + (poster_h - ph_fs) * 0.5f),
                        IM_COL32(78, 92, 118, 255), ph);
        }
        if (!cards[i].note.empty()) {
            float nfs = base * 0.75f;
            std::string nt = truncate_text(cards[i].note, nfs, card_w - 16.0f * s);
            float nw = text_width(nt, nfs);
            ImVec2 bmin(poster_min.x + 6.0f * s, poster_max.y - nfs - 14.0f * s);
            ImVec2 bmax(bmin.x + nw + 12.0f * s, poster_max.y - 4.0f * s);
            dl->AddRectFilled(bmin, bmax, IM_COL32(10, 14, 22, 210), 6.0f * s);
            dl->AddText(ImGui::GetFont(), nfs, ImVec2(bmin.x + 6.0f * s, bmin.y + 3.0f * s),
                        IM_COL32(235, 240, 248, 255), nt.c_str());
        }
        auto title_lines = wrap_lines(cards[i].title, title_fs, card_w, 2);
        for (size_t li = 0; li < title_lines.size(); ++li) {
            dl->AddText(ImGui::GetFont(), title_fs,
                        ImVec2(pmin.x, poster_max.y + 4.0f * s + li * title_lh),
                        focused ? IM_COL32(255, 255, 255, 255) : IM_COL32(224, 231, 242, 255),
                        title_lines[li].c_str());
        }
        if (focused) {
            dl->AddRect(ImVec2(pmin.x - 4.0f * s, pmin.y - 4.0f * s),
                        ImVec2(pmax.x + 4.0f * s, pmax.y + 4.0f * s), kAccentColor, 13.0f * s, 0,
                        3.0f * s);
            if (focus_changed)
                ImGui::SetScrollHereY(0.5f);
        } else if (hovered) {
            dl->AddRect(poster_min, poster_max, IM_COL32(110, 130, 165, 255), 10.0f * s, 0,
                        2.0f * s);
        }
        if (clicked)
            activated = i;
        ImGui::PopID();
    }
    int rows = (count + cols - 1) / cols;
    ImGui::SetCursorPos(ImVec2(origin_x, origin_y + rows * (card_h + gap) + 6.0f * s));
    return activated;
}

void NovaApp::draw_home(const Input &in, float s, float base)
{
    process_home_tasks();

    // Steuerleiste
    int ctrl_count = 0;
    if (section == Section::Popular) {
        if (!rows_error.empty() && !rows_loading)
            ctrl_count = 1;
        else if (rows.size() > 1)
            ctrl_count = (int)rows.size();
    } else if (section == Section::Alphabet) {
        ctrl_count = 27;
    } else if (section == Section::Genre) {
        if (!genres_error.empty() && genres.empty() && !genres_loading)
            ctrl_count = 1;
        else
            ctrl_count = (int)genres.size();
    } else {
        ctrl_count = 1;
    }

    // Kartenliste
    const std::vector<Card> *grid_cards = nullptr;
    bool grid_retry = false;
    bool grid_more = false;
    if (section == Section::Popular) {
        if (!rows.empty() && row_selected < (int)rows.size()) {
            grid_cards = &rows[row_selected].cards;
            grid_more = popular_has_more || popular_more_loading || !popular_more_error.empty();
        }
    } else if (section == Section::Alphabet || section == Section::Genre) {
        bool has_ctx = section == Section::Alphabet || !genre_selected.empty();
        if (has_ctx) {
            if (!list_error.empty() && list_cards.empty() && !list_loading) {
                grid_retry = true;
            } else {
                grid_cards = &list_cards;
                grid_more = list_has_more || (list_loading && list_page > 1) || !list_error.empty();
            }
        }
    } else {
        if (!query.empty()) {
            if (!search_error.empty() && !search_loading) {
                grid_retry = true;
            } else {
                grid_cards = &search_cards;
            }
        }
    }

    int cards_count = grid_cards ? (int)grid_cards->size() : 0;
    int special_pos = grid_retry ? 0 : cards_count;
    int grid_count = grid_retry ? 1 : (cards_count + ((grid_cards && grid_more) ? 1 : 0));

    int cols = 6;
    {
        float avail_w = ImGui::GetIO().DisplaySize.x - 64.0f;
        float target = 178.0f * s;
        float gap = 14.0f * s;
        cols = (int)((avail_w + gap) / (target + gap));
        cols = clamp_int(cols, 3, 7);
    }

    // Navigation
    int old_kind = kind_focus;
    int old_section = section_focus;
    int old_ctrl = ctrl_focus;
    if (in.up || in.down || in.left || in.right) {
        focus_changed = true;
        if (zone == 0) {
            if (in.left)
                kind_focus = clamp_int(kind_focus - 1, 0, 2);
            if (in.right)
                kind_focus = clamp_int(kind_focus + 1, 0, 2);
            if (in.down)
                zone = 1;
        } else if (zone == 1) {
            if (in.left)
                section_focus = clamp_int(section_focus - 1, 0, 3);
            if (in.right)
                section_focus = clamp_int(section_focus + 1, 0, 3);
            if (in.up)
                zone = 0;
            if (in.down)
                zone = 2;
        } else if (zone == 2) {
            if (ctrl_count > 0) {
                if (in.left)
                    ctrl_focus = clamp_int(ctrl_focus - 1, 0, ctrl_count - 1);
                if (in.right)
                    ctrl_focus = clamp_int(ctrl_focus + 1, 0, ctrl_count - 1);
            } else {
                ctrl_focus = 0;
            }
            if (in.up)
                zone = 1;
            if (in.down && grid_count > 0) {
                zone = 3;
                grid_focus = clamp_int(grid_focus, 0, grid_count - 1);
            }
        } else if (zone == 3) {
            if (grid_retry) {
                if (in.up || in.left)
                    zone = ctrl_count > 0 ? 2 : 1;
            } else {
                if (in.left) {
                    if (grid_more && grid_focus == special_pos && cards_count > 0)
                        grid_focus = cards_count - 1;
                    else if (grid_focus % cols > 0)
                        grid_focus--;
                } else if (in.right) {
                    if (grid_focus < cards_count - 1)
                        grid_focus++;
                    else if (grid_focus == cards_count - 1 && grid_more)
                        grid_focus = special_pos;
                } else if (in.down) {
                    if (!(grid_more && grid_focus == special_pos)) {
                        int next = grid_focus + cols;
                        if (next < cards_count)
                            grid_focus = next;
                        else if (grid_more)
                            grid_focus = special_pos;
                    }
                } else if (in.up) {
                    if (grid_more && grid_focus == special_pos) {
                        grid_focus = cards_count > 0 ? cards_count - 1 : 0;
                        if (cards_count == 0)
                            zone = ctrl_count > 0 ? 2 : 1;
                    } else if (grid_focus >= cols) {
                        grid_focus -= cols;
                    } else {
                        zone = ctrl_count > 0 ? 2 : 1;
                    }
                }
                grid_focus = clamp_int(grid_focus, 0, std::max(0, grid_count - 1));
            }
        }
    }

    if (kind_focus != old_kind) {
        kind_focus = clamp_int(kind_focus, 0, 2);
        switch_kind(kKindOrder[kind_focus]);
        return;
    }
    if (section_focus != old_section) {
        section_focus = clamp_int(section_focus, 0, 3);
        switch_section((Section)section_focus);
        return;
    }
    if (zone == 2 && ctrl_focus != old_ctrl) {
        if (section == Section::Alphabet) {
            select_letter(ctrl_focus);
        } else if (section == Section::Genre && !genres.empty() && ctrl_focus < (int)genres.size()) {
            select_genre(ctrl_focus);
        } else if (section == Section::Popular && rows.size() > 1 && rows_error.empty()) {
            select_row(ctrl_focus);
        }
    }

    if (in.accept) {
        if (zone == 2) {
            if (section == Section::Popular) {
                if (ctrl_count == 1 && !rows_error.empty() && !rows_loading)
                    load_rows();
            } else if (section == Section::Genre) {
                if (!genres.empty() && ctrl_focus < (int)genres.size())
                    select_genre(ctrl_focus);
                else if (ctrl_count == 1 && genres.empty() && !genres_error.empty())
                    load_genres();
            } else if (section == Section::Search) {
                trigger_search();
            }
        } else if (zone == 3 && grid_count > 0) {
            if (grid_retry) {
                if (section == Section::Popular)
                    load_rows();
                else if (section == Section::Search)
                    load_search();
                else
                    load_list(list_retry_context, list_retry_page);
            } else if (grid_more && grid_focus == special_pos) {
                if (section == Section::Popular)
                    load_popular_more();
                else if (!list_error.empty())
                    load_list(list_retry_context, list_retry_page);
                else
                    load_list(home_list_context(), list_page + 1);
            } else if (grid_cards && grid_focus < cards_count) {
                open_card((*grid_cards)[grid_focus]);
            }
        }
    }

    std::string home_hint = "A: Öffnen  ·  D-Pad: Navigieren  ·  +: Beenden";
    if (update_available)
        home_hint = "A: Öffnen  ·  -: Update " + update_release.tag + "  ·  +: Beenden";
    top_bar("NOVA", home_hint, s, base);

    ImGui::BeginChild("##home_content", ImVec2(0.0f, 0.0f), false);
    if (section == Section::Alphabet && list_context_loaded.empty())
        ensure_list_context("letter:" + letter);

    int pending_kind = -1;
    int pending_section = -1;

    // Katalog-Wahl
    {
        Flow flow;
        flow.begin(base * 2.2f, base * 0.55f);
        for (int i = 0; i < 3; ++i) {
            bool sel = kind_index(kind) == i;
            bool foc = zone == 0 && kind_focus == i;
            if (flow.chip(100 + i, kind_label(kKindOrder[i]), sel, foc, s, focus_changed, base))
                pending_kind = i;
        }
        flow.end(s);
    }
    // Bereichs-Wahl
    {
        Flow flow;
        flow.begin(base * 2.05f, base * 0.5f);
        for (int i = 0; i < 4; ++i) {
            bool sel = (int)section == i;
            bool foc = zone == 1 && section_focus == i;
            if (flow.chip(150 + i, kSectionLabels[i], sel, foc, s, focus_changed, base))
                pending_section = i;
        }
        flow.end(s);
    }

    auto draw_list_area = [&](const char *id) {
        if (list_loading && list_cards.empty()) {
            draw_waiting("Lade …", s, base);
            return;
        }
        if (!list_error.empty() && list_cards.empty()) {
            draw_paragraph(list_error, base, kErrorColor, 1.3f, 3);
            ImGui::Dummy(ImVec2(1.0f, 8.0f * s));
            if (centered_button(id, "Nochmal versuchen", zone == 3 && grid_focus == 0, focus_changed, s,
                                base))
                load_list(list_retry_context, list_retry_page);
            return;
        }
        if (list_cards.empty()) {
            draw_paragraph("Nichts gefunden.", base, kMutedColor, 1.3f, 2);
            return;
        }
        int activated = draw_grid(list_cards, grid_focus, zone == 3, in, s, base, cols);
        if (activated >= 0)
            open_card(list_cards[activated]);
        if (list_loading) {
            ImGui::Dummy(ImVec2(1.0f, 6.0f * s));
            draw_paragraph("Lade mehr …", base, kMutedColor, 1.3f, 1);
        } else if (list_has_more || !list_error.empty()) {
            ImGui::Dummy(ImVec2(1.0f, 6.0f * s));
            std::string label = !list_error.empty() ? "Nochmal versuchen" : "Mehr laden";
            bool foc = zone == 3 && grid_focus == cards_count;
            if (centered_button("list_more", label, foc, focus_changed, s, base)) {
                if (!list_error.empty())
                    load_list(list_retry_context, list_retry_page);
                else
                    load_list(home_list_context(), list_page + 1);
            }
            if (!list_error.empty()) {
                ImGui::Dummy(ImVec2(1.0f, 4.0f * s));
                draw_paragraph(list_error, base * 0.9f, kErrorColor, 1.3f, 2);
            }
        }
    };

    if (section == Section::Popular) {
        if (rows_loading) {
            draw_waiting(std::string("Lade beliebte ") + kind_label(kind) + " …", s, base);
        } else if (!rows_error.empty()) {
            ImGui::Dummy(ImVec2(1.0f, 10.0f * s));
            draw_paragraph(rows_error, base, kErrorColor, 1.3f, 3);
            ImGui::Dummy(ImVec2(1.0f, 8.0f * s));
            if (centered_button("rows_retry", "Nochmal versuchen", zone == 2 && ctrl_focus == 0,
                                focus_changed, s, base))
                load_rows();
        } else if (rows.empty()) {
            draw_paragraph("Nichts gefunden.", base, kMutedColor, 1.3f, 2);
        } else {
            if (rows.size() > 1) {
                Flow flow;
                flow.begin(base * 2.05f, base * 0.5f);
                for (int i = 0; i < (int)rows.size(); ++i) {
                    bool sel = i == row_selected;
                    bool foc = zone == 2 && ctrl_focus == i;
                    if (flow.chip(200 + i, rows[i].name, sel, foc, s, focus_changed, base)) {
                        ctrl_focus = i;
                        select_row(i);
                    }
                }
                flow.end(s);
            }
            if (grid_cards) {
                int activated = draw_grid(*grid_cards, grid_focus, zone == 3, in, s, base, cols);
                if (activated >= 0 && activated < (int)grid_cards->size())
                    open_card((*grid_cards)[activated]);
                if (popular_more_loading) {
                    ImGui::Dummy(ImVec2(1.0f, 6.0f * s));
                    draw_paragraph("Lade mehr …", base, kMutedColor, 1.3f, 1);
                } else if (grid_more) {
                    ImGui::Dummy(ImVec2(1.0f, 6.0f * s));
                    std::string label = !popular_more_error.empty() ? "Nochmal versuchen" : "Mehr laden";
                    bool foc = zone == 3 && grid_focus == cards_count;
                    if (centered_button("popular_more", label, foc, focus_changed, s, base))
                        load_popular_more();
                    if (!popular_more_error.empty()) {
                        ImGui::Dummy(ImVec2(1.0f, 4.0f * s));
                        draw_paragraph(popular_more_error, base * 0.9f, kErrorColor, 1.3f, 2);
                    }
                }
            }
        }
    } else if (section == Section::Alphabet) {
        Flow flow;
        flow.begin(base * 2.05f, base * 0.5f);
        for (int i = 0; i < 27; ++i) {
            bool sel = letter == kLetterValues[i];
            bool foc = zone == 2 && ctrl_focus == i;
            if (flow.chip(300 + i, kLetterLabels[i], sel, foc, s, focus_changed, base))
                select_letter(i);
        }
        flow.end(s);
        draw_list_area("letter_retry");
    } else if (section == Section::Genre) {
        if (genres_loading) {
            draw_waiting("Lade Genres …", s, base);
        } else if (genres.empty() && !genres_error.empty()) {
            draw_paragraph(genres_error, base, kErrorColor, 1.3f, 3);
            ImGui::Dummy(ImVec2(1.0f, 8.0f * s));
            if (centered_button("genres_retry", "Nochmal versuchen", zone == 2 && ctrl_focus == 0,
                                focus_changed, s, base))
                load_genres();
        } else if (genres.empty()) {
            draw_paragraph("Keine Genres gefunden.", base, kMutedColor, 1.3f, 2);
        } else {
            Flow flow;
            flow.begin(base * 2.05f, base * 0.5f);
            for (int i = 0; i < (int)genres.size(); ++i) {
                bool sel = genres[i].slug == genre_selected;
                bool foc = zone == 2 && ctrl_focus == i;
                if (flow.chip(400 + i, genres[i].name, sel, foc, s, focus_changed, base))
                    select_genre(i);
            }
            flow.end(s);
            if (genre_selected.empty())
                draw_paragraph("Wähle ein Genre.", base, kMutedColor, 1.3f, 2);
            else
                draw_list_area("genre_retry");
        }
    } else {
        bool foc = zone == 2 && ctrl_focus == 0;
        if (centered_button("search_btn", query.empty() ? "Suchen …" : "Suche ändern …", foc,
                            focus_changed, s, base))
            trigger_search();
        if (!query.empty()) {
            ImGui::Dummy(ImVec2(1.0f, 4.0f * s));
            draw_paragraph("Suche: " + query, base, kTextColor, 1.3f, 1);
            if (search_loading) {
                draw_waiting("Suche läuft …", s, base);
            } else if (!search_error.empty()) {
                draw_paragraph(search_error, base, kErrorColor, 1.3f, 3);
                ImGui::Dummy(ImVec2(1.0f, 8.0f * s));
                if (centered_button("search_retry", "Nochmal versuchen",
                                    zone == 3 && grid_focus == 0, focus_changed, s, base))
                    load_search();
            } else if (search_cards.empty()) {
                draw_paragraph("Nichts gefunden.", base, kMutedColor, 1.3f, 2);
            } else {
                int activated = draw_grid(search_cards, grid_focus, zone == 3, in, s, base, cols);
                if (activated >= 0)
                    open_card(search_cards[activated]);
            }
        }
    }

    ImGui::EndChild();

    if (pending_kind >= 0) {
        kind_focus = pending_kind;
        switch_kind(kKindOrder[pending_kind]);
    } else if (pending_section >= 0) {
        section_focus = pending_section;
        switch_section((Section)pending_section);
    }
}

// ---------------------------------------------------------------------------
// Details
// ---------------------------------------------------------------------------

void NovaApp::open_card(const Card &card)
{
    detail_kind = card.kind;
    detail_url = card.url;
    screen = Screen::Detail;
    details = Details{};
    details_loading = false;
    details_error.clear();
    details_task.reset();
    episodes.clear();
    episodes_error.clear();
    episodes_loading = false;
    episodes_task.reset();
    season_selected = 0;
    season_focus = 0;
    ep_focus = 0;
    detail_zone = 0;
    episodes_reset_scroll = true;
    focus_changed = true;
    load_details();
}

void NovaApp::load_details()
{
    details_loading = true;
    details_error.clear();
    Kind k = detail_kind;
    std::string url = detail_url;
    auto h = http;
    details_task.reset();
    details_task.start([h, k, url]() { return source_details(*h, k, url); });
}

void NovaApp::load_episodes(int season_index)
{
    if (season_index < 0 || season_index >= (int)details.seasons.size())
        return;
    season_selected = season_index;
    episodes_loading = true;
    episodes_error.clear();
    episodes.clear();
    Kind k = detail_kind;
    std::string url = details.seasons[season_index].url;
    auto h = http;
    episodes_task.reset();
    episodes_task.start([h, k, url]() { return source_episodes(*h, k, url); });
}

void NovaApp::process_detail_tasks()
{
    if (details_loading && details_task.done()) {
        details_loading = false;
        if (details_task.ok()) {
            details = details_task.take();
            season_selected = 0;
            season_focus = 0;
            ep_focus = 0;
            detail_zone = 0;
            episodes.clear();
            episodes_error.clear();
            episodes_loading = false;
            episodes_task.reset();
            if (details.kind == Kind::Movie) {
                episodes = {Episode{details.title, details.url, 1, 0, true}};
                detail_zone = 1;
            } else if (!details.seasons.empty()) {
                load_episodes(0);
            }
        } else {
            details_error = details_task.error();
        }
    }
    if (episodes_loading && episodes_task.done()) {
        episodes_loading = false;
        if (episodes_task.ok())
            episodes = episodes_task.take();
        else
            episodes_error = episodes_task.error();
    }
}

bool NovaApp::list_row(const char *id_prefix, int index, const std::string &title,
                       const std::string &right_text, bool focused, bool scroll, float s,
                       float base)
{
    float avail = ImGui::GetContentRegionAvail().x;
    float h = base * 2.3f;
    ImGui::PushID(id_prefix);
    ImGui::PushID(index);
    ImVec2 pos = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton("row", ImVec2(avail, h));
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 p1(pos.x + avail, pos.y + h);
    float rounding = 10.0f * s;
    ImU32 bg = focused ? kFocusFill : kPanelColor;
    if (ImGui::IsItemHovered() && !focused)
        bg = IM_COL32(36, 47, 70, 255);
    dl->AddRectFilled(pos, p1, bg, rounding);
    if (focused)
        dl->AddRect(pos, p1, kAccentColor, rounding, 0, 2.5f * s);
    else
        dl->AddRect(pos, p1, kPanelBorder, rounding, 0, 1.0f * s);
    float fs = base * 0.98f;
    float rfs = base * 0.82f;
    float right_w = right_text.empty() ? 0.0f : text_width(right_text, rfs) + 12.0f * s;
    std::string shown = truncate_text(title, fs, avail - 28.0f * s - right_w);
    dl->AddText(ImGui::GetFont(), fs, ImVec2(pos.x + 14.0f * s, pos.y + (h - fs) * 0.5f), kTextColor,
                shown.c_str());
    if (!right_text.empty())
        dl->AddText(ImGui::GetFont(), rfs,
                    ImVec2(p1.x - 14.0f * s - text_width(right_text, rfs), pos.y + (h - rfs) * 0.5f),
                    kMutedColor, right_text.c_str());
    if (focused && scroll)
        ImGui::SetScrollHereY(0.5f);
    ImGui::PopID();
    ImGui::PopID();
    return clicked;
}

void NovaApp::draw_detail(const Input &in, float s, float base)
{
    process_detail_tasks();

    bool loaded = !details_loading && details_error.empty() && !details.title.empty();
    bool show_seasons = loaded && !details.seasons.empty() && !details.single;
    bool ep_retry = loaded && !episodes_error.empty() && !episodes_loading && !details.single;
    int ep_items = 0;
    if (loaded) {
        if (ep_retry)
            ep_items = 1;
        else if (!episodes_loading)
            ep_items = (int)episodes.size();
    }
    if (loaded && !show_seasons)
        detail_zone = 1;
    detail_zone = clamp_int(detail_zone, 0, 1);

    if (in.up || in.down || in.left || in.right) {
        focus_changed = true;
        if (loaded) {
            if (detail_zone == 0) {
                if (in.left)
                    season_focus = clamp_int(season_focus - 1, 0, (int)details.seasons.size() - 1);
                if (in.right)
                    season_focus = clamp_int(season_focus + 1, 0, (int)details.seasons.size() - 1);
                if (season_focus != season_selected) {
                    ep_focus = 0;
                    load_episodes(season_focus);
                }
                if (in.down && ep_items > 0) {
                    detail_zone = 1;
                    ep_focus = clamp_int(ep_focus, 0, ep_items - 1);
                }
            } else {
                if (in.up) {
                    if (ep_focus > 0)
                        ep_focus--;
                    else if (show_seasons) {
                        detail_zone = 0;
                        season_focus = season_selected;
                    }
                }
                if (in.down && ep_items > 0 && ep_focus + 1 < ep_items)
                    ep_focus++;
            }
            ep_focus = clamp_int(ep_focus, 0, std::max(0, ep_items - 1));
        }
    }

    if (in.accept) {
        if (!details_loading && !details_error.empty()) {
            load_details();
        } else if (loaded && detail_zone == 1) {
            if (ep_retry) {
                load_episodes(season_selected);
            } else if (!episodes_loading && ep_focus >= 0 && ep_focus < (int)episodes.size()) {
                open_hosters(ep_focus);
            }
        }
    }

    top_bar(loaded ? details.title : std::string("Details"),
            "A: Öffnen  ·  B: Zurück  ·  +: Beenden", s, base);

    ImGui::BeginChild("##detail_content", ImVec2(0.0f, 0.0f), false);
    if (episodes_reset_scroll) {
        ImGui::SetScrollY(0.0f);
        episodes_reset_scroll = false;
    }
    if (details_loading) {
        ImGui::Dummy(ImVec2(1.0f, 24.0f * s));
        draw_waiting("Lade Details …", s, base);
    } else if (!details_error.empty()) {
        ImGui::Dummy(ImVec2(1.0f, 16.0f * s));
        draw_paragraph(details_error, base, kErrorColor, 1.3f, 4);
        ImGui::Dummy(ImVec2(1.0f, 12.0f * s));
        if (centered_button("detail_retry", "Nochmal versuchen", true, focus_changed, s, base))
            load_details();
    } else {
        // Kopfbereich
        float avail_w = ImGui::GetContentRegionAvail().x;
        float poster_w = 210.0f * s;
        float poster_h = poster_w * 1.42f;
        ImVec2 origin = ImGui::GetCursorScreenPos();
        draw_poster(details.poster, origin, ImVec2(poster_w, poster_h), s);
        ImDrawList *dl = ImGui::GetWindowDrawList();
        float right_x = origin.x + poster_w + 24.0f * s;
        float right_w = std::max(120.0f * s, avail_w - poster_w - 24.0f * s);
        float y = origin.y;
        float h1 = base * 1.5f;
        auto title_lines = wrap_lines(details.title, h1, right_w, 2);
        for (size_t i = 0; i < title_lines.size(); ++i)
            dl->AddText(ImGui::GetFont(), h1, ImVec2(right_x, y + i * h1 * 1.18f), kTextColor,
                        title_lines[i].c_str());
        y += title_lines.size() * h1 * 1.18f + 6.0f * s;

        std::string meta;
        auto add_meta = [&](const std::string &v) {
            if (!v.empty()) {
                if (!meta.empty())
                    meta += "  ·  ";
                meta += v;
            }
        };
        add_meta(details.year);
        add_meta(details.rating);
        add_meta(details.extra);
        if (!meta.empty()) {
            float fs = base * 0.95f;
            dl->AddText(ImGui::GetFont(), fs, ImVec2(right_x, y), IM_COL32(200, 212, 230, 255),
                        meta.c_str());
            y += fs * 1.5f;
        }
        if (!details.genres.empty()) {
            std::string g;
            for (const auto &x : details.genres) {
                if (!g.empty())
                    g += " · ";
                g += x;
            }
            float fs = base * 0.88f;
            auto lines = wrap_lines(g, fs, right_w, 2);
            for (size_t i = 0; i < lines.size(); ++i)
                dl->AddText(ImGui::GetFont(), fs, ImVec2(right_x, y + i * fs * 1.3f),
                            IM_COL32(150, 190, 235, 255), lines[i].c_str());
            y += lines.size() * fs * 1.3f + 4.0f * s;
        }
        if (!details.description.empty()) {
            float fs = base * 0.93f;
            auto lines = wrap_lines(details.description, fs, right_w, 8);
            for (size_t i = 0; i < lines.size(); ++i)
                dl->AddText(ImGui::GetFont(), fs, ImVec2(right_x, y + i * fs * 1.35f),
                            IM_COL32(214, 222, 235, 255), lines[i].c_str());
            y += lines.size() * fs * 1.35f;
        }
        float header_h = std::max(poster_h, y - origin.y);
        ImGui::SetCursorScreenPos(origin);
        ImGui::Dummy(ImVec2(avail_w, header_h + 6.0f * s));

        if (show_seasons) {
            draw_section_label("Staffeln", base * 0.85f, s);
            Flow flow;
            flow.begin(base * 2.0f, base * 0.5f);
            for (int i = 0; i < (int)details.seasons.size(); ++i) {
                bool sel = i == season_selected;
                bool foc = detail_zone == 0 && season_focus == i;
                if (flow.chip(500 + i, details.seasons[i].label, sel, foc, s, focus_changed, base)) {
                    season_focus = i;
                    ep_focus = 0;
                    load_episodes(i);
                }
            }
            flow.end(s);
        }

        draw_section_label(details.single ? "Film" : "Episoden", base * 0.85f, s);
        if (episodes_loading) {
            draw_waiting("Lade Episoden …", s, base);
        } else if (ep_retry) {
            draw_paragraph(episodes_error, base, kErrorColor, 1.3f, 3);
            ImGui::Dummy(ImVec2(1.0f, 8.0f * s));
            if (centered_button("episodes_retry", "Nochmal versuchen", detail_zone == 1,
                                focus_changed, s, base))
                load_episodes(season_selected);
        } else if (episodes.empty()) {
            draw_paragraph("Keine Episoden gefunden.", base, kMutedColor, 1.3f, 2);
        } else {
            for (int i = 0; i < (int)episodes.size(); ++i) {
                bool foc = detail_zone == 1 && ep_focus == i;
                if (list_row("ep", i, episodes[i].title, episodes[i].is_movie ? "Film" : "", foc,
                             focus_changed, s, base))
                    open_hosters(i);
            }
        }
    }
    ImGui::EndChild();
}

// ---------------------------------------------------------------------------
// Hoster
// ---------------------------------------------------------------------------

void NovaApp::open_hosters(int episode_index)
{
    if (episode_index < 0 || episode_index >= (int)episodes.size())
        return;
    const Episode &ep = episodes[episode_index];
    hosters_kind = detail_kind;
    hosters_page_url = ep.url;
    hosters_title = details.title + (ep.is_movie ? "" : " – " + ep.title);
    hosters.clear();
    hosters_error.clear();
    hosters_loading = false;
    hosters_task.reset();
    resolve_task.reset();
    resolve_loading = false;
    resolve_error.clear();
    resolving_index = -1;
    hoster_focus = 0;
    focus_changed = true;
    screen = Screen::Hosters;
    load_hosters();
}

void NovaApp::load_hosters()
{
    hosters_loading = true;
    hosters_error.clear();
    Kind k = hosters_kind;
    std::string url = hosters_page_url;
    auto h = http;
    hosters_task.reset();
    hosters_task.start([h, k, url]() { return source_hosters(*h, k, url); });
}

void NovaApp::start_resolve(int hoster_index)
{
    if (hoster_index < 0 || hoster_index >= (int)hosters.size() || resolve_loading)
        return;
    resolve_loading = true;
    resolve_error.clear();
    resolving_index = hoster_index;
    Hoster hst = hosters[hoster_index];
    Kind k = hosters_kind;
    std::string url = hosters_page_url;
    auto h = http;
    resolve_task.reset();
    resolve_task.start([h, k, hst, url]() { return source_resolve(*h, k, hst, url); });
}

void NovaApp::process_hoster_tasks()
{
    if (hosters_loading && hosters_task.done()) {
        hosters_loading = false;
        if (hosters_task.ok()) {
            hosters = hosters_task.take();
            hoster_focus = 0;
        } else {
            hosters_error = hosters_task.error();
        }
    }
    if (resolve_loading && resolve_task.done()) {
        resolve_loading = false;
        resolving_index = -1;
        if (resolve_task.ok()) {
            Stream st = resolve_task.take();
            resolve_error.clear();
            player_title = hosters_title;
            player.load(st.url, st.referer);
            screen = Screen::Player;
        } else {
            resolve_error = resolve_task.error();
        }
    }
}

void NovaApp::draw_hosters(const Input &in, float s, float base)
{
    process_hoster_tasks();
    if (screen != Screen::Hosters)
        return;

    std::vector<int> order;
    {
        std::vector<std::string> labels;
        for (const auto &h : hosters) {
            if (std::find(labels.begin(), labels.end(), h.track_label) == labels.end())
                labels.push_back(h.track_label);
        }
        for (const auto &label : labels) {
            for (int i = 0; i < (int)hosters.size(); ++i) {
                if (hosters[i].track_label == label)
                    order.push_back(i);
            }
        }
    }
    int count = (int)order.size();

    if (!hosters_loading && hosters_error.empty() && count > 0) {
        if (in.up && hoster_focus > 0) {
            hoster_focus--;
            focus_changed = true;
        }
        if (in.down && hoster_focus + 1 < count) {
            hoster_focus++;
            focus_changed = true;
        }
        hoster_focus = clamp_int(hoster_focus, 0, count - 1);
        if (in.accept && !resolve_loading)
            start_resolve(order[hoster_focus]);
    } else if (!hosters_loading && !hosters_error.empty() && in.accept) {
        load_hosters();
    }

    top_bar(hosters_title.empty() ? std::string("Hoster") : hosters_title,
            "A: Abspielen  ·  B: Zurück  ·  +: Beenden", s, base);

    ImGui::BeginChild("##hosters_content", ImVec2(0.0f, 0.0f), false);
    if (hosters_loading) {
        ImGui::Dummy(ImVec2(1.0f, 20.0f * s));
        draw_waiting("Lade Hoster …", s, base);
    } else if (!hosters_error.empty()) {
        ImGui::Dummy(ImVec2(1.0f, 14.0f * s));
        draw_paragraph(hosters_error, base, kErrorColor, 1.3f, 4);
        ImGui::Dummy(ImVec2(1.0f, 10.0f * s));
        if (centered_button("hosters_retry", "Nochmal versuchen", true, focus_changed, s, base))
            load_hosters();
    } else if (hosters.empty()) {
        draw_paragraph("Keine Hoster gefunden.", base, kMutedColor, 1.3f, 2);
    } else {
        std::string current_label;
        int pos = 0;
        for (int idx : order) {
            const Hoster &h = hosters[idx];
            if (h.track_label != current_label) {
                current_label = h.track_label;
                if (pos > 0)
                    ImGui::Dummy(ImVec2(1.0f, 6.0f * s));
                draw_section_label(current_label, base * 0.85f, s);
            }
            bool foc = pos == hoster_focus;
            std::string right = (resolve_loading && resolving_index == idx) ? "Lädt …" : "";
            if (list_row("host", pos, h.name, right, foc, focus_changed, s, base) && !resolve_loading)
                start_resolve(idx);
            pos++;
        }
        if (resolve_loading) {
            ImGui::Dummy(ImVec2(1.0f, 10.0f * s));
            draw_paragraph("Stream wird geladen …", base, kMutedColor, 1.3f, 1);
        } else if (!resolve_error.empty()) {
            ImGui::Dummy(ImVec2(1.0f, 10.0f * s));
            draw_paragraph(resolve_error, base, kErrorColor, 1.3f, 4);
            ImGui::Dummy(ImVec2(1.0f, 6.0f * s));
            draw_paragraph("A: Nochmal versuchen  ·  B: Zurück", base * 0.9f, kMutedColor, 1.3f, 1);
        }
    }
    ImGui::EndChild();
}

// ---------------------------------------------------------------------------
// Player
// ---------------------------------------------------------------------------

void NovaApp::draw_player(const Input &in, float s, float base)
{
    if (in.accept)
        player.toggle_pause();
    if (in.left)
        player.seek_relative(-10.0);
    if (in.right)
        player.seek_relative(10.0);

    ImGuiIO &io = ImGui::GetIO();
    const ImVec2 size = io.DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::Begin("##player_overlay", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoInputs);
    ImDrawList *dl = ImGui::GetWindowDrawList();

    std::string title = truncate_text(player_title, base * 1.05f, size.x - 64.0f * s);
    dl->AddText(ImGui::GetFont(), base * 1.05f, ImVec2(32.0f * s, 22.0f * s), kTextColor,
                title.c_str());

    std::string status;
    ImU32 color = kTextColor;
    switch (player.state()) {
    case NovaPlayer::State::Idle:
        status = "Bereit";
        break;
    case NovaPlayer::State::Loading:
        status = "Lade Stream …";
        break;
    case NovaPlayer::State::Playing:
        status = player.paused() ? "Pausiert" : "Wiedergabe";
        break;
    case NovaPlayer::State::Ended:
        status = "Wiedergabe beendet. B: Zurück";
        break;
    case NovaPlayer::State::Error:
        status = "Fehler: " + player.error();
        color = kErrorColor;
        break;
    }
    if (!player.ok()) {
        status = "Player konnte nicht gestartet werden.";
        color = kErrorColor;
    }
    dl->AddText(ImGui::GetFont(), base * 0.95f,
                ImVec2(32.0f * s, 22.0f * s + base * 1.5f), color, status.c_str());

    float bottom = size.y - 92.0f * s;
    double pos_t = player.time_pos();
    double dur = player.duration();
    auto fmt_time = [](double sec) -> std::string {
        if (sec < 0.0 || !std::isfinite(sec))
            return "--:--";
        int total = (int)sec;
        int h = total / 3600;
        int m = (total % 3600) / 60;
        int sec2 = total % 60;
        char buf[32];
        if (h > 0)
            std::snprintf(buf, sizeof(buf), "%d:%02d:%02d", h, m, sec2);
        else
            std::snprintf(buf, sizeof(buf), "%02d:%02d", m, sec2);
        return buf;
    };
    if (dur > 0.5) {
        std::string times = fmt_time(pos_t) + " / " + fmt_time(dur);
        dl->AddText(ImGui::GetFont(), base * 0.9f, ImVec2(32.0f * s, bottom), kTextColor,
                    times.c_str());
        ImVec2 bar_min(32.0f * s, bottom + base * 1.35f);
        ImVec2 bar_max(size.x - 32.0f * s, bar_min.y + 8.0f * s);
        dl->AddRectFilled(bar_min, bar_max, IM_COL32(255, 255, 255, 55), 4.0f * s);
        float frac = (float)std::max(0.0, std::min(1.0, pos_t / dur));
        if (frac > 0.002f)
            dl->AddRectFilled(bar_min, ImVec2(bar_min.x + (bar_max.x - bar_min.x) * frac, bar_max.y),
                              kAccentColor, 4.0f * s);
    }
    dl->AddText(ImGui::GetFont(), base * 0.85f, ImVec2(32.0f * s, size.y - 44.0f * s), kMutedColor,
                "A: Pause  |  Links/Rechts: 10 s  |  B: Zurück  |  +: Beenden");
    ImGui::End();
    ImGui::PopStyleColor();
}

// ---------------------------------------------------------------------------
// Update
// ---------------------------------------------------------------------------

void NovaApp::draw_update(const Input &in, float s, float base)
{
    bool leaving = false;
    if (!update_downloading) {
        int button_count = update_installed ? 1 : 2;
        if (in.up || in.down) {
            focus_changed = true;
            int dir = in.down ? 1 : -1;
            update_focus = clamp_int(update_focus + dir, 0, button_count - 1);
        }
        update_focus = clamp_int(update_focus, 0, button_count - 1);
        if (in.accept) {
            if (update_installed || update_focus == 1) {
                screen = update_return_screen;
                focus_changed = false;
                leaving = true;
            } else {
                start_update_download();
            }
        }
    }
    if (leaving)
        return;

    std::string hint = "A: Auswählen  ·  B: Später  ·  +: Beenden";
    if (update_downloading)
        hint = "Update wird geladen  ·  +: Beenden";
    else if (update_installed)
        hint = "A: Zurück  ·  +: Beenden";
    top_bar("Update", hint, s, base);

    ImGui::BeginChild("##update_content", ImVec2(0.0f, 0.0f), false);
    if (update_installed) {
        draw_paragraph("Update " + update_release.tag + " wurde gespeichert.", base * 1.15f,
                       kTextColor, 1.35f, 2);
        ImGui::Dummy(ImVec2(1.0f, 8.0f * s));
        draw_paragraph("Bitte beende Nova mit + und starte die App neu.", base, kTextColor, 1.3f, 3);
        ImGui::Dummy(ImVec2(1.0f, 8.0f * s));
        draw_paragraph("Gespeichert nach: " + update_target, base * 0.85f, kMutedColor, 1.3f, 2);
        ImGui::Dummy(ImVec2(1.0f, 14.0f * s));
        if (centered_button("update_done", "Zurück", update_focus == 0, focus_changed, s, base)) {
            screen = update_return_screen;
            focus_changed = false;
        }
    } else if (update_downloading) {
        draw_paragraph("Installiert: " + nova_current_version(), base * 0.95f, kMutedColor, 1.3f, 1);
        draw_paragraph("Neue Version: " + update_release.tag, base * 1.1f, kTextColor, 1.3f, 2);
        ImGui::Dummy(ImVec2(1.0f, 12.0f * s));
        long long done = 0, total = 0;
        if (update_progress) {
            done = update_progress->done.load();
            total = update_progress->total.load();
        }
        int percent = total > 0 ? (int)((done * 100) / total) : 0;
        percent = clamp_int(percent, 0, 100);
        char buf[96];
        std::snprintf(buf, sizeof(buf), "%d %%  ·  %.1f / %.1f MB", percent,
                      (double)done / (1024.0 * 1024.0), (double)total / (1024.0 * 1024.0));
        draw_paragraph(buf, base, kTextColor, 1.3f, 1);
        ImGui::Dummy(ImVec2(1.0f, 6.0f * s));
        ImDrawList *dl = ImGui::GetWindowDrawList();
        ImVec2 pos = ImGui::GetCursorScreenPos();
        float bar_w = std::min(ImGui::GetContentRegionAvail().x, 640.0f * s);
        ImVec2 bar_min = pos;
        ImVec2 bar_max(pos.x + bar_w, pos.y + 14.0f * s);
        dl->AddRectFilled(bar_min, bar_max, IM_COL32(40, 50, 72, 255), 7.0f * s);
        if (percent > 0)
            dl->AddRectFilled(bar_min, ImVec2(bar_min.x + bar_w * (percent / 100.0f), bar_max.y),
                              kAccentColor, 7.0f * s);
        ImGui::Dummy(ImVec2(1.0f, 24.0f * s));
        draw_paragraph("Bitte Nova nicht beenden. Die neue Datei wird als " + update_target +
                           " gespeichert.",
                       base * 0.88f, kMutedColor, 1.3f, 3);
    } else {
        draw_paragraph("Installiert: " + nova_current_version(), base * 0.95f, kMutedColor, 1.3f, 1);
        draw_paragraph("Neue Version: " + update_release.name + "  (" + update_release.tag + ")",
                       base * 1.15f, kTextColor, 1.35f, 2);
        ImGui::Dummy(ImVec2(1.0f, 8.0f * s));
        if (!update_release.notes.empty()) {
            draw_section_label("Änderungen", base * 0.85f, s);
            draw_paragraph(update_release.notes, base * 0.9f, IM_COL32(214, 222, 235, 255), 1.35f,
                           10);
            ImGui::Dummy(ImVec2(1.0f, 8.0f * s));
        }
        if (!update_error.empty()) {
            draw_paragraph(update_error, base * 0.92f, kErrorColor, 1.3f, 4);
            ImGui::Dummy(ImVec2(1.0f, 8.0f * s));
        }
        ImGui::Dummy(ImVec2(1.0f, 6.0f * s));
        std::string primary = update_error.empty() ? "Jetzt aktualisieren" : "Nochmal versuchen";
        if (centered_button("update_primary", primary, update_focus == 0, focus_changed, s, base)) {
            update_focus = 0;
            start_update_download();
        } else if (centered_button("update_later", "Später", update_focus == 1, focus_changed, s,
                                  base)) {
            screen = update_return_screen;
            focus_changed = false;
        }
    }
    ImGui::EndChild();
}

// ---------------------------------------------------------------------------
// Hauptzeichnen
// ---------------------------------------------------------------------------

void NovaApp::draw(const Input &in)
{
    process_update_tasks();
    Input input = in;
    bool auto_opened = false;
    if (update_available && !update_shown_once && screen == Screen::Home) {
        open_update();
        auto_opened = true;
    }
    if (auto_opened)
        input = Input{};
    ImGuiIO &io = ImGui::GetIO();
    float s = io.DisplaySize.x / 1280.0f;
    float base = ImGui::GetFontSize();
    if (input.up || input.down || input.left || input.right)
        focus_changed = true;
    if (input.minus && update_available && screen != Screen::Player &&
        screen != Screen::Update)
        open_update();

    if (screen == Screen::Player) {
        if (input.back) {
            player.stop();
            screen = Screen::Hosters;
        } else {
            draw_player(input, s, base);
            focus_changed = false;
            return;
        }
    } else if (input.back) {
        if (screen == Screen::Detail) {
            screen = Screen::Home;
            focus_changed = false;
            return;
        }
        if (screen == Screen::Hosters) {
            resolve_task.reset();
            resolve_loading = false;
            resolving_index = -1;
            screen = Screen::Detail;
            focus_changed = false;
            return;
        }
        if (screen == Screen::Update && !update_downloading) {
            screen = update_return_screen;
            focus_changed = false;
            return;
        }
    }

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::Begin("##nova", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    switch (screen) {
    case Screen::Home:
        draw_home(input, s, base);
        break;
    case Screen::Detail:
        draw_detail(input, s, base);
        break;
    case Screen::Hosters:
        draw_hosters(input, s, base);
        break;
    case Screen::Update:
        draw_update(input, s, base);
        break;
    default:
        break;
    }
    ImGui::End();
    focus_changed = false;
}
