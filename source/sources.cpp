#include "sources.h"

#include "dom.h"
#include "extractors.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <regex>
#include <set>

namespace {

const char *kAniworld = "https://aniworld.to";
const char *kSerienstream = "https://serienstream.to";
const char *kFilmo = "https://filmo.to";

struct Page {
    std::string html;
    std::unique_ptr<HtmlDoc> doc;

    Page(std::string url, std::string body)
        : html(std::move(body)), doc(new HtmlDoc(html))
    {
        if (!doc->output)
            throw NovaError("Die Seite konnte nicht gelesen werden.");
    }

    const Node *root() const { return doc->root(); }
};

Page fetch(HttpClient &http, const std::string &url, const std::string &referer = "")
{
    return Page(url, http.text(url, referer));
}

bool tag_is(const Node *n, const char *tag)
{
    return n && dom_tag(n) == tag;
}

std::string trim_slashes(const std::string &s)
{
    size_t a = 0;
    size_t b = s.size();
    while (a < b && s[a] == '/')
        ++a;
    while (b > a && s[b - 1] == '/')
        --b;
    return s.substr(a, b - a);
}

std::string after_substr(const std::string &s, const char *needle, bool &found)
{
    size_t pos = s.find(needle);
    if (pos == std::string::npos) {
        found = false;
        return s;
    }
    found = true;
    return s.substr(pos + std::strlen(needle));
}

std::string before_char(const std::string &s, char c)
{
    auto p = s.find(c);
    return p == std::string::npos ? s : s.substr(0, p);
}

std::string strip_leading_non_alnum(const std::string &s)
{
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c >= 0x80)
            break;
        ++i;
    }
    return trim_str(s.substr(i));
}

bool regex_group1(const std::string &text, const std::regex &re, std::string &out)
{
    std::smatch m;
    if (!std::regex_search(text, m, re))
        return false;
    out = m[1].str();
    return true;
}

bool regex_int1(const std::string &text, const std::regex &re, int &out)
{
    std::string s;
    if (!regex_group1(text, re, s))
        return false;
    char *endp = nullptr;
    long v = std::strtol(s.c_str(), &endp, 10);
    if (endp == s.c_str())
        return false;
    out = static_cast<int>(v);
    return true;
}

// --- Karten und Listen (Cards.kt) ---

std::string fix_poster_url(const std::string &url)
{
    std::string out = url;
    size_t pos = 0;
    while ((pos = out.find("format=webp", pos)) != std::string::npos) {
        out.replace(pos, 11, "format=jpg");
        pos += 10;
    }
    return out;
}

std::string poster_attr(const Node *img)
{
    static const char *attrs[] = {"data-src", "data-original", "src"};
    for (const char *a : attrs) {
        std::string v = trim_str(dom_attr(img, a));
        if (!v.empty() && v.rfind("data:", 0) != 0)
            return v;
    }
    return {};
}

std::string card_heading_from_selectors(const Node *a)
{
    const Node *t = dom_select_first(a, [](const Node *n) {
        return dom_class(n, "popular-spotlight-card__title") ||
               dom_class(n, "movie-poster-grid-card__title") ||
               dom_class(n, "v2-poster__title") || dom_class(n, "show-title") ||
               tag_is(n, "h6") || tag_is(n, "h3");
    });
    return t ? trim_str(dom_text(t)) : std::string();
}

std::vector<Card> parse_cards(HttpClient &, const Node *scope, const std::string &base,
                              const std::string &prefix, Kind kind,
                              const std::function<std::string(const std::string &)> &trim)
{
    std::vector<Card> out;
    std::set<std::string> seen;
    for (const Node *a : dom_select(scope, [](const Node *n) {
             return tag_is(n, "a") && dom_has_attr(n, "href");
         })) {
        std::string href = dom_attr(a, "href");
        if (href.find(prefix) == std::string::npos)
            continue;
        std::string abs = url_absolute(base, href);
        if (abs.empty())
            continue;
        std::string url = trim(abs);
        if (url.empty() || seen.count(url))
            continue;
        const Node *img = dom_select_first(a, [](const Node *n) { return tag_is(n, "img"); });
        if (!img)
            continue;
        std::string title = trim_str(dom_attr(img, "alt"));
        if (title.empty())
            title = trim_str(dom_attr(a, "title"));
        if (title.empty())
            title = card_heading_from_selectors(a);
        if (title.empty())
            title = trim_str(dom_text_excluding(a, {"swiper-card-badge", "label-container"}));
        if (title.empty())
            continue;

        std::string poster_raw = poster_attr(img);
        std::string poster = poster_raw.empty() ? "" : fix_poster_url(url_absolute(base, poster_raw));

        std::string note;
        const Node *sub = dom_select_first(a, [](const Node *n) {
            return dom_class(n, "v2-poster__sub") || dom_class(n, "show-genre");
        });
        if (sub)
            note = trim_str(dom_text(sub));

        seen.insert(url);
        Card card;
        card.title = title;
        card.url = url;
        card.poster = poster;
        card.note = note;
        card.kind = kind;
        out.push_back(card);
    }
    return out;
}

std::vector<Card> text_list(const Node *doc, const std::string &base, const std::string &prefix,
                            Kind kind)
{
    std::vector<Card> out;
    std::set<std::string> seen;
    for (const Node *li : dom_select(doc, [](const Node *n) {
             return tag_is(n, "li") && dom_class(n, "series-item");
         })) {
        for (const Node *a : dom_select(li, [](const Node *n) {
                 return tag_is(n, "a") && dom_has_attr(n, "href");
             })) {
            std::string href = dom_attr(a, "href");
            if (href.find(prefix) == std::string::npos)
                continue;
            std::string url = url_absolute(base, href);
            if (url.empty() || seen.count(url))
                continue;
            std::string title = trim_str(dom_text(a));
            if (title.empty())
                title = trim_str(dom_attr(a, "title"));
            if (title.empty())
                continue;
            seen.insert(url);
            Card card;
            card.title = title;
            card.url = url;
            card.kind = kind;
            out.push_back(card);
        }
    }
    return out;
}

