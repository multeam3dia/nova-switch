#include "http.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

namespace {

const char *kUserAgent =
    "Mozilla/5.0 (Linux; Android 14; Pixel 8) AppleWebKit/537.36 "
    "(KHTML, like Gecko) Chrome/131.0.0.0 Mobile Safari/537.36";

const char *kAcceptHtml =
    "text/html,application/xhtml+xml,application/json;q=0.9,*/*;q=0.8";

std::once_flag g_ca_once;
mbedtls_x509_crt g_ca;
bool g_ca_ok = false;

void init_ca()
{
    mbedtls_x509_crt_init(&g_ca);
    int rc = mbedtls_x509_crt_parse_file(&g_ca, "romfs:/cacert.pem");
    g_ca_ok = rc >= 0;
}

struct ParsedUrl {
    bool tls = false;
    std::string scheme;
    std::string host;
    std::string port;
    std::string path;
};

bool parse_url(const std::string &url, ParsedUrl &out)
{
    auto p = url.find("://");
    if (p == std::string::npos)
        return false;
    out.scheme = to_lower(url.substr(0, p));
    if (out.scheme != "http" && out.scheme != "https")
        return false;
    out.tls = out.scheme == "https";

    std::string rest = url.substr(p + 3);
    auto slash = rest.find('/');
    std::string authority = slash == std::string::npos ? rest : rest.substr(0, slash);
    out.path = slash == std::string::npos ? "/" : rest.substr(slash);

    auto hash = out.path.find('#');
    if (hash != std::string::npos)
        out.path = out.path.substr(0, hash);

    out.host = authority;
    out.port = out.tls ? "443" : "80";
    auto colon = authority.rfind(':');
    if (colon != std::string::npos) {
        out.host = authority.substr(0, colon);
        out.port = authority.substr(colon + 1);
    }
    return !out.host.empty() && !out.path.empty();
}

std::string url_host(const std::string &url)
{
    ParsedUrl parsed;
    if (!parse_url(url, parsed))
        return {};
    return parsed.host;
}

int ssl_send(void *ctx, const unsigned char *buf, size_t len)
{
    int fd = *static_cast<int *>(ctx);
    int r = send(fd, buf, len, 0);
    if (r < 0)
        return (errno == EAGAIN || errno == EWOULDBLOCK) ? MBEDTLS_ERR_SSL_WANT_WRITE
                                                         : MBEDTLS_ERR_NET_SEND_FAILED;
    if (r == 0)
        return MBEDTLS_ERR_NET_CONN_RESET;
    return r;
}

int ssl_recv(void *ctx, unsigned char *buf, size_t len)
{
    int fd = *static_cast<int *>(ctx);
    int r = recv(fd, buf, len, 0);
    if (r < 0)
        return (errno == EAGAIN || errno == EWOULDBLOCK) ? MBEDTLS_ERR_SSL_WANT_READ
                                                         : MBEDTLS_ERR_NET_RECV_FAILED;
    return r;
}

struct Connection {
    int fd = -1;
    bool tls = false;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context ctr_drbg;

    ~Connection()
    {
        if (tls) {
            mbedtls_ssl_close_notify(&ssl);
            mbedtls_ssl_free(&ssl);
            mbedtls_ssl_config_free(&conf);
            mbedtls_ctr_drbg_free(&ctr_drbg);
            mbedtls_entropy_free(&entropy);
        }
        if (fd >= 0)
            close(fd);
    }

    void connect_tcp(const ParsedUrl &url)
    {
        addrinfo hints {};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_protocol = IPPROTO_TCP;

        addrinfo *res = nullptr;
        int grc = getaddrinfo(url.host.c_str(), url.port.c_str(), &hints, &res);
        if (grc != 0 || !res) {
            if (res)
                freeaddrinfo(res);
            throw NovaError("Kein Netz. Bitte die Verbindung prüfen.");
        }

        for (addrinfo *ai = res; ai; ai = ai->ai_next) {
            fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
            if (fd < 0)
                continue;
            timeval tv {};
            tv.tv_sec = 20;
            setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
            setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
            if (connect(fd, ai->ai_addr, ai->ai_addrlen) == 0)
                break;
            close(fd);
            fd = -1;
        }
        freeaddrinfo(res);

        if (fd < 0)
            throw NovaError("Keine Verbindung zur Seite.");
    }

