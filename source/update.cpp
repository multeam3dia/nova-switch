#include "update.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <algorithm>

#ifndef NOVA_VERSION
#define NOVA_VERSION "dev"
#endif

namespace {

void skip_ws(const std::string &s, size_t &i)
{
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n'))
        ++i;
}

void append_utf8(std::string &out, unsigned int cp)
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

bool parse_hex4(const std::string &s, size_t pos, unsigned int &out)
{
    if (pos + 4 > s.size())
        return false;
    unsigned int v = 0;
    for (size_t i = 0; i < 4; ++i) {
        char c = s[pos + i];
        v <<= 4;
        if (c >= '0' && c <= '9')
            v |= static_cast<unsigned int>(c - '0');
        else if (c >= 'a' && c <= 'f')
            v |= static_cast<unsigned int>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F')
            v |= static_cast<unsigned int>(c - 'A' + 10);
        else
            return false;
    }
    out = v;
    return true;
}

bool json_parse_string(const std::string &s, size_t &i, std::string &out)
{
    out.clear();
    skip_ws(s, i);
    if (i >= s.size() || s[i] != '"')
        return false;
    ++i;
    while (i < s.size()) {
        char c = s[i++];
        if (c == '"')
            return true;
        if (c != '\\') {
            out += c;
            continue;
        }
        if (i >= s.size())
            return false;
        char esc = s[i++];
        switch (esc) {
        case '"':
        case '\\':
        case '/':
            out += esc;
            break;
        case 'n':
            out += '\n';
            break;
        case 'r':
            out += '\r';
            break;
        case 't':
            out += '\t';
            break;
        case 'b':
            out += '\b';
            break;
        case 'f':
            out += '\f';
            break;
        case 'u': {
            unsigned int cp = 0;
            if (!parse_hex4(s, i, cp))
                return false;
            i += 4;
            if (cp >= 0xD800 && cp <= 0xDBFF && i + 6 <= s.size() && s[i] == '\\' &&
                s[i + 1] == 'u') {
                unsigned int low = 0;
                if (parse_hex4(s, i + 2, low) && low >= 0xDC00 && low <= 0xDFFF) {
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                    i += 6;
                }
            }
            append_utf8(out, cp);
            break;
        }
        default:
            out += esc;
            break;
        }
    }
    return false;
}

// Sucht im Bereich [from, to) nach "key" : "wert" und liefert den Wert.
bool find_json_string(const std::string &s, size_t from, size_t to, const char *key,
                      std::string &out)
{
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = s.find(needle, from);
    while (pos != std::string::npos && pos + needle.size() <= to) {
        size_t i = pos + needle.size();
        skip_ws(s, i);
        if (i < to && s[i] == ':') {
            ++i;
            skip_ws(s, i);
            size_t start = i;
            if (json_parse_string(s, i, out) && i <= to)
                return true;
            (void)start;
        }
        pos = s.find(needle, pos + needle.size());
    }
    return false;
}

bool find_json_number(const std::string &s, size_t from, size_t to, const char *key,
                      long long &out)
{
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = s.find(needle, from);
    while (pos != std::string::npos && pos + needle.size() <= to) {
        size_t i = pos + needle.size();
        skip_ws(s, i);
        if (i < to && s[i] == ':') {
            ++i;
            skip_ws(s, i);
            size_t start = i;
            while (i < to && ((s[i] >= '0' && s[i] <= '9') || s[i] == '-'))
                ++i;
            if (i > start) {
                out = std::strtoll(s.substr(start, i - start).c_str(), nullptr, 10);
                return true;
            }
        }
        pos = s.find(needle, pos + needle.size());
    }
    return false;
}

// Liefert die Grenzen [start, end) des naechsten JSON-Objekts ab pos.
bool next_json_object(const std::string &s, size_t from, size_t to, size_t &start, size_t &end)
{
    size_t i = from;
    while (i < to && s[i] != '{' && s[i] != ']')
        ++i;
    if (i >= to || s[i] == ']')
        return false;
    start = i;
    int depth = 0;
    bool in_string = false;
    bool escaped = false;
    for (; i < to; ++i) {
        char c = s[i];
        if (in_string) {
            if (escaped)
                escaped = false;
            else if (c == '\\')
                escaped = true;
            else if (c == '"')
                in_string = false;
            continue;
        }
        if (c == '"') {
            in_string = true;
        } else if (c == '{') {
            ++depth;
        } else if (c == '}') {
            --depth;
            if (depth == 0) {
                end = i + 1;
                return true;
            }
        }
    }
    return false;
}

bool ends_with_nro(const std::string &name)
{
    if (name.size() < 4)
        return false;
    std::string tail = name.substr(name.size() - 4);
    for (char &c : tail)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return tail == ".nro";
}

} // namespace

std::string nova_current_version()
{
    return NOVA_VERSION;
}

bool version_is_newer(const std::string &candidate, const std::string &current)
{
    auto numbers = [](const std::string &version) {
        std::vector<int> out;
        std::string v = trim_str(version);
        if (!v.empty() && (v[0] == 'v' || v[0] == 'V'))
            v.erase(v.begin());
        auto dash = v.find('-');
        if (dash != std::string::npos)
            v = v.substr(0, dash);
        size_t pos = 0;
        while (pos <= v.size()) {
            auto next = v.find_first_of("._", pos);
            if (next == std::string::npos)
                next = v.size();
            std::string part = v.substr(pos, next - pos);
            size_t digits = 0;
            while (digits < part.size() && part[digits] >= '0' && part[digits] <= '9')
                ++digits;
            out.push_back(digits > 0 ? std::atoi(part.substr(0, digits).c_str()) : 0);
            pos = next + 1;
        }
        return out;
    };
    std::vector<int> a = numbers(candidate);
    std::vector<int> b = numbers(current);
    size_t n = std::max(a.size(), b.size());
    for (size_t i = 0; i < n; ++i) {
        int x = i < a.size() ? a[i] : 0;
        int y = i < b.size() ? b[i] : 0;
        if (x != y)
            return x > y;
    }
    return false;
}