std::string episode_title(const Node *row)
{
    const Node *cell = dom_select_first(row, [](const Node *n) {
        return dom_class(n, "episode-title-cell");
    });
    if (!cell)
        return {};
    const Node *de = dom_select_first(cell, [](const Node *n) {
        return dom_class(n, "episode-title-ger");
    });
    if (de) {
        std::string t = trim_str(dom_attr(de, "title"));
        if (t.empty())
            t = trim_str(dom_text(de));
        if (!t.empty())
            return t;
    }
    const Node *en = dom_select_first(cell, [](const Node *n) {
        return dom_class(n, "episode-title-eng");
    });
    if (en) {
        std::string t = trim_str(dom_attr(en, "title"));
        if (t.empty())
            t = trim_str(dom_text(en));
        if (!t.empty())
            return t;
    }
    return {};
}

std::string episode_href(const Node *row)
{
    static const std::regex click_re(R"('([^']*/episode-\d+)')");
    std::string onclick = dom_attr(row, "onclick");
    std::string found;
    if (regex_group1(onclick, click_re, found))
        return found;
    const Node *a = dom_select_first(row, [](const Node *n) {
        return tag_is(n, "a") && dom_attr_contains(n, "href", "/episode-");
    });
    return a ? dom_attr(a, "href") : std::string();
}

std::vector<PopularRow> parse_rows(
    const Node *root, const std::string &base,
    const std::function<bool(const Node *)> &block_match,
    const std::function<bool(const Node *)> &heading_match,
    const std::function<std::vector<Card>(const Node *)> &cards_fn,
    const std::function<std::string(const Node *)> &more_fn)
{
    std::vector<PopularRow> out;
    for (const Node *block : dom_select(root, block_match)) {
        const Node *heading = dom_select_first(block, heading_match);
        if (!heading)
            continue;
        std::string name = strip_leading_non_alnum(dom_text_skip_tags(heading, {"a", "svg", "span"}));
        name = trim_str(name);
        if (name.empty())
            continue;
        std::vector<Card> list;
        try {
            list = cards_fn(block);
        } catch (...) {
            list.clear();
        }
        if (list.empty())
            continue;
        std::string more;
        try {
            more = more_fn(block);
        } catch (...) {
            more.clear();
        }
        auto it = std::find_if(out.begin(), out.end(),
                               [&](const PopularRow &r) { return r.name == name; });
        if (it == out.end()) {
            PopularRow row;
            row.name = name;
            row.cards = std::move(list);
            row.more_url = more;
            out.push_back(std::move(row));
        } else {
            std::set<std::string> seen;
            for (const auto &c : it->cards)
                seen.insert(c.url);
            for (auto &c : list) {
                if (seen.insert(c.url).second)
                    it->cards.push_back(c);
            }
            if (it->more_url.empty())
                it->more_url = more;
        }
    }
    (void)base;
    return out;
}

std::vector<Card> new_only(const std::vector<Card> &shown, const std::vector<Card> &next)
{
    std::set<std::string> seen_urls;
    for (const auto &c : shown)
        seen_urls.insert(c.url);
    std::vector<Card> out;
    std::set<std::string> added;
    for (const auto &c : next) {
        if (!added.insert(c.url).second)
            continue;
        if (seen_urls.count(c.url))
            continue;
        out.push_back(c);
    }
    return out;
}

std::string with_page(const std::string &url, int page)
{
    if (page <= 1)
        return url;
    std::string join = url.find('?') != std::string::npos ? "&" : "?";
    return url + join + "page=" + std::to_string(page);
}

std::vector<Genre> parse_genres(const Node *root, const std::string &pattern)
{
    std::vector<Genre> out;
    std::set<std::string> seen;
    for (const Node *a : dom_select(root, [&](const Node *n) {
             return tag_is(n, "a") && dom_has_attr(n, "href") &&
                    dom_attr_contains(n, "href", pattern.c_str());
         })) {
        std::string href = dom_attr(a, "href");
        auto slash = href.rfind('/');
        std::string slug = slash == std::string::npos ? href : href.substr(slash + 1);
        slug = trim_str(before_char(slug, '?'));
        std::string name = trim_str(dom_text(a));
        if (name.empty())
            name = slug;
        if (slug.empty() || name.empty())
            continue;
        std::string lower = to_lower(name);
        if (lower == "mehr" || lower == "alle" || lower == "mehr anzeigen")
            continue;
        if (!seen.insert(slug).second)
            continue;
        if (name[0] >= 'a' && name[0] <= 'z')
            name[0] = static_cast<char>(name[0] - 'a' + 'A');
        out.push_back(Genre{name, slug});
    }
    return out;
}

// --- Staffel-Reihenfolge (SeasonOrder.kt) ---

std::string fold_label(const std::string &s)
{
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == 0xC3 && i + 1 < s.size()) {
            unsigned char c2 = static_cast<unsigned char>(s[i + 1]);
            if (c2 == 0xA4 || c2 == 0x84) { // ä/Ä
                out += 'a';
                i += 2;
                continue;
            }
            if (c2 == 0xB6 || c2 == 0x96) { // ö/Ö
                out += 'o';
                i += 2;
                continue;
            }
            if (c2 == 0xBC || c2 == 0x9C) { // ü/Ü
                out += 'u';
                i += 2;
                continue;
            }
        }
        if (c == 0xC3 && i + 2 < s.size() && static_cast<unsigned char>(s[i + 1]) == 0x9F) {
            out += 's'; // ß
            i += 2;
            continue;
        }
        if (c >= 'A' && c <= 'Z')
            out += static_cast<char>(c - 'A' + 'a');
        else
            out += static_cast<char>(c);
        ++i;
    }
    return out;
}

int season_number(const Season &s)
{
    if (s.number > 0)
        return s.number;
    static const std::regex num_re(R"(^\s*(staffel|season)\s*(\d+)\s*$)", std::regex::icase);
    std::smatch m;
    if (std::regex_search(s.label, m, num_re))
        return std::atoi(m[2].str().c_str());
    return -1;
}

bool is_special_season(const Season &s)
{
    if (s.number == 0)
        return true;
    auto has_special_word = [](const std::string &text) {
        std::string lower = fold_label(text);
        std::string token;
        auto flush = [&]() -> bool {
            if (token == "film" || token == "filme" || token == "special" || token == "specials" ||
                token == "ova" || token == "ona" || token == "movie" || token == "movies")
                return true;
            token.clear();
            return false;
        };
        for (char c : lower) {
            bool word = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ' ;
            if (word) {
                token += c;
            } else {
                if (flush())
                    return true;
            }
        }
        return flush();
    };
    if (has_special_word(s.label))
        return true;
    auto slash = s.url.rfind('/');
    std::string base = slash == std::string::npos ? s.url : s.url.substr(slash + 1);
    return has_special_word(base);
}