    void close_all()
    {
        if (tls) {
            mbedtls_ssl_close_notify(&ssl);
            mbedtls_ssl_free(&ssl);
            mbedtls_ssl_config_free(&conf);
            mbedtls_ctr_drbg_free(&ctr_drbg);
            mbedtls_entropy_free(&entropy);
            tls = false;
        }
        if (fd >= 0) {
            close(fd);
            fd = -1;
        }
    }

    void start_tls(const ParsedUrl &url, bool verify)
    {
        mbedtls_ssl_init(&ssl);
        mbedtls_ssl_config_init(&conf);
        mbedtls_entropy_init(&entropy);
        mbedtls_ctr_drbg_init(&ctr_drbg);
        tls = true;

        const char *pers = "nova";
        if (mbedtls_ctr_drbg_seed(&ctr_drbg, mbedtls_entropy_func, &entropy,
                                  reinterpret_cast<const unsigned char *>(pers),
                                  std::strlen(pers)) != 0)
            throw NovaError("Die Verbindung ist nicht sicher.");

        if (mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT,
                                        MBEDTLS_SSL_TRANSPORT_STREAM,
                                        MBEDTLS_SSL_PRESET_DEFAULT) != 0)
            throw NovaError("Die Verbindung ist nicht sicher.");

        std::call_once(g_ca_once, init_ca);
        if (verify && g_ca_ok) {
            mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
            mbedtls_ssl_conf_ca_chain(&conf, &g_ca, nullptr);
        } else {
            mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_NONE);
        }
        mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &ctr_drbg);

        if (mbedtls_ssl_setup(&ssl, &conf) != 0)
            throw NovaError("Die Verbindung ist nicht sicher.");
        mbedtls_ssl_set_hostname(&ssl, url.host.c_str());
        mbedtls_ssl_set_bio(&ssl, &fd, ssl_send, ssl_recv, nullptr);

        for (;;) {
            int rc = mbedtls_ssl_handshake(&ssl);
            if (rc == 0)
                break;
            if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE)
                continue;
            throw NovaError("Die Verbindung ist nicht sicher.");
        }
    }

    void open(const ParsedUrl &url)
    {
        connect_tcp(url);
        if (!url.tls)
            return;
        try {
            start_tls(url, true);
        } catch (const NovaError &) {
            // Zertifikatspruefung fehlgeschlagen (z. B. falsche Uhrzeit auf
            // der Konsole): ohne Pruefung weiter, wie beim Player auch.
            close_all();
            connect_tcp(url);
            start_tls(url, false);
        }
    }

    void write_all(const std::string &data)
    {
        size_t off = 0;
        while (off < data.size()) {
            if (tls) {
                int rc = mbedtls_ssl_write(&ssl,
                                           reinterpret_cast<const unsigned char *>(data.data() + off),
                                           data.size() - off);
                if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE)
                    continue;
                if (rc <= 0)
                    throw NovaError("Keine Verbindung zur Seite.");
                off += static_cast<size_t>(rc);
            } else {
                ssize_t rc = send(fd, data.data() + off, data.size() - off, 0);
                if (rc < 0) {
                    if (errno == EAGAIN || errno == EWOULDBLOCK)
                        throw NovaError("Die Antwort dauert zu lange.");
                    throw NovaError("Keine Verbindung zur Seite.");
                }
                if (rc == 0)
                    throw NovaError("Keine Verbindung zur Seite.");
                off += static_cast<size_t>(rc);
            }
        }
    }

    // false = Verbindung beendet.
    bool read_some(char *buf, size_t cap, size_t &got)
    {
        for (;;) {
            if (tls) {
                int rc = mbedtls_ssl_read(&ssl, reinterpret_cast<unsigned char *>(buf), cap);
                if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE)
                    continue;
                if (rc == 0 || rc == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) {
                    got = 0;
                    return false;
                }
                if (rc < 0)
                    throw NovaError("Die Verbindung wurde unterbrochen.");
                got = static_cast<size_t>(rc);
                return true;
            } else {
                ssize_t rc = recv(fd, buf, cap, 0);
                if (rc < 0) {
                    if (errno == EAGAIN || errno == EWOULDBLOCK)
                        throw NovaError("Die Antwort dauert zu lange.");
                    throw NovaError("Die Verbindung wurde unterbrochen.");
                }
                if (rc == 0) {
                    got = 0;
                    return false;
                }
                got = static_cast<size_t>(rc);
                return true;
            }
        }
    }
};

