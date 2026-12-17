#pragma once

#include <functional>
#include <string>

#include "http.h"

struct UpdateRelease {
    std::string tag;
    std::string name;
    std::string notes;
    std::string asset_url;
    long long asset_size = 0;
};

// Version der laufenden App, z. B. "0.3.0".
std::string nova_current_version();

// Vergleicht Versionen wie "0.1.0" und "v0.2.0".
bool version_is_newer(const std::string &candidate, const std::string &current);

// Liest das neueste Release ueber die GitHub-API.
UpdateRelease update_check(HttpClient &http);

// Pfad der laufenden NRO auf der SD-Karte (aus argv[0] oder Standardpfad).
std::string update_target_path(const char *argv0);

// Prueft, ob die geladene Datei eine vollstaendige NRO ist.
long long update_validate_file(const std::string &path);

// Laedt die NRO in eine temporaere Datei, prueft sie und ersetzt das Ziel.
long long update_download_and_install(HttpClient &http, const UpdateRelease &release,
                                      const std::string &target_path,
                                      const std::function<void(long long, long long)> &progress);