int season_group(const Season &s)
{
    if (is_special_season(s))
        return 2;
    if (season_number(s) > 0)
        return 0;
    return 1;
}

std::vector<Season> sort_seasons(std::vector<Season> seasons)
{
    std::stable_sort(seasons.begin(), seasons.end(), [](const Season &a, const Season &b) {
        int ga = season_group(a);
        int gb = season_group(b);
        if (ga != gb)
            return ga < gb;
        if (ga == 0) {
            int na = season_number(a) > 0 ? season_number(a) : 0;
            int nb = season_number(b) > 0 ? season_number(b) : 0;
            if (na != nb)
                return na < nb;
        }
        std::string la = fold_label(a.label);
        std::string lb = fold_label(b.label);
        if (la != lb)
            return la < lb;
        return a.url < b.url;
    });
    return seasons;
}

void add_season_unique(std::vector<Season> &seasons, const Season &s)
{
    for (const auto &x : seasons) {
        if (x.url == s.url)
            return;
    }
    seasons.push_back(s);
}

bool title_contains_ci(const std::string &text, const std::string &needle)
{
    return to_lower(text).find(to_lower(needle)) != std::string::npos;
}

// --- Quellen ---

const char *base_for(Kind kind)
{
    switch (kind) {
    case Kind::Movie:
        return kFilmo;
    case Kind::Series:
        return kSerienstream;
    default:
        return kAniworld;
    }
}

std::string trim_url(Kind kind, const std::string &url)
{
    const std::string base = base_for(kind);
    bool found = false;
    std::string path;
    if (kind == Kind::Movie) {
        std::string rest = after_substr(url, "/movies/", found);
        if (!found)
            path = url;
        else
            path = rest;
        std::string slug = before_char(before_char(trim_slashes(path), '/'), '?');
        return base + "/movies/" + slug;
    }
    if (kind == Kind::Series) {
        std::string rest = after_substr(url, "/serie/", found);
        std::string slug = before_char(trim_slashes(found ? rest : url), '/');
        return base + "/serie/" + slug;
    }
    std::string rest = after_substr(url, "/anime/", found);
    std::string slug = before_char(trim_slashes(found ? rest : url), '/');
    return base + "/anime/" + slug;
}

std::string slug_of(Kind kind, const std::string &trimmed_url)
{
    const char *marker = kind == Kind::Movie ? "/movies/" : (kind == Kind::Series ? "/serie/" : "/anime/");
    std::string base = base_for(kind);
    std::string full = std::string(base) + marker;
    if (trimmed_url.rfind(full, 0) == 0)
        return trimmed_url.substr(full.size());
    return trimmed_url;
}

std::vector<Card> cards_of(HttpClient &http, Kind kind, const std::string &url)
{
    Page page = fetch(http, url);
    const std::string base = base_for(kind);
    std::string prefix = kind == Kind::Movie ? "/movies/" : (kind == Kind::Series ? "/serie/" : "/anime/");
    return parse_cards(http, page.root(), base, prefix, kind,
                       [kind](const std::string &u) { return trim_url(kind, u); });
}

// --- Details ---

std::string meta_content(const Node *root, const char *attr_name, const char *attr_value)
{
    const Node *m = dom_select_first(root, [&](const Node *n) {
        return tag_is(n, "meta") && dom_attr_equals(n, attr_name, attr_value);
    });
    return m ? trim_str(dom_attr(m, "content")) : std::string();
}

std::string first_meta_one_of(const Node *root, const char *name1, const std::string &val1,
                              const char *name2, const std::string &val2)
{
    const Node *m = dom_select_first(root, [&](const Node *n) {
        return tag_is(n, "meta") && dom_attr_equals(n, name1, val1.c_str());
    });
    if (!m)
        m = dom_select_first(root, [&](const Node *n) {
            return tag_is(n, "meta") && dom_attr_equals(n, name2, val2.c_str());
        });
    return m ? trim_str(dom_attr(m, "content")) : std::string();
}

std::string find_year(const std::string &html)
{
    static const std::regex re(R"(/jahr/(\d{4}))");
    std::string y;
    if (regex_group1(html, re, y))
        return y;
    return {};
}

Details aniworld_details(HttpClient &http, const std::string &url)
{
    const std::string base = kAniworld;
    Page page = fetch(http, url);
    const Node *root = page.root();
    Details d;
    d.kind = Kind::Anime;
    d.url = trim_url(Kind::Anime, url);
    std::string slug = slug_of(Kind::Anime, d.url);

    const Node *h1 = dom_select_first(root, [](const Node *n) { return tag_is(n, "h1"); });
    d.title = h1 ? trim_str(dom_text(h1)) : "";
    if (d.title.empty()) {
        auto sl = d.url.rfind('/');
        d.title = sl == std::string::npos ? d.url : d.url.substr(sl + 1);
    }

    d.description = first_meta_one_of(root, "name", "description", "property", "og:description");

    std::string poster_raw;
    {
        const Node *img = dom_select_first(root, [](const Node *n) {
            return tag_is(n, "img") &&
                   (dom_attr_contains(n, "data-src", "/media/images/channel/") ||
                    dom_attr_contains(n, "src", "/media/images/channel/"));
        });
        if (img)
            poster_raw = poster_attr(img);
        if (poster_raw.empty()) {
            std::string og = meta_content(root, "property", "og:image");
            if (!og.empty() && og.find("og-default") == std::string::npos &&
                og.find("/assets/logos/") == std::string::npos)
                poster_raw = og;
        }
        if (poster_raw.empty())
            poster_raw = meta_content(root, "itemprop", "image");
        d.poster = poster_raw.empty() ? "" : fix_poster_url(url_absolute(base, poster_raw));
    }

    d.year = find_year(page.html);
    d.rating = meta_content(root, "itemprop", "ratingValue");

    for (const Node *a : dom_select(root, [](const Node *n) {
             return tag_is(n, "a") && dom_attr_contains(n, "href", "/genre/");
         })) {
        std::string g = trim_str(dom_text(a));
        if (g.empty())
            continue;
        if (std::find(d.genres.begin(), d.genres.end(), g) == d.genres.end())
            d.genres.push_back(g);
        if (d.genres.size() >= 6)
            break;
    }

    std::vector<Season> seasons;
    static const std::regex staffel_re(R"(/staffel-(\d+))");
    for (const Node *a : dom_select(root, [](const Node *n) {
             return tag_is(n, "a") && dom_attr_contains(n, "href", "/staffel-");
         })) {
        std::string abs = url_absolute(base, dom_attr(a, "href"));
        if (abs.empty())
            continue;
        int num = 0;
        if (!regex_int1(abs, staffel_re, num))
            continue;
        if (abs.find(d.url) == std::string::npos)
            continue;
        std::string key = base + "/anime/" + slug + "/staffel-" + std::to_string(num);
        std::string label = num == 0 ? "Filme" : "Staffel " + std::to_string(num);
        add_season_unique(seasons, Season{label, key, num == 0 ? -1 : num});
    }
    std::string movie_page = base + "/anime/" + slug + "/filme";
    if (dom_select_first(root, [](const Node *n) {
            return tag_is(n, "a") && dom_attr_contains(n, "href", "/filme");
        }))
        add_season_unique(seasons, Season{"Filme", movie_page, -1});
    d.seasons = sort_seasons(seasons);
    return d;
}