bool starts_with_ci(const std::string &s, const char *prefix)
{
    size_t n = std::strlen(prefix);
    if (s.size() < n)
        return false;
    return to_lower(s.substr(0, n)) == to_lower(std::string(prefix));
}

std::string header_get(const std::map<std::string, std::string> &headers, const char *name)
{
    std::string key = to_lower(std::string(name));
    for (const auto &kv : headers) {
        if (to_lower(kv.first) == key)
            return kv.second;
    }
    return {};
}

// Dekodiert einen Chunked-Body. complete wird true, wenn der letzte Chunk da ist.
std::string decode_chunked(const std::string &raw, bool &complete)
{
    complete = false;
    std::string out;
    size_t pos = 0;
    while (true) {
        auto line_end = raw.find("\r\n", pos);
        if (line_end == std::string::npos)
            break;
        std::string len_str = raw.substr(pos, line_end - pos);
        auto semi = len_str.find(';');
        if (semi != std::string::npos)
            len_str = len_str.substr(0, semi);
        char *endp = nullptr;
        long chunk = std::strtol(len_str.c_str(), &endp, 16);
        if (chunk < 0 || endp == len_str.c_str())
            return out;
        pos = line_end + 2;
        if (chunk == 0) {
            complete = true;
            break;
        }
        if (raw.size() < pos + static_cast<size_t>(chunk) + 2)
            break;
        out.append(raw, pos, static_cast<size_t>(chunk));
        pos += static_cast<size_t>(chunk) + 2;
    }
    return out;
}

std::string normalize_path(const std::string &path)
{
    std::string p = path;
    std::string query;
    auto qpos = p.find('?');
    if (qpos != std::string::npos) {
        query = p.substr(qpos);
        p = p.substr(0, qpos);
    }
    std::vector<std::string> parts;
    size_t i = 0;
    while (i <= p.size()) {
        auto j = p.find('/', i);
        if (j == std::string::npos)
            j = p.size();
        std::string seg = p.substr(i, j - i);
        if (seg == "..") {
            if (!parts.empty())
                parts.pop_back();
        } else if (!seg.empty() && seg != ".") {
            parts.push_back(seg);
        }
        i = j + 1;
    }
    std::string out = "/";
    for (size_t k = 0; k < parts.size(); ++k) {
        if (k)
            out += "/";
        out += parts[k];
    }
    return out + query;
}

} // namespace

HttpError::HttpError(int code, const std::string &url) : NovaError([&]() {
        switch (code) {
        case 401:
        case 403:
            return std::string("Die Seite ist gerade gesperrt.");
        case 404:
            return std::string("Die Seite wurde nicht gefunden.");
        case 408:
        case 504:
            return std::string("Die Antwort dauert zu lange.");
        case 429:
            return std::string("Zu viele Anfragen. Bitte kurz warten.");
        default:
            if (code >= 500 && code <= 599)
                return std::string("Die Seite hat gerade ein Problem.");
            return std::string("Die Seite antwortet mit Fehler ") + std::to_string(code) + ".";
        }
    }()),
    status_code(code)
{
    (void)url;
}

HttpClient::HttpClient() = default;

std::string HttpClient::cookie_header(const std::string &host)
{
    std::lock_guard<std::mutex> lock(cookie_mutex);
    std::string out;
    std::string lower_host = to_lower(host);
    for (const auto &service : cookies) {
        const std::string &domain = service.first;
        bool match = lower_host == domain ||
                     (lower_host.size() > domain.size() &&
                      lower_host.compare(lower_host.size() - domain.size(), domain.size(), domain) == 0 &&
                      lower_host[lower_host.size() - domain.size() - 1] == '.');
        if (!match)
            continue;
        for (const auto &kv : service.second) {
            if (!out.empty())
                out += "; ";
            out += kv.first + "=" + kv.second;
        }
    }
    return out;
}

