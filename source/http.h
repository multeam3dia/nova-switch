#pragma once

#include <functional>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

class NovaError : public std::runtime_error {
public:
    explicit NovaError(const std::string &message) : std::runtime_error(message) {}
};

class HttpError : public NovaError {
public:
    HttpError(int code, const std::string &url);
    int code() const { return status_code; }

private:
    int status_code;
};

// Kleiner HTTP/HTTPS-Client auf Basis von mbedTLS (devkitPro-curl hat kein TLS).
class HttpClient {
public:
    HttpClient();

    std::string text(const std::string &url, const std::string &referer = "",
                     const std::string &accept = "");
    std::string post_json(const std::string &url, const std::string &body,
                          const std::string &referer, const std::string &csrf);
    std::string post_form(const std::string &url,
                          const std::vector<std::pair<std::string, std::string>> &fields,
                          const std::string &referer);
    // Liefert (endgueltige URL, Inhalt).
    std::pair<std::string, std::string> follow(const std::string &url,
                                               const std::string &referer = "");
    std::vector<unsigned char> bytes(const std::string &url,
                                     const std::string &referer = "");
    // Laedt eine Datei direkt in eine Datei auf der SD-Karte (ohne sie
    // komplett im Speicher zu halten). Liefert die geschriebene Groesse.
    long long download_file(const std::string &url, const std::string &path,
                            const std::function<void(long long, long long)> &progress = {});

private:
    struct Response {
        int status = 0;
        std::string final_url;
        std::string body;
        long long downloaded = 0;
    };

    Response request(const std::string &method, const std::string &url,
                     const std::string &body,
                     const std::map<std::string, std::string> &headers,
                     bool follow_redirects,
                     const std::function<void(const char *, size_t)> &sink = {},
                     const std::function<void(long long, long long)> &progress = {});

    void store_cookies(const std::string &host, const std::vector<std::string> &set_cookies);
    std::string cookie_header(const std::string &host);

    std::mutex request_mutex;
    std::mutex cookie_mutex;
    std::map<std::string, std::map<std::string, std::string>> cookies;
};

std::string to_lower(std::string s);
std::string trim_str(const std::string &s);
std::string url_encode(const std::string &s);
std::string url_absolute(const std::string &base, const std::string &href);