Details serienstream_details(HttpClient &http, const std::string &url)
{
    const std::string base = kSerienstream;
    Page page = fetch(http, url);
    const Node *root = page.root();
    Details d;
    d.kind = Kind::Series;
    std::string trimmed = trim_url(Kind::Series, url);
    std::string slug = slug_of(Kind::Series, trimmed);
    d.url = base + "/serie/" + slug;

    const Node *h1 = dom_select_first(root, [](const Node *n) { return tag_is(n, "h1"); });
    d.title = h1 ? trim_str(dom_text(h1)) : "";
    if (d.title.empty())
        d.title = slug;

    const Node *desc = dom_select_first(root, [](const Node *n) {
        return tag_is(n, "span") && dom_class(n, "description-text");
    });
    if (desc)
        d.description = trim_str(dom_text(desc));
    if (d.description.empty())
        d.description = meta_content(root, "name", "description");

    std::string poster_raw;
    {
        const Node *img = dom_select_first(root, [](const Node *n) {
            return tag_is(n, "img") && dom_attr_contains(n, "data-src", "/media/images/channel/");
        });
        if (img)
            poster_raw = trim_str(dom_attr(img, "data-src"));
        if (poster_raw.empty())
            poster_raw = meta_content(root, "property", "og:image");
        d.poster = poster_raw.empty() ? "" : fix_poster_url(url_absolute(base, poster_raw));
    }

    d.year = find_year(page.html);

    {
        static const std::regex fsk_re(R"(FSK\s+(\d+|NA))");
        std::string fsk;
        if (regex_group1(dom_text(root), fsk_re, fsk)) {
            if (fsk != "NA")
                d.rating = "FSK " + fsk;
        }
    }

    for (const Node *li : dom_select(root, [](const Node *n) {
             return tag_is(n, "li") && dom_class(n, "series-group");
         })) {
        std::vector<std::string> list;
        for (const Node *a : dom_select(li, [](const Node *n) { return tag_is(n, "a"); })) {
            std::string g = trim_str(dom_text(a));
            if (!g.empty())
                list.push_back(g);
        }
        if (!list.empty()) {
            d.genres = list;
            break;
        }
    }

    std::vector<Season> seasons;
    static const std::regex staffel_re(R"(/staffel-(\d+))");
    for (const Node *a : dom_select(root, [](const Node *n) {
             return tag_is(n, "a") && dom_attr_contains(n, "href", "/staffel-");
         })) {
        std::string abs = url_absolute(base, dom_attr(a, "href"));
        if (abs.empty() || abs.find("/serie/" + slug + "/") == std::string::npos)
            continue;
        int num = 0;
        if (!regex_int1(abs, staffel_re, num))
            continue;
        std::string key = base + "/serie/" + slug + "/staffel-" + std::to_string(num);
        std::string label = num == 0 ? "Filme" : "Staffel " + std::to_string(num);
        add_season_unique(seasons, Season{label, key, num == 0 ? -1 : num});
    }
    d.seasons = sort_seasons(seasons);
    return d;
}

std::string filmo_field(HttpClient &, const Node *root, const std::string &label, bool &found)
{
    found = false;
    for (const Node *dt : dom_select(root, [](const Node *n) { return tag_is(n, "dt"); })) {
        if (!title_contains_ci(dom_text(dt), label))
            continue;
        const Node *dd = dom_next_element_sibling(dt);
        if (!dd)
            continue;
        found = true;
        return trim_str(dom_text(dd));
    }
    return {};
}

std::vector<std::string> filmo_field_links(const Node *root, const std::string &label)
{
    for (const Node *dt : dom_select(root, [](const Node *n) { return tag_is(n, "dt"); })) {
        if (!title_contains_ci(dom_text(dt), label))
            continue;
        const Node *dd = dom_next_element_sibling(dt);
        if (!dd)
            continue;
        std::vector<std::string> links;
        for (const Node *a : dom_select(dd, [](const Node *n) { return tag_is(n, "a"); })) {
            std::string t = trim_str(dom_text(a));
            if (!t.empty())
                links.push_back(t);
        }
        if (!links.empty())
            return links;
        std::string text = dom_text(dd);
        std::vector<std::string> parts;
        size_t pos = 0;
        while (pos <= text.size()) {
            auto comma = text.find(',', pos);
            if (comma == std::string::npos) {
                parts.push_back(trim_str(text.substr(pos)));
                break;
            }
            parts.push_back(trim_str(text.substr(pos, comma - pos)));
            pos = comma + 1;
        }
        std::vector<std::string> out;
        for (const auto &p : parts) {
            if (!p.empty())
                out.push_back(p);
        }
        return out;
    }
    return {};
}

Details filmo_details(HttpClient &http, const std::string &url)
{
    const std::string base = kFilmo;
    Page page = fetch(http, url);
    const Node *root = page.root();
    Details d;
    d.kind = Kind::Movie;
    d.url = trim_url(Kind::Movie, url);
    d.single = true;

    const Node *h1 = dom_select_first(root, [](const Node *n) { return tag_is(n, "h1"); });
    d.title = h1 ? trim_str(dom_text(h1)) : "";
    if (d.title.empty()) {
        auto sl = d.url.rfind('/');
        d.title = sl == std::string::npos ? d.url : d.url.substr(sl + 1);
    }

    const Node *syn = dom_select_first(root, [](const Node *n) {
        return tag_is(n, "p") && dom_class(n, "movie-detail-synopsis");
    });
    if (syn)
        d.description = trim_str(dom_text(syn));
    if (d.description.empty())
        d.description = meta_content(root, "name", "description");

    std::string poster_raw = meta_content(root, "property", "og:image");
    d.poster = poster_raw.empty() ? "" : fix_poster_url(url_absolute(base, poster_raw));

    bool found = false;
    std::string date = filmo_field(http, root, "Erscheinungsdatum", found);
    if (found) {
        static const std::regex year_re(R"((19|20)\d{2})");
        std::smatch m;
        if (std::regex_search(date, m, year_re))
            d.year = m[0].str();
    }
    d.extra = trim_str(filmo_field(http, root, "Laufzeit", found));
    d.genres = filmo_field_links(root, "Genres");
    d.seasons = {Season{"Film", d.url, 1}};
    return d;
}

