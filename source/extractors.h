#pragma once

#include "http.h"
#include "models.h"

// Port von de.nova.player.stream.Extractors (Android-App).
Stream extractors_resolve(HttpClient &http, const std::string &hoster,
                          const std::string &embed_url, const std::string &referer);