void HttpClient::store_cookies(const std::string &host,
                               const std::vector<std::string> &set_cookies)
{
    std::lock_guard<std::mutex> lock(cookie_mutex);
    std::string lower_host = to_lower(host);
    for (const auto &line : set_cookies) {
        auto semi = line.find(';');
        std::string pair = (semi == std::string::npos ? line : line.substr(0, semi));
        auto eq = pair.find('=');
        if (eq == std::string::npos)
            continue;
        std::string name = trim_str(pair.substr(0, eq));
        std::string value = trim_str(pair.substr(eq + 1));
        if (name.empty())
            continue;

        std::string domain = lower_host;
        // Domain-Attribut beachten.
        size_t pos = 0;
        while (pos < line.size()) {
            auto next = line.find(';', pos);
            if (next == std::string::npos)
                next = line.size();
            std::string part = trim_str(line.substr(pos, next - pos));
            if (starts_with_ci(part, "domain=")) {
                std::string d = to_lower(trim_str(part.substr(7)));
                while (!d.empty() && d[0] == '.')
                    d.erase(d.begin());
                if (!d.empty())
                    domain = d;
            }
            pos = next + 1;
        }
        cookies[domain][name] = value;
    }
}

HttpClient::Response HttpClient::request(const std::string &method,
                                         const std::string &url,
                                         const std::string &body,
                                         const std::map<std::string, std::string> &headers,
                                         bool follow_redirects,
                                         const std::function<void(const char *, size_t)> &sink,
                                         const std::function<void(long long, long long)> &progress)
{
    std::lock_guard<std::mutex> request_lock(request_mutex);
    std::string cur_url = url;
    std::string cur_method = method;
    std::string cur_body = body;
    std::map<std::string, std::string> cur_headers = headers;

    for (int hop = 0; hop < 9; ++hop) {
        ParsedUrl parsed;
        if (!parse_url(cur_url, parsed))
            throw NovaError("Die Adresse ist ungueltig.");

        Connection conn;
        conn.open(parsed);

        std::string req = cur_method + " " + parsed.path + " HTTP/1.1\r\n";
        req += "Host: " + parsed.host;
        if ((parsed.tls && parsed.port != "443") || (!parsed.tls && parsed.port != "80"))
            req += ":" + parsed.port;
        req += "\r\n";
        req += std::string("User-Agent: ") + kUserAgent + "\r\n";
        std::string accept = header_get(cur_headers, "Accept");
        req += "Accept: " + (accept.empty() ? std::string(kAcceptHtml) : accept) + "\r\n";
        req += "Accept-Language: de-DE,de;q=0.9,en;q=0.6\r\n";
        req += "Connection: close\r\n";
        std::string referer = header_get(cur_headers, "Referer");
        if (!referer.empty())
            req += "Referer: " + referer + "\r\n";
        std::string cookie = cookie_header(parsed.host);
        if (!cookie.empty())
            req += "Cookie: " + cookie + "\r\n";
        if (cur_method == "POST") {
            std::string ctype = header_get(cur_headers, "Content-Type");
            req += "Content-Type: " + (ctype.empty() ? std::string("application/x-www-form-urlencoded") : ctype) + "\r\n";
            req += "Content-Length: " + std::to_string(cur_body.size()) + "\r\n";
            std::string csrf = header_get(cur_headers, "X-CSRF-TOKEN");
            if (!csrf.empty())
                req += "X-CSRF-TOKEN: " + csrf + "\r\n";
            std::string xhr = header_get(cur_headers, "X-Requested-With");
            if (!xhr.empty())
                req += "X-Requested-With: " + xhr + "\r\n";
        }
        req += "\r\n";
        if (cur_method == "POST")
            req += cur_body;

        conn.write_all(req);

        std::string raw;
        char buf[8192];
        const size_t kMaxBody = 32u * 1024u * 1024u;
        size_t header_end = std::string::npos;

        while (header_end == std::string::npos) {
            size_t got = 0;
            if (!conn.read_some(buf, sizeof(buf), got) || raw.size() > 256 * 1024)
                throw NovaError("Die Verbindung wurde unterbrochen.");
            raw.append(buf, got);
            header_end = raw.find("\r\n\r\n");
        }

        std::string head = raw.substr(0, header_end);
        std::string body_raw = raw.substr(header_end + 4);

        int status = 0;
        {
            auto sp = head.find(' ');
            if (sp != std::string::npos)
                status = std::atoi(head.c_str() + sp + 1);
        }

        std::map<std::string, std::string> resp_headers;
        std::vector<std::string> set_cookies;
        size_t pos = head.find("\r\n");
        if (pos != std::string::npos) {
            pos += 2;
            while (pos < head.size()) {
                auto next = head.find("\r\n", pos);
                std::string line = next == std::string::npos ? head.substr(pos)
                                                             : head.substr(pos, next - pos);
                auto colon = line.find(':');
                if (colon != std::string::npos) {
                    std::string name = to_lower(trim_str(line.substr(0, colon)));
                    std::string value = trim_str(line.substr(colon + 1));
                    if (name == "set-cookie")
                        set_cookies.push_back(value);
                    else if (resp_headers.find(name) == resp_headers.end())
                        resp_headers[name] = value;
                }
                if (next == std::string::npos)
                    break;
                pos = next + 2;
            }
        }
        store_cookies(parsed.host, set_cookies);

        bool chunked = to_lower(header_get(resp_headers, "Transfer-Encoding")).find("chunked") !=
                       std::string::npos;
        long content_length = -1;
        {
            std::string cl = header_get(resp_headers, "Content-Length");
            if (!cl.empty())
                content_length = std::strtol(cl.c_str(), nullptr, 10);
        }

        std::string decoded;
        long long downloaded = 0;
        const bool stream_to_sink = sink && status >= 200 && status < 300 && !chunked &&
                                    content_length >= 0;
        if (stream_to_sink) {
            if (content_length > 128ll * 1024ll * 1024ll)
                throw NovaError("Die Datei ist zu gross.");
            size_t written = 0;
            size_t initial = std::min(body_raw.size(), static_cast<size_t>(content_length));
            if (initial > 0) {
                sink(body_raw.data(), initial);
                written = initial;
            }
            if (progress)
                progress(static_cast<long long>(written), content_length);
            while (written < static_cast<size_t>(content_length)) {
                size_t got = 0;
                if (!conn.read_some(buf, sizeof(buf), got) || got == 0)
                    break;
                size_t take = std::min(got, static_cast<size_t>(content_length) - written);
                if (take > 0) {
                    sink(buf, take);
                    written += take;
                }
                if (progress)
                    progress(static_cast<long long>(written), content_length);
            }
            if (written < static_cast<size_t>(content_length))
                throw NovaError("Der Download wurde unterbrochen.");
            downloaded = written;
        } else if (chunked || content_length >= 0) {
            for (;;) {
                if (chunked) {
                    bool complete = false;
                    decoded = decode_chunked(body_raw, complete);
                    if (complete)
                        break;
                } else if (static_cast<long>(body_raw.size()) >= content_length) {
                    decoded = body_raw.substr(0, static_cast<size_t>(content_length));
                    break;
                }
                if (body_raw.size() > kMaxBody)
                    break;
                size_t got = 0;
                if (!conn.read_some(buf, sizeof(buf), got)) {
                    decoded = chunked ? decode_chunked(body_raw, chunked) : body_raw;
                    break;
                }
                body_raw.append(buf, got);
            }
        } else {
            for (;;) {
                if (body_raw.size() > kMaxBody)
                    break;
                size_t got = 0;
                if (!conn.read_some(buf, sizeof(buf), got))
                    break;
                body_raw.append(buf, got);
            }
            decoded = body_raw;
        }
        if (sink && status >= 200 && status < 300 && !stream_to_sink) {
            if (!decoded.empty())
                sink(decoded.data(), decoded.size());
            downloaded = static_cast<long long>(decoded.size());
            if (progress)
                progress(downloaded, downloaded);
        }

        std::string location = header_get(resp_headers, "Location");
        if (follow_redirects && !location.empty() &&
            (status == 301 || status == 302 || status == 303 || status == 307 || status == 308)) {
            cur_url = url_absolute(cur_url, location);
            if (status == 303 || ((status == 301 || status == 302) && cur_method == "POST")) {
                cur_method = "GET";
                cur_body.clear();
                cur_headers.erase("Content-Type");
            }
            continue;
        }

        if (status < 200 || status >= 300)
            throw HttpError(status, cur_url);

        return Response{status, cur_url, decoded, downloaded};
    }

    throw NovaError("Zu viele Weiterleitungen.");
}