// --- Episoden ---

std::vector<Episode> aniworld_episodes(HttpClient &http, const std::string &season_url)
{
    const std::string base = kAniworld;
    Page page = fetch(http, season_url);
    const Node *root = page.root();
    bool movie_season = season_url.size() >= 6 &&
                        season_url.compare(season_url.size() - 6, 6, "/filme") == 0;
    std::vector<Episode> out;
    std::set<std::string> seen;
    static const std::regex ep_re(R"(/staffel-(\d+)/episode-(\d+))");
    static const std::regex film_re(R"(/filme/film-(\d+))");

    if (!movie_season) {
        for (const Node *row : dom_select(root, [](const Node *n) {
                 return tag_is(n, "tr") && dom_class(n, "episode-row");
             })) {
            std::string href = episode_href(row);
            if (href.empty())
                continue;
            std::string abs = url_absolute(base, href);
            if (abs.empty())
                continue;
            int s = 0, n = 0;
            if (!regex_int1(abs, ep_re, s))
                continue;
            std::smatch m;
            if (!std::regex_search(abs, m, ep_re))
                continue;
            n = std::atoi(m[2].str().c_str());
            std::string title = episode_title(row);
            if (title.empty())
                title = "Episode " + std::to_string(n);
            if (seen.insert(abs).second)
                out.push_back(Episode{title, abs, n, s, false});
        }
    }
    for (const Node *a : dom_select(root, [](const Node *n) {
             return tag_is(n, "a") && dom_has_attr(n, "href");
         })) {
        std::string abs = url_absolute(base, dom_attr(a, "href"));
        if (abs.empty())
            continue;
        if (movie_season) {
            std::smatch m;
            if (!std::regex_search(abs, m, film_re))
                continue;
            int n = std::atoi(m[1].str().c_str());
            if (seen.insert(abs).second)
                out.push_back(Episode{"Film " + std::to_string(n), abs, n, 0, true});
        } else {
            std::smatch m;
            if (!std::regex_search(abs, m, ep_re))
                continue;
            int s = std::atoi(m[1].str().c_str());
            int n = std::atoi(m[2].str().c_str());
            if (seen.insert(abs).second)
                out.push_back(Episode{"Episode " + std::to_string(n), abs, n, s, false});
        }
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const Episode &a, const Episode &b) { return a.number < b.number; });
    return out;
}

std::vector<Episode> serienstream_episodes(HttpClient &http, const std::string &season_url)
{
    const std::string base = kSerienstream;
    Page page = fetch(http, season_url);
    const Node *root = page.root();
    std::vector<Episode> out;
    std::set<std::string> seen;
    static const std::regex ep_re(R"(/staffel-(\d+)/episode-(\d+))");

    for (const Node *row : dom_select(root, [](const Node *n) {
             return tag_is(n, "tr") && dom_class(n, "episode-row");
         })) {
        std::string href = episode_href(row);
        if (href.empty())
            continue;
        std::string abs = url_absolute(base, href);
        if (abs.empty())
            continue;
        std::smatch m;
        if (!std::regex_search(abs, m, ep_re))
            continue;
        int s = std::atoi(m[1].str().c_str());
        int n = std::atoi(m[2].str().c_str());
        std::string title = episode_title(row);
        if (title.empty())
            title = "Episode " + std::to_string(n);
        if (seen.insert(abs).second)
            out.push_back(Episode{title, abs, n, s, false});
    }
    if (out.empty()) {
        for (const Node *a : dom_select(root, [](const Node *n) {
                 return tag_is(n, "a") && dom_attr_contains(n, "href", "/episode-");
             })) {
            std::string abs = url_absolute(base, dom_attr(a, "href"));
            if (abs.empty())
                continue;
            std::smatch m;
            if (!std::regex_search(abs, m, ep_re))
                continue;
            int s = std::atoi(m[1].str().c_str());
            int n = std::atoi(m[2].str().c_str());
            std::string title = trim_str(dom_text(a));
            if (title.empty())
                title = "Episode " + std::to_string(n);
            if (seen.insert(abs).second)
                out.push_back(Episode{title, abs, n, s, false});
        }
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const Episode &a, const Episode &b) { return a.number < b.number; });
    return out;
}

// --- Filmo A-Z Liste ---

struct FilmoCache {
    int total_pages = -1;
    std::map<std::string, int> letter_starts;
};

FilmoCache &filmo_cache()
{
    static FilmoCache cache;
    return cache;
}

char filmo_letter_key(const std::string &title)
{
    std::string t = trim_str(title);
    if (t.empty())
        return ' ';
    // Ersten UTF-8-Buchstaben lesen und Umlaute/Akzente auf a-z abbilden.
    size_t i = 0;
    while (i < t.size()) {
        unsigned char c = static_cast<unsigned char>(t[i]);
        unsigned int cp = c;
        size_t len = 1;
        if ((c & 0xE0) == 0xC0 && i + 1 < t.size()) {
            cp = ((c & 0x1F) << 6) | (static_cast<unsigned char>(t[i + 1]) & 0x3F);
            len = 2;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < t.size()) {
            cp = ((c & 0x0F) << 12) | ((static_cast<unsigned char>(t[i + 1]) & 0x3F) << 6) |
                 (static_cast<unsigned char>(t[i + 2]) & 0x3F);
            len = 3;
        } else if (c >= 0x80) {
            len = 1;
        }
        if (cp == ' ' || cp == '\t')
            break;
        if (cp >= 'A' && cp <= 'Z')
            return static_cast<char>(cp - 'A' + 'a');
        if (cp >= 'a' && cp <= 'z')
            return static_cast<char>(cp);
        switch (cp) {
        case 0xC4: case 0xE4: case 0xC0: case 0xE0: case 0xC1: case 0xE1:
        case 0xC2: case 0xE2: case 0xC3: case 0xE3: case 0xC5: case 0xE5:
            return 'a';
        case 0xD6: case 0xF6: case 0xD2: case 0xF2: case 0xD3: case 0xF3:
        case 0xD4: case 0xF4: case 0xD5: case 0xF5: case 0xD8: case 0xF8:
            return 'o';
        case 0xDC: case 0xFC: case 0xD9: case 0xF9: case 0xDA: case 0xFA:
        case 0xDB: case 0xFB:
            return 'u';
        case 0xDF:
            return 's';
        case 0xC7: case 0xE7:
            return 'c';
        case 0xD1: case 0xF1:
            return 'n';
        default:
            break;
        }
        (void)len;
        break;
    }
    return ' ';
}

