#pragma once

#include "http.h"
#include "models.h"

#include <string>
#include <vector>

std::vector<PopularRow> source_popular_rows(HttpClient &http, Kind kind);
std::vector<Card> source_popular_page(HttpClient &http, Kind kind, const PopularRow &row, int page);
std::vector<Card> source_catalog(HttpClient &http, Kind kind, int page);
std::vector<Card> source_by_letter(HttpClient &http, Kind kind, const std::string &letter, int page);
std::vector<Genre> source_genres(HttpClient &http, Kind kind);
std::vector<Card> source_by_genre(HttpClient &http, Kind kind, const std::string &slug, int page);
std::vector<Card> source_search(HttpClient &http, Kind kind, const std::string &query);
Details source_details(HttpClient &http, Kind kind, const std::string &url);
std::vector<Episode> source_episodes(HttpClient &http, Kind kind, const std::string &season_url);
std::vector<Hoster> source_hosters(HttpClient &http, Kind kind, const std::string &page_url);
Stream source_resolve(HttpClient &http, Kind kind, const Hoster &hoster, const std::string &page_url);

std::string search_title_key(const std::string &title);
std::vector<Card> search_rank(std::vector<Card> cards, const std::string &query);
