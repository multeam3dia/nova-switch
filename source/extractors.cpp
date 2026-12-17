#include "extractors.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <regex>
#include <string>
#include <vector>

namespace {

std::string rot13(std::string s)
{
    for (char &c : s) {
        if (c >= 'a' && c <= 'z')
            c = static_cast<char>('a' + (c - 'a' + 13) % 26);
        else if (c >= 'A' && c <= 'Z')
            c = static_cast<char>('A' + (c - 'A' + 13) % 26);
    }
    return s;
}

std::string replace_all(std::string s, const std::string &from, const std::string &to)
{
    if (from.empty())
        return s;
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}

int b64_value(unsigned char c)
{
    if (c >= 'A' && c <= 'Z')
        return c - 'A';
    if (c >= 'a' && c <= 'z')
        return c - 'a' + 26;
    if (c >= '0' && c <= '9')
        return c - '0' + 52;
    if (c == '+')
        return 62;
    if (c == '/')
        return 63;
    return -1;
}

bool base64_decode(const std::string &in, std::string &out)
{
    out.clear();
    int buf[4];
    int count = 0;
    int pad = 0;
    for (unsigned char c : in) {
        if (c == '\r' || c == '\n' || c == ' ' || c == '\t')
            continue;
        if (c == '=') {
            buf[count++] = 0;
            ++pad;
        } else {
            if (pad > 0)
                return false;
            int v = b64_value(c);
            if (v < 0)
                return false;
            buf[count++] = v;
        }
        if (count == 4) {
            out += static_cast<char>((buf[0] << 2) | (buf[1] >> 4));
            if (pad < 2)
                out += static_cast<char>(((buf[1] & 15) << 4) | (buf[2] >> 2));
            if (pad < 1)
                out += static_cast<char>(((buf[2] & 3) << 6) | buf[3]);
            count = 0;
            pad = 0;
        }
    }
    if (count == 2)
        out += static_cast<char>((buf[0] << 2) | (buf[1] >> 4));
    else if (count == 3) {
        out += static_cast<char>((buf[0] << 2) | (buf[1] >> 4));
        out += static_cast<char>(((buf[1] & 15) << 4) | (buf[2] >> 2));
    } else if (count != 0)
        return false;
    return true;
}

std::string base64_decode_or_empty(const std::string &in)
{
    std::string out;
    if (!base64_decode(in, out))
        return {};
    return out;
}

void append_utf8(std::string &out, unsigned int cp)
{
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

bool json_parse_string_at(const std::string &s, size_t &i, std::string &out)
{
    out.clear();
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
            out += '"';
            break;
        case '\\':
            out += '\\';
            break;
        case '/':
            out += '/';
            break;
        case 'b':
            out += '\b';
            break;
        case 'f':
            out += '\f';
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
        case 'u': {
            if (i + 4 > s.size())
                return false;
            unsigned int cp = 0;
            for (int k = 0; k < 4; ++k) {
                char h = s[i++];
                cp <<= 4;
                if (h >= '0' && h <= '9')
                    cp |= static_cast<unsigned>(h - '0');
                else if (h >= 'a' && h <= 'f')
                    cp |= static_cast<unsigned>(h - 'a' + 10);
                else if (h >= 'A' && h <= 'F')
                    cp |= static_cast<unsigned>(h - 'A' + 10);
                else
                    return false;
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

void skip_ws(const std::string &s, size_t &i)
{
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n'))
        ++i;
}

// Liest ein JSON-Array aus Strings oder einen einzelnen String.
bool json_string_values(const std::string &block, std::vector<std::string> &out)
{
    size_t i = 0;
    skip_ws(block, i);
    if (i >= block.size())
        return false;
    if (block[i] == '"') {
        std::string value;
        if (!json_parse_string_at(block, i, value))
            return false;
        out.push_back(value);
        return true;
    }
    if (block[i] != '[')
        return false;
    ++i;
    skip_ws(block, i);
    if (i < block.size() && block[i] == ']')
        return true;
    while (i < block.size()) {
        skip_ws(block, i);
        std::string value;
        if (!json_parse_string_at(block, i, value))
            return false;
        out.push_back(value);
        skip_ws(block, i);
        if (i < block.size() && block[i] == ',') {
            ++i;
            continue;
        }
        if (i < block.size() && block[i] == ']')
            return true;
        return false;
    }
    return false;
}

std::string json_string_field(const std::string &json, const std::string &key)
{
    std::string needle = "\"" + key + "\"";
    size_t pos = 0;
    while ((pos = json.find(needle, pos)) != std::string::npos) {
        size_t i = pos + needle.size();
        skip_ws(json, i);
        if (i < json.size() && json[i] == ':') {
            ++i;
            skip_ws(json, i);
            std::string value;
            if (json_parse_string_at(json, i, value))
                return value;
        }
        pos += needle.size();
    }
    return {};
}

std::string js_redirect(const std::string &html)
{
    if (html.size() > 6000)
        return {};
    static const std::regex re(
        R"rx((window\.)?location(\.href)?\s*=\s*['"]([^'"]+)['"]|location\.replace\(\s*['"]([^'"]+)['"])rx");
    std::smatch m;
    if (!std::regex_search(html, m, re))
        return {};
    std::string a = m[3].matched ? m[3].str() : std::string();
    std::string b = m[4].matched ? m[4].str() : std::string();
    return a.empty() ? b : a;
}

std::string voe_decode(const std::string &encoded)
{
    std::string step1 = rot13(encoded);
    std::string step2 = step1;
    static const char *junk[] = {"@$", "^^", "~@", "%?", "*~", "!!", "#&"};
    for (const char *j : junk)
        step2 = replace_all(step2, j, "_");
    step2 = replace_all(step2, "_", "");
    std::string step3 = base64_decode_or_empty(step2);
    if (step3.empty())
        return {};
    std::string step4;
    step4.reserve(step3.size());
    for (unsigned char c : step3)
        step4 += static_cast<char>(static_cast<int>(c) - 3);
    std::reverse(step4.begin(), step4.end());
    return base64_decode_or_empty(step4);
}

std::string decode_voe(const std::string &html)
{
    static const std::regex block_re(R"(<script[^>]*type=["']application/json["'][^>]*>([\s\S]*?)</script>)");
    auto begin = std::sregex_iterator(html.begin(), html.end(), block_re);
    auto end = std::sregex_iterator();
    for (auto it = begin; it != end; ++it) {
        std::string block = trim_str((*it)[1].str());
        if (block.empty() || (block[0] != '[' && block[0] != '"'))
            continue;
        std::vector<std::string> values;
        if (!json_string_values(block, values))
            continue;
        for (const auto &value : values) {
            std::string json = voe_decode(value);
            if (json.empty())
                continue;
            std::string source = json_string_field(json, "source");
            if (!source.empty())
                return source;
        }
    }

    {
        static const std::regex re(R"(var\s+a168c\s*=\s*'([^']+)')");
        std::smatch m;
        if (std::regex_search(html, m, re)) {
            std::string json = voe_decode(m[1].str());
            std::string source = json_string_field(json, "source");
            if (!source.empty())
                return source;
        }
    }

    {
        static const std::regex re(R"(['"]hls['"]\s*:\s*['"]([^'"]+)['"])");
        std::smatch m;
        if (std::regex_search(html, m, re))
            return replace_all(m[1].str(), "\\/", "/");
    }
    return {};
}

std::string encode_base(int index, int base)
{
    static const char *digits = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
    if (base <= 0)
        base = 10;
    std::string sb;
    int n = index;
    do {
        sb += digits[n % base];
        n /= base;
    } while (n > 0);
    std::reverse(sb.begin(), sb.end());
    return sb;
}

bool word_char(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

std::string replace_whole_word(std::string s, const std::string &token, const std::string &word)
{
    if (token.empty())
        return s;
    std::string out;
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        if (s.compare(i, token.size(), token) == 0 &&
            (i == 0 || !word_char(s[i - 1])) &&
            (i + token.size() >= s.size() || !word_char(s[i + token.size()]))) {
            out += word;
            i += token.size();
        } else {
            out += s[i++];
        }
    }
    return out;
}

std::string unpack_if_packed(const std::string &html)
{
    size_t start = html.find("eval(function(p,a,c,k,e,");
    if (start == std::string::npos)
        return {};
    std::string part = html.substr(start, 65536);
    static const std::regex re(
        R"(eval\(function\(p,a,c,k,e,[dr]\)\{[\s\S]*?\}\s*\(\s*'(.*?)',\s*(\d+),\s*(\d+),\s*'(.*?)'\.split\('\|'\))");
    std::smatch m;
    if (!std::regex_search(part, m, re))
        return {};
    std::string payload = m[1].str();
    int base = std::atoi(m[2].str().c_str());
    std::string words_str = m[4].str();

    std::vector<std::string> words;
    {
        size_t pos = 0;
        while (pos <= words_str.size()) {
            auto bar = words_str.find('|', pos);
            if (bar == std::string::npos) {
                words.push_back(words_str.substr(pos));
                break;
            }
            words.push_back(words_str.substr(pos, bar - pos));
            pos = bar + 1;
        }
    }

    std::string out = payload;
    for (int i = static_cast<int>(words.size()) - 1; i >= 0; --i) {
        if (words[i].empty())
            continue;
        out = replace_whole_word(out, encode_base(i, base), words[i]);
    }
    return out;
}

std::string generic(std::string html)
{
    std::string unpacked = unpack_if_packed(html);
    if (!unpacked.empty())
        html = std::move(unpacked);

    std::string cleaned = html;
    cleaned = replace_all(cleaned, "\\/", "/");
    cleaned = replace_all(cleaned, "\\u0026", "&");
    cleaned = replace_all(cleaned, "&amp;", "&");

    try {
        static const std::regex m3u8_re(R"(https?://[^\s'"<>\\]+?\.m3u8[^'"<>\s\\]*)");
        static const std::regex hls_re(R"(['"](hls|file|source|src)['"]\s*:\s*['"]([^'"]+\.m3u8[^'"]*)['"])");
        static const std::regex mp4_re(R"(https?://[^\s'"<>\\]+?\.mp4[^'"<>\s\\]*)");
        std::smatch m;
        if (std::regex_search(cleaned, m, m3u8_re))
            return m[0].str();
        if (std::regex_search(cleaned, m, hls_re))
            return m[2].str();
        if (std::regex_search(cleaned, m, mp4_re))
            return m[0].str();
    } catch (const std::regex_error &) {
    }
    return {};
}

} // namespace

Stream extractors_resolve(HttpClient &http, const std::string &hoster,
                          const std::string &embed_url, const std::string &referer)
{
    std::string name = to_lower(hoster);
    std::string url = embed_url;
    std::string html = http.text(url, referer);
    if (html.find("frameBridge") != std::string::npos ||
        html.find("episodeRedirectGate") != std::string::npos)
        throw NovaError("SerienStream verlangt ein Captcha. Bitte eine andere Quelle nutzen.");

    for (int hops = 0; hops < 4; ++hops) {
        std::string next = js_redirect(html);
        if (next.empty())
            break;
        std::string abs = url_absolute(url, next);
        if (abs.empty())
            break;
        url = abs;
        html = http.text(url, url);
    }

    std::string source;
    if (name.find("voe") != std::string::npos)
        source = decode_voe(html);
    if (source.empty())
        source = generic(html);
    if (source.empty())
        throw NovaError("Kein Stream gefunden.");

    std::string playback_referer = name.find("voe") != std::string::npos ? std::string() : url;
    return Stream{source, playback_referer};
}