bool filmo_matches_letter(const std::string &title, const std::string &letter)
{
    if (letter == "0-9")
        return filmo_letter_key(title) == ' ';
    if (letter.empty())
        return false;
    char target = static_cast<char>(std::tolower(static_cast<unsigned char>(letter[0])));
    return filmo_letter_key(title) == target;
}

std::vector<Card> filmo_sorted_page(HttpClient &http, int page)
{
    return cards_of(http, Kind::Movie,
                    std::string(kFilmo) + "/movies?sort=title_asc&page=" + std::to_string(page));
}

int filmo_total_pages(HttpClient &http)
{
    FilmoCache &cache = filmo_cache();
    if (cache.total_pages > 0)
        return cache.total_pages;
    Page page = fetch(http, std::string(kFilmo) + "/movies?sort=title_asc");
    int max_page = 1;
    static const std::regex page_re(R"([?&]page=(\d+))");
    for (const Node *a : dom_select(page.root(), [](const Node *n) {
             return tag_is(n, "a") && dom_attr_contains(n, "href", "page=");
         })) {
        int p = 0;
        if (regex_int1(dom_attr(a, "href"), page_re, p) && p > max_page)
            max_page = p;
    }
    cache.total_pages = max_page;
    return max_page;
}

int filmo_letter_start(HttpClient &http, const std::string &letter)
{
    if (letter == "0-9")
        return 1;
    FilmoCache &cache = filmo_cache();
    auto it = cache.letter_starts.find(letter);
    if (it != cache.letter_starts.end())
        return it->second;
    char target = static_cast<char>(std::tolower(static_cast<unsigned char>(letter[0])));
    int lo = 1;
    int hi = filmo_total_pages(http);
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        std::vector<Card> page = filmo_sorted_page(http, mid);
        char key = ' ';
        if (!page.empty()) {
            char first = filmo_letter_key(page.front().title);
            char last = filmo_letter_key(page.back().title);
            key = first > last ? first : last;
        }
        if (key < target)
            lo = mid + 1;
        else
            hi = mid;
    }
    cache.letter_starts[letter] = lo;
    return lo;
}

// --- Hoster ---

void add_hoster_unique(std::vector<Hoster> &out, const Hoster &h)
{
    std::string key = h.track_label + "|" + h.name;
    for (const auto &x : out) {
        if (x.track_label + "|" + x.name == key)
            return;
    }
    out.push_back(h);
}

std::vector<Hoster> standard_hosters(HttpClient &http, const std::string &base,
                                     const std::string &page_url)
{
    Page page = fetch(http, page_url);
    std::vector<Hoster> out;
    for (const Node *btn : dom_select(page.root(), [](const Node *n) {
             return tag_is(n, "button") && dom_has_attr(n, "data-play-url");
         })) {
        std::string name = trim_str(dom_attr(btn, "data-provider-name"));
        if (name.empty())
            continue;
        std::string abs = url_absolute(base, trim_str(dom_attr(btn, "data-play-url")));
        if (abs.empty())
            continue;
        std::string label = trim_str(dom_attr(btn, "data-language-label"));
        if (label.empty())
            label = "Deutsch";
        add_hoster_unique(out, Hoster{name, label, abs});
    }
    return out;
}

std::vector<Hoster> filmo_hosters(HttpClient &http, const std::string &page_url)
{
    Page page = fetch(http, page_url);
    const Node *root = page.root();
    std::string csrf = meta_content(root, "name", "csrf-token");
    std::vector<Hoster> out;
    for (const Node *row : dom_select(root, [](const Node *n) {
             return tag_is(n, "div") && dom_class(n, "provider-row");
         })) {
        const Node *lang_node = dom_select_first(row, [](const Node *n) {
            return dom_class(n, "provider-row__lang");
        });
        std::string lang = lang_node ? trim_str(dom_text(lang_node)) : "";
        std::string label;
        if (title_contains_ci(lang, "Deutsch"))
            label = "Deutsch";
        else if (title_contains_ci(lang, "English"))
            label = "Englisch";
        else if (lang.empty())
            label = "Deutsch";
        else
            label = lang;
        for (const Node *chip : dom_select(row, [](const Node *n) {
                 return dom_has_attr(n, "data-provider-chip");
             })) {
            std::string name = trim_str(dom_attr(chip, "aria-label"));
            if (name.empty())
                name = trim_str(dom_text(chip));
            std::string token = trim_str(dom_attr(chip, "data-p"));
            if (name.empty() || token.empty())
                continue;
            add_hoster_unique(out, Hoster{name, label, token + "|" + csrf});
        }
    }
    return out;
}

// --- Suche ---

void append_codepoint_utf8(std::string &out, unsigned int cp)
{
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

bool is_punct_codepoint(unsigned int cp)
{
    if (cp < 0x80)
        return !std::isalnum(static_cast<int>(cp));
    if (cp == 0xA0 || cp == 0xAB || cp == 0xBB || cp == 0xAD || cp == 0xB7)
        return true;
    if (cp >= 0x2010 && cp <= 0x2027)
        return true;
    if (cp >= 0x2030 && cp <= 0x205E)
        return true;
    return false;
}

std::string fold_umlauts_utf8(const std::string &s)
{
    std::string out;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == 0xC3 && i + 1 < s.size()) {
            unsigned char c2 = static_cast<unsigned char>(s[i + 1]);
            if (c2 == 0xA4 || c2 == 0x84) { out += 'a'; i += 2; continue; }
            if (c2 == 0xB6 || c2 == 0x96) { out += 'o'; i += 2; continue; }
            if (c2 == 0xBC || c2 == 0x9C) { out += 'u'; i += 2; continue; }
        }
        if (c == 0xC3 && i + 1 < s.size() && static_cast<unsigned char>(s[i + 1]) == 0x9F) {
            out += 's';
            i += 2;
            continue;
        }
        out += static_cast<char>(c);
        ++i;
    }
    return out;
}

