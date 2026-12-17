// Kleiner mpv-Wrapper fuer Nova.
// Die mpv-Einstellungen sind an NXMP (GPL-3.0) angelehnt.

#pragma once

#include <mpv/client.h>

#include <string>

class NovaPlayer {
public:
    enum class State { Idle, Loading, Playing, Ended, Error };

    NovaPlayer();
    ~NovaPlayer();

    NovaPlayer(const NovaPlayer &) = delete;
    NovaPlayer &operator=(const NovaPlayer &) = delete;

    bool ok() const { return handle != nullptr; }
    mpv_handle *get_handle() const { return handle; }

    const std::string &mpv_version() const { return version; }
    const std::string &ffmpeg_version() const { return ffmpeg; }

    void load(const std::string &url, const std::string &referer = "");
    void stop();
    void toggle_pause();
    void seek_relative(double seconds);

    void update();

    State state() const { return current_state; }
    const std::string &error() const { return error_text; }
    bool paused() const;
    double time_pos() const;
    double duration() const;

private:
    static void set_option(mpv_handle *h, const char *name, const char *value);
    bool get_flag(const char *name, bool fallback) const;
    double get_double(const char *name) const;
    std::string get_string(const char *name) const;

    mpv_handle *handle = nullptr;
    State current_state = State::Idle;
    std::string error_text;
    std::string version;
    std::string ffmpeg;
};