UpdateRelease update_check(HttpClient &http)
{
    static const char *kApi =
        "https://api.github.com/repos/multeam3dia/nova-switch/releases/latest";
    std::string body;
    try {
        body = http.text(kApi, "", "application/vnd.github+json");
    } catch (const HttpError &e) {
        if (e.code() == 404)
            throw NovaError("Es gibt noch kein Release für Nova.");
        if (e.code() == 403 || e.code() == 429)
            throw NovaError("GitHub begrenzt die Anfragen. Bitte später erneut versuchen.");
        throw;
    }
    if (body.empty())
        throw NovaError("Die Update-Antwort war leer.");

    UpdateRelease release;
    size_t assets_key = body.find("\"assets\"");
    size_t head_end = assets_key == std::string::npos ? body.size() : assets_key;
    if (!find_json_string(body, 0, head_end, "tag_name", release.tag) ||
        release.tag.empty())
        throw NovaError("Die Update-Antwort war unvollständig.");
    find_json_string(body, 0, head_end, "name", release.name);
    find_json_string(body, 0, body.size(), "body", release.notes);
    release.tag = trim_str(release.tag);
    release.name = trim_str(release.name);
    release.notes = trim_str(release.notes);
    {
        std::string cleaned;
        cleaned.reserve(release.notes.size());
        for (char c : release.notes) {
            if (c != '\r')
                cleaned += c;
        }
        release.notes = std::move(cleaned);
    }

    if (assets_key != std::string::npos) {
        size_t arr = body.find('[', assets_key);
        if (arr != std::string::npos) {
            size_t pos = arr + 1;
            std::string fallback_url;
            long long fallback_size = 0;
            while (pos < body.size()) {
                size_t start = 0, end = 0;
                if (!next_json_object(body, pos, body.size(), start, end))
                    break;
                std::string name, url;
                long long size = 0;
                find_json_string(body, start, end, "name", name);
                find_json_string(body, start, end, "browser_download_url", url);
                find_json_number(body, start, end, "size", size);
                if (name == "Nova.nro" && !url.empty()) {
                    release.asset_url = url;
                    release.asset_size = size;
                    break;
                }
                if (fallback_url.empty() && ends_with_nro(name) && !url.empty()) {
                    fallback_url = url;
                    fallback_size = size;
                }
                pos = end;
            }
            if (release.asset_url.empty() && !fallback_url.empty()) {
                release.asset_url = fallback_url;
                release.asset_size = fallback_size;
            }
        }
    }
    if (release.asset_url.empty())
        throw NovaError("Das Release enthält keine Update-Datei.");
    if (release.asset_url.rfind("https://", 0) != 0)
        throw NovaError("Der Download-Link des Releases ist nicht sicher.");
    if (release.name.empty())
        release.name = release.tag;
    return release;
}

std::string update_target_path(const char *argv0)
{
    std::string p = trim_str(argv0 ? argv0 : "");
    std::string lower = to_lower(p);
    if (lower.size() >= 4 && lower.compare(lower.size() - 4, 4, ".nro") == 0 &&
        p.find('/') != std::string::npos) {
        if (p[0] == '/')
            return "sdmc:" + p;
        if (p.find(':') == std::string::npos)
            return "sdmc:/" + p;
        return p;
    }
    return "sdmc:/switch/Nova.nro";
}

long long update_validate_file(const std::string &path)
{
    FILE *f = std::fopen(path.c_str(), "rb");
    if (!f)
        throw NovaError("Die Update-Datei kann nicht gelesen werden.");
    std::fseek(f, 0, SEEK_END);
    long size = std::ftell(f);
    if (size < 1024 * 1024) {
        std::fclose(f);
        throw NovaError("Die geladene Datei ist zu klein.");
    }
    std::fseek(f, 0x10, SEEK_SET);
    char magic[4] = {0};
    size_t got = std::fread(magic, 1, 4, f);
    std::fclose(f);
    if (got != 4 || std::memcmp(magic, "NRO0", 4) != 0)
        throw NovaError("Die geladene Datei ist kein gültiges Nova-Update.");
    return static_cast<long long>(size);
}

long long update_download_and_install(HttpClient &http, const UpdateRelease &release,
                                      const std::string &target_path,
                                      const std::function<void(long long, long long)> &progress)
{
    if (release.asset_url.rfind("https://", 0) != 0)
        throw NovaError("Der Download-Link des Releases ist nicht sicher.");
    std::string tmp = target_path + ".new";
    std::remove(tmp.c_str());

    long long downloaded = 0;
    try {
        downloaded = http.download_file(release.asset_url, tmp, progress);
    } catch (...) {
        std::remove(tmp.c_str());
        throw;
    }
    if (release.asset_size > 0 && downloaded != release.asset_size) {
        std::remove(tmp.c_str());
        throw NovaError("Das Update ist unvollständig.");
    }
    try {
        update_validate_file(tmp);
    } catch (...) {
        std::remove(tmp.c_str());
        throw;
    }

    if (std::rename(tmp.c_str(), target_path.c_str()) != 0) {
        std::remove(target_path.c_str());
        if (std::rename(tmp.c_str(), target_path.c_str()) != 0)
            throw NovaError("Das Update liegt als " + tmp +
                            " auf der SD-Karte. Bitte von Hand umbenennen.");
    }
    return downloaded;
}