std::string title_words_key_compare(const std::string &token)
{
    return search_title_key(token);
}

} // namespace

std::string search_title_key(const std::string &title)
{
    std::string lower = fold_umlauts_utf8(title);
    std::string out;
    size_t i = 0;
    while (i < lower.size()) {
        unsigned char c = static_cast<unsigned char>(lower[i]);
        if (c < 0x80) {
            if (std::isalnum(static_cast<int>(c)))
                out += static_cast<char>(std::tolower(static_cast<int>(c)));
            ++i;
            continue;
        }
        unsigned int cp = c;
        if ((c & 0xE0) == 0xC0 && i + 1 < lower.size()) {
            cp = ((c & 0x1F) << 6) | (static_cast<unsigned char>(lower[i + 1]) & 0x3F);
        } else if ((c & 0xF0) == 0xE0 && i + 2 < lower.size()) {
            cp = ((c & 0x0F) << 12) | ((static_cast<unsigned char>(lower[i + 1]) & 0x3F) << 6) |
                 (static_cast<unsigned char>(lower[i + 2]) & 0x3F);
        } else if ((c & 0xF8) == 0xF0 && i + 3 < lower.size()) {
            cp = ((c & 0x07) << 18) | ((static_cast<unsigned char>(lower[i + 1]) & 0x3F) << 12) |
                 ((static_cast<unsigned char>(lower[i + 2]) & 0x3F) << 6) |
                 (static_cast<unsigned char>(lower[i + 3]) & 0x3F);
        }
        if (!is_punct_codepoint(cp)) {
            size_t len = cp < 0x800 ? 2 : (cp < 0x10000 ? 3 : 4);
            out.append(lower, i, len);
            i += len;
        } else {
            ++i;
        }
    }
    return out;
}

std::vector<Card> search_rank(std::vector<Card> cards, const std::string &query)
{
    std::string needle = search_title_key(query);
    if (needle.empty())
        return cards;
    auto rank = [&](const Card &card) -> int {
        std::string key = search_title_key(card.title);
        if (key == needle)
            return 0;
        if (key.rfind(needle, 0) == 0)
            return 1;
        {
            std::string lower = fold_umlauts_utf8(card.title);
            std::string token;
            auto check_token = [&]() -> bool {
                if (!token.empty() && search_title_key(token) == needle)
                    return true;
                token.clear();
                return false;
            };
            for (char c : lower) {
                unsigned char uc = static_cast<unsigned char>(c);
                if (std::isalnum(static_cast<int>(uc)) || uc >= 0x80)
                    token += c;
                else if (check_token())
                    return 2;
            }
            if (check_token())
                return 2;
        }
        if (key.find(needle) != std::string::npos)
            return 3;
        return 4;
    };
    std::stable_sort(cards.begin(), cards.end(),
                     [&](const Card &a, const Card &b) { return rank(a) < rank(b); });
    std::vector<Card> matching;
    for (const auto &c : cards) {
        if (rank(c) < 4)
            matching.push_back(c);
    }
    return matching.empty() ? cards : matching;
}

// --- Oeffentliche Funktionen ---

std::vector<PopularRow> source_popular_rows(HttpClient &http, Kind kind)
{
    if (kind == Kind::Anime) {
        Page page = fetch(http, std::string(kAniworld) + "/beliebte-animes");
        return parse_rows(
            page.root(), kAniworld,
            [](const Node *n) {
                return (tag_is(n, "div") && dom_class(n, "mb-5")) ||
                       (tag_is(n, "section") && dom_class(n, "popular-genre-block"));
            },
            [](const Node *n) { return tag_is(n, "h2") || tag_is(n, "h3"); },
            [&](const Node *block) {
                return parse_cards(http, block, kAniworld, "/anime/", Kind::Anime,
                                   [](const std::string &u) { return trim_url(Kind::Anime, u); });
            },
            [&](const Node *block) {
                const Node *a = dom_select_first(block, [](const Node *n) {
                    return tag_is(n, "a") && dom_attr_contains(n, "href", "/genre/");
                });
                return a ? url_absolute(kAniworld, dom_attr(a, "href")) : std::string();
            });
    }
    if (kind == Kind::Series) {
        Page page = fetch(http, std::string(kSerienstream) + "/beliebte-serien");
        return parse_rows(
            page.root(), kSerienstream,
            [](const Node *n) { return tag_is(n, "div") && dom_class(n, "mb-5"); },
            [](const Node *n) { return tag_is(n, "h2") || tag_is(n, "h3"); },
            [&](const Node *block) {
                return parse_cards(http, block, kSerienstream, "/serie/", Kind::Series,
                                   [](const std::string &u) { return trim_url(Kind::Series, u); });
            },
            [&](const Node *block) {
                const Node *a = dom_select_first(block, [](const Node *n) {
                    return tag_is(n, "a") && dom_attr_contains(n, "href", "/genre/");
                });
                return a ? url_absolute(kSerienstream, dom_attr(a, "href")) : std::string();
            });
    }
    Page page = fetch(http, std::string(kFilmo) + "/popular");
    std::vector<PopularRow> rows = parse_rows(
        page.root(), kFilmo,
        [](const Node *n) { return tag_is(n, "div") && dom_class(n, "video-row"); },
        [](const Node *n) { return tag_is(n, "h3"); },
        [&](const Node *block) {
            return parse_cards(http, block, kFilmo, "/movies/", Kind::Movie,
                               [](const std::string &u) { return trim_url(Kind::Movie, u); });
        },
        [&](const Node *block) {
            const Node *a = dom_select_first(block, [](const Node *n) {
                return tag_is(n, "a") && dom_attr_contains(n, "href", "/collections/");
            });
            return a ? url_absolute(kFilmo, dom_attr(a, "href")) : std::string();
        });
    for (auto &r : rows) {
        if (title_contains_ci(r.name, "Filmo") || title_contains_ci(r.name, "Netflix"))
            r.name = "Neu bei uns";
    }
    return rows;
}

std::vector<Card> source_popular_page(HttpClient &http, Kind kind, const PopularRow &row, int page)
{
    if (row.more_url.empty())
        return {};
    return cards_of(http, kind, with_page(row.more_url, page));
}