std::string HttpClient::text(const std::string &url, const std::string &referer,
                             const std::string &accept)
{
    std::map<std::string, std::string> headers;
    if (!referer.empty())
        headers["Referer"] = referer;
    if (!accept.empty())
        headers["Accept"] = accept;
    return request("GET", url, "", headers, true).body;
}

long long HttpClient::download_file(const std::string &url, const std::string &path,
                                    const std::function<void(long long, long long)> &progress)
{
    FILE *f = std::fopen(path.c_str(), "wb");
    if (!f)
        throw NovaError("Die Update-Datei kann nicht gespeichert werden.");
    bool failed = false;
    std::string error_text;
    long long written = 0;
    try {
        std::map<std::string, std::string> headers;
        headers["Accept"] = "application/octet-stream";
        Response r = request(
            "GET", url, "", headers, true,
            [f](const char *data, size_t len) {
                if (len == 0)
                    return;
                if (std::fwrite(data, 1, len, f) != len)
                    throw NovaError("Die Update-Datei kann nicht gespeichert werden.");
            },
            progress);
        written = r.downloaded;
    } catch (const std::exception &e) {
        failed = true;
        error_text = e.what() ? e.what() : "";
    } catch (...) {
        failed = true;
    }
    if (std::fclose(f) != 0)
        failed = true;
    if (failed) {
        std::remove(path.c_str());
        throw NovaError(error_text.empty() ? std::string("Der Download hat nicht geklappt.")
                                           : error_text);
    }
    return written;
}

