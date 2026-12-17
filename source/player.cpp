#include "player.h"

#include <cstdio>
#include <cstring>

namespace {

const char *kNovaUserAgent =
    "Mozilla/5.0 (Linux; Android 14; Pixel 8) AppleWebKit/537.36 "
    "(KHTML, like Gecko) Chrome/131.0.0.0 Mobile Safari/537.36";

} // namespace

NovaPlayer::NovaPlayer()
{
    handle = mpv_create();
    if (!handle) {
        std::printf("Nova: mpv_create fehlgeschlagen.\n");
        return;
    }

    // Einstellungen aus NXMP, angepasst fuer Nova.
    set_option(handle, "config", "no");
    set_option(handle, "terminal", "yes");
    set_option(handle, "msg-level", "all=warn");
    set_option(handle, "vo", "libmpv");
    set_option(handle, "ao", "hos");

    set_option(handle, "hwdec", "nvtegra");
    set_option(handle, "hwdec-codecs",
               "mpeg1video,mpeg2video,mpeg4,vc1,wmv3,h264,hevc,vp8,vp9,mjpeg");
    set_option(handle, "vd-lavc-threads", "4");
    set_option(handle, "vd-lavc-dr", "yes");

    set_option(handle, "audio-channels", "stereo");
    set_option(handle, "volume-max", "200");
    set_option(handle, "alang", "deu,ger,de,eng,en");
    set_option(handle, "slang", "deu,ger,de,eng,en");

    set_option(handle, "video-timing-offset", "0");
    set_option(handle, "interpolation", "no");
    set_option(handle, "scale", "bilinear");
    set_option(handle, "dscale", "bilinear");
    set_option(handle, "cscale", "bilinear");
    set_option(handle, "tscale", "oversample");
    set_option(handle, "correct-downscaling", "no");
    set_option(handle, "linear-downscaling", "no");
    set_option(handle, "sigmoid-upscaling", "no");
    set_option(handle, "hdr-compute-peak", "no");
    set_option(handle, "dither-depth", "no");
    set_option(handle, "deband", "no");

    set_option(handle, "demuxer-seekable-cache", "yes");
    set_option(handle, "demuxer-readahead-secs", "20");
    set_option(handle, "reset-on-next-file", "pause");
    set_option(handle, "image-display-duration", "inf");
    set_option(handle, "user-agent", kNovaUserAgent);
    set_option(handle, "tls-verify", "no");

    set_option(handle, "sub-border-size", "3");
    set_option(handle, "sub-shadow-offset", "1");
    set_option(handle, "sub-shadow-color", "0.0/0.0/0.0/0.25");

    int res = mpv_initialize(handle);
    if (res < 0) {
        std::printf("Nova: mpv_initialize: %s\n", mpv_error_string(res));
        mpv_terminate_destroy(handle);
        handle = nullptr;
        return;
    }

    version = get_string("mpv-version");
    ffmpeg = get_string("ffmpeg-version");
}

NovaPlayer::~NovaPlayer()
{
    if (handle) {
        mpv_terminate_destroy(handle);
        handle = nullptr;
    }
}

void NovaPlayer::set_option(mpv_handle *h, const char *name, const char *value)
{
    int res = mpv_set_option_string(h, name, value);
    if (res < 0)
        std::printf("Nova: mpv-Option %s: %s\n", name, mpv_error_string(res));
}

void NovaPlayer::load(const std::string &url, const std::string &referer)
{
    if (!handle || url.empty())
        return;

    error_text.clear();
    current_state = State::Loading;

    if (referer.empty())
        mpv_set_property_string(handle, "http-header-fields", "");
    else {
        std::string header = "Referer: " + referer;
        mpv_set_property_string(handle, "http-header-fields", header.c_str());
    }

    const char *cmd[] = {"loadfile", url.c_str(), NULL};
    mpv_command_async(handle, 0, cmd);
}

void NovaPlayer::stop()
{
    if (!handle)
        return;
    const char *cmd[] = {"stop", NULL};
    mpv_command_async(handle, 0, cmd);
    current_state = State::Idle;
}

void NovaPlayer::toggle_pause()
{
    if (!handle)
        return;
    int value = paused() ? 0 : 1;
    mpv_set_property(handle, "pause", MPV_FORMAT_FLAG, &value);
}

void NovaPlayer::seek_relative(double seconds)
{
    if (!handle)
        return;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%+g", seconds);
    const char *cmd[] = {"seek", buf, "relative", NULL};
    mpv_command_async(handle, 0, cmd);
}

void NovaPlayer::update()
{
    if (!handle)
        return;

    while (true) {
        mpv_event *ev = mpv_wait_event(handle, 0);
        if (!ev || ev->event_id == MPV_EVENT_NONE)
            break;

        switch (ev->event_id) {
        case MPV_EVENT_START_FILE:
            error_text.clear();
            current_state = State::Loading;
            break;
        case MPV_EVENT_FILE_LOADED:
            current_state = State::Playing;
            break;
        case MPV_EVENT_END_FILE: {
            auto *end = static_cast<mpv_event_end_file *>(ev->data);
            if (end->reason == MPV_END_FILE_REASON_EOF) {
                current_state = State::Ended;
            } else if (end->reason == MPV_END_FILE_REASON_ERROR) {
                current_state = State::Error;
                error_text = mpv_error_string(end->error);
            } else {
                current_state = State::Idle;
            }
            break;
        }
        default:
            break;
        }
    }
}

bool NovaPlayer::get_flag(const char *name, bool fallback) const
{
    if (!handle)
        return fallback;
    int value = 0;
    if (mpv_get_property(handle, name, MPV_FORMAT_FLAG, &value) < 0)
        return fallback;
    return value != 0;
}

double NovaPlayer::get_double(const char *name) const
{
    if (!handle)
        return 0.0;
    double value = 0.0;
    if (mpv_get_property(handle, name, MPV_FORMAT_DOUBLE, &value) < 0)
        return 0.0;
    return value;
}

std::string NovaPlayer::get_string(const char *name) const
{
    if (!handle)
        return {};
    char *value = mpv_get_property_string(handle, name);
    if (!value)
        return {};
    std::string out(value);
    mpv_free(value);
    return out;
}

bool NovaPlayer::paused() const { return get_flag("pause", false); }

double NovaPlayer::time_pos() const { return get_double("time-pos"); }

double NovaPlayer::duration() const { return get_double("duration"); }