std::vector<Card> source_catalog(HttpClient &http, Kind kind, int page)
{
    if (kind == Kind::Movie)
        return cards_of(http, kind,
                        std::string(kFilmo) + "/movies?page=" + std::to_string(std::max(1, page)));
    if (page > 1)
        return {};
    if (kind == Kind::Anime) {
        Page doc = fetch(http, std::string(kAniworld) + "/animes");
        auto with_poster = parse_cards(http, doc.root(), kAniworld, "/anime/", Kind::Anime,
                                       [](const std::string &u) { return trim_url(Kind::Anime, u); });
        if (!with_poster.empty())
            return with_poster;
        return text_list(doc.root(), kAniworld, "/anime/", Kind::Anime);
    }
    Page doc = fetch(http, std::string(kSerienstream) + "/serien");
    auto with_poster = parse_cards(http, doc.root(), kSerienstream, "/serie/", Kind::Series,
                                   [](const std::string &u) { return trim_url(Kind::Series, u); });
    if (!with_poster.empty())
        return with_poster;
    return text_list(doc.root(), kSerienstream, "/serie/", Kind::Series);
}

std::vector<Card> source_by_letter(HttpClient &http, Kind kind, const std::string &letter, int page)
{
    if (kind == Kind::Movie) {
        int p = std::max(1, page);
        int start = filmo_letter_start(http, letter);
        int actual = start + p - 1;
        if (actual > filmo_total_pages(http))
            return {};
        std::vector<Card> sorted = filmo_sorted_page(http, actual);
        std::vector<Card> found;
        for (auto &c : sorted) {
            if (filmo_matches_letter(c.title, letter))
                found.push_back(c);
        }
        if (p > 1 && found.empty())
            return {};
        return found;
    }
    const std::string base = base_for(kind);
    int p = std::max(1, page);
    std::string url = base + "/katalog/" + letter;
    if (p > 1)
        url += "?page=" + std::to_string(p);
    return cards_of(http, kind, url);
}

std::vector<Genre> source_genres(HttpClient &http, Kind kind)
{
    if (kind == Kind::Anime) {
        Page page = fetch(http, std::string(kAniworld));
        auto list = parse_genres(page.root(), "/genre/");
        if (!list.empty())
            return list;
        return {{"Action", "action"},       {"Abenteuer", "abenteuer"}, {"Komödie", "komodie"},
                {"Drama", "drama"},         {"Fantasy", "fantasy"},     {"Romanze", "romanze"},
                {"Mystery", "mystery"},     {"Sci-Fi", "scifi"},        {"Horror", "horror"},
                {"Sport", "sport"},         {"Thriller", "thriller"}};
    }
    if (kind == Kind::Series) {
        Page page = fetch(http, std::string(kSerienstream));
        auto list = parse_genres(page.root(), "/genre/");
        if (!list.empty())
            return list;
        return {{"Action", "action"},           {"Abenteuer", "abenteuer"},
                {"Comedy", "comedy"},           {"Drama", "drama"},
                {"Fantasy", "fantasy"},         {"Horror", "horror"},
                {"Krimi", "krimi"},             {"Mystery", "mystery"},
                {"Science-Fiction", "science-fiction"}, {"Thriller", "thriller"}};
    }
    Page page = fetch(http, std::string(kFilmo) + "/genres");
    auto list = parse_genres(page.root(), "/genres/");
    if (!list.empty())
        return list;
    return {{"Action", "action"},           {"Abenteuer", "adventure"},
            {"Animation", "animation"},     {"Komödie", "comedy"},
            {"Krimi", "crime"},             {"Drama", "drama"},
            {"Fantasy", "fantasy"},         {"Horror", "horror"},
            {"Mystery", "mystery"},         {"Science Fiction", "science-fiction"},
            {"Thriller", "thriller"}};
}

std::vector<Card> source_by_genre(HttpClient &http, Kind kind, const std::string &slug, int page)
{
    int p = std::max(1, page);
    if (kind == Kind::Movie) {
        std::string url = std::string(kFilmo) + "/genres/" + slug;
        if (p > 1)
            url += "?page=" + std::to_string(p);
        return cards_of(http, kind, url);
    }
    const std::string base = base_for(kind);
    std::string url = base + "/genre/" + slug;
    if (p > 1)
        url += "?page=" + std::to_string(p);
    return cards_of(http, kind, url);
}

std::vector<Card> source_search(HttpClient &http, Kind kind, const std::string &query)
{
    std::string q = trim_str(query);
    if (q.empty())
        return {};
    if (kind == Kind::Movie)
        return cards_of(http, kind, std::string(kFilmo) + "/search?q=" + url_encode(q));
    const std::string base = base_for(kind);
    return cards_of(http, kind, base + "/suche?term=" + url_encode(q));
}

Details source_details(HttpClient &http, Kind kind, const std::string &url)
{
    if (kind == Kind::Movie)
        return filmo_details(http, url);
    if (kind == Kind::Series)
        return serienstream_details(http, url);
    return aniworld_details(http, url);
}

std::vector<Episode> source_episodes(HttpClient &http, Kind kind, const std::string &season_url)
{
    if (kind == Kind::Movie) {
        Details d = filmo_details(http, season_url);
        return {Episode{d.title, d.url, 1, 0, true}};
    }
    if (kind == Kind::Series)
        return serienstream_episodes(http, season_url);
    return aniworld_episodes(http, season_url);
}

std::vector<Hoster> source_hosters(HttpClient &http, Kind kind, const std::string &page_url)
{
    if (kind == Kind::Movie)
        return filmo_hosters(http, page_url);
    return standard_hosters(http, kind == Kind::Series ? kSerienstream : kAniworld, page_url);
}

Stream source_resolve(HttpClient &http, Kind kind, const Hoster &hoster, const std::string &page_url)
{
    if (kind != Kind::Movie)
        return extractors_resolve(http, hoster.name, hoster.url, page_url);

    std::string token = before_char(hoster.url, '|');
    std::string csrf;
    {
        auto bar = hoster.url.find('|');
        if (bar != std::string::npos)
            csrf = hoster.url.substr(bar + 1);
    }
    std::string json = http.post_json(std::string(kFilmo) + "/n", "{\"p\":\"" + token + "\"}",
                                      page_url, csrf);
    static const std::regex x_re(R"re("x"\s*:\s*"([^"]+)")re");
    std::string x;
    if (!regex_group1(json, x_re, x))
        throw NovaError("Kein Abspiel-Link auf dieser Seite.");
    auto followed = http.follow(std::string(kFilmo) + "/n/" + x, page_url);
    if (followed.first.find("filmo.to") != std::string::npos)
        throw NovaError("Die Weiterleitung hat nicht geklappt.");
    return extractors_resolve(http, hoster.name, followed.first, page_url);
}