std::pair<std::string, std::string> HttpClient::follow(const std::string &url,
                                                       const std::string &referer)
{
    std::map<std::string, std::string> headers;
    if (!referer.empty())
        headers["Referer"] = referer;
    Response r = request("GET", url, "", headers, true);
    return {r.final_url, r.body};
}

std::vector<unsigned char> HttpClient::bytes(const std::string &url,
                                             const std::string &referer)
{
    std::map<std::string, std::string> headers;
    if (!referer.empty())
        headers["Referer"] = referer;
    headers["Accept"] = "image/*,*/*;q=0.8";
    Response r = request("GET", url, "", headers, true);
    return std::vector<unsigned char>(r.body.begin(), r.body.end());
}

std::string HttpClient::post_json(const std::string &url, const std::string &body,
                                  const std::string &referer, const std::string &csrf)
{
    std::map<std::string, std::string> headers;
    headers["Accept"] = "application/json, text/plain, */*";
    headers["Content-Type"] = "application/json";
    if (!referer.empty())
        headers["Referer"] = referer;
    if (!csrf.empty())
        headers["X-CSRF-TOKEN"] = csrf;
    headers["X-Requested-With"] = "XMLHttpRequest";
    return request("POST", url, body, headers, true).body;
}

std::string HttpClient::post_form(const std::string &url,
                                  const std::vector<std::pair<std::string, std::string>> &fields,
                                  const std::string &referer)
{
    std::string body;
    for (const auto &kv : fields) {
        if (!body.empty())
            body += "&";
        body += url_encode(kv.first) + "=" + url_encode(kv.second);
    }
    std::map<std::string, std::string> headers;
    headers["Content-Type"] = "application/x-www-form-urlencoded";
    if (!referer.empty())
        headers["Referer"] = referer;
    return request("POST", url, body, headers, true).body;
}

std::string to_lower(std::string s)
{
    for (char &c : s) {
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

std::string trim_str(const std::string &s)
{
    size_t a = 0;
    size_t b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n'))
        ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n'))
        --b;
    return s.substr(a, b - a);
}

std::string url_encode(const std::string &s)
{
    static const char *hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

std::string url_absolute(const std::string &base, const std::string &href_raw)
{
    std::string href = trim_str(href_raw);
    if (href.empty())
        return {};
    if (starts_with_ci(href, "http://") || starts_with_ci(href, "https://"))
        return href;

    ParsedUrl b;
    if (!parse_url(base, b))
        return href;

    std::string origin = b.scheme + "://" + b.host;
    if ((b.tls && b.port != "443") || (!b.tls && b.port != "80"))
        origin += ":" + b.port;

    if (href.rfind("//", 0) == 0)
        return b.scheme + ":" + href;

    std::string base_path = b.path;
    auto q = base_path.find('?');
    std::string base_no_query = q == std::string::npos ? base_path : base_path.substr(0, q);

    if (href[0] == '#')
        return origin + base_path + href;
    if (href[0] == '?')
        return origin + base_no_query + href;
    if (href[0] == '/')
        return origin + normalize_path(href);

    auto slash = base_no_query.rfind('/');
    std::string dir = slash == std::string::npos ? "/" : base_no_query.substr(0, slash + 1);
    return origin + normalize_path(dir + href);
}
