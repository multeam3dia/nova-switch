#pragma once

#include <string>
#include <vector>

enum class Kind { Movie = 0, Series = 1, Anime = 2 };

inline const char *kind_label(Kind kind)
{
    switch (kind) {
    case Kind::Movie:
        return "Filme";
    case Kind::Series:
        return "Serien";
    default:
        return "Anime";
    }
}

inline const char *kind_single(Kind kind)
{
    switch (kind) {
    case Kind::Movie:
        return "Film";
    case Kind::Series:
        return "Serie";
    default:
        return "Anime";
    }
}

struct Card {
    std::string title;
    std::string url;
    std::string poster;
    std::string note;
    Kind kind = Kind::Movie;
};

struct Genre {
    std::string name;
    std::string slug;
};

struct PopularRow {
    std::string name;
    std::string more_url;
    std::vector<Card> cards;
};

struct Season {
    std::string label;
    std::string url;
    int number = 0;
};

struct Details {
    std::string title;
    std::string url;
    std::string poster;
    std::string description;
    std::string year;
    std::string rating;
    std::string extra;
    Kind kind = Kind::Movie;
    std::vector<std::string> genres;
    std::vector<Season> seasons;
    bool single = false;
};

struct Episode {
    std::string title;
    std::string url;
    int number = 0;
    int season = 0;
    bool is_movie = false;
};

struct Hoster {
    std::string name;
    std::string track_label;
    std::string url;
};

struct Stream {
    std::string url;
    std::string referer;
};
