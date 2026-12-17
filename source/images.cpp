#include "images.h"

#include "http.h"

#include <algorithm>
#include <cstdio>

#include "stb_image.h"

namespace {
constexpr size_t kMaxPosterBytes = 6u * 1024u * 1024u;
constexpr size_t kMaxTextures = 40;
} // namespace

ImageStore::ImageStore(NovaRenderer &renderer_) : renderer(renderer_)
{
    worker = std::thread(&ImageStore::worker_loop, this);
}

ImageStore::~ImageStore()
{
    shutdown();
}

void ImageStore::ensure(const std::string &url)
{
    if (url.empty())
        return;
    std::lock_guard<std::mutex> lock(mtx);
    auto it = entries.find(url);
    if (it != entries.end()) {
        if (it->second->status == 0) {
            it->second->status = 1;
            queue.push_back(url);
            cv.notify_one();
        }
        return;
    }
    auto entry = std::make_shared<Entry>();
    entry->status = 1;
    entries[url] = entry;
    queue.push_back(url);
    cv.notify_one();
}

void ImageStore::prefetch(const std::vector<std::string> &urls)
{
    for (const auto &u : urls)
        ensure(u);
}

const Texture *ImageStore::get(const std::string &url)
{
    if (url.empty())
        return nullptr;
    ensure(url);
    std::lock_guard<std::mutex> lock(mtx);
    auto it = entries.find(url);
    if (it == entries.end() || !it->second->tex)
        return nullptr;
    auto lru_it = std::find(lru.begin(), lru.end(), url);
    if (lru_it != lru.end())
        lru.erase(lru_it);
    lru.push_back(url);
    return it->second->tex.get();
}

void ImageStore::evict_one(const std::string &keep)
{
    for (const auto &u : lru) {
        if (u == keep)
            continue;
        auto it = entries.find(u);
        if (it == entries.end() || !it->second->tex)
            continue;
        Entry &e = *it->second;
        renderer.unregister_texture(*e.tex);
        e.tex.reset();
        e.status = 0;
        lru.erase(std::find(lru.begin(), lru.end(), u));
        return;
    }
}

void ImageStore::update()
{
    std::vector<std::string> ready;
    {
        std::lock_guard<std::mutex> lock(mtx);
        for (auto &kv : entries) {
            if (kv.second->status == 2)
                ready.push_back(kv.first);
        }
    }

    for (const auto &url : ready) {
        std::vector<unsigned char> bytes;
        {
            std::lock_guard<std::mutex> lock(mtx);
            auto it = entries.find(url);
            if (it == entries.end() || it->second->status != 2)
                continue;
            bytes = std::move(it->second->bytes);
        }
        int w = 0, h = 0, comp = 0;
        unsigned char *pixels = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()),
                                                      &w, &h, &comp, 4);
        if (!pixels || w <= 0 || h <= 0 || w > 2048 || h > 2048) {
            if (pixels)
                stbi_image_free(pixels);
            std::lock_guard<std::mutex> lock(mtx);
            auto it = entries.find(url);
            if (it != entries.end() && !it->second->tex)
                it->second->status = 3;
            continue;
        }

        bool have_room = false;
        {
            std::lock_guard<std::mutex> lock(mtx);
            size_t active = 0;
            for (const auto &kv : entries) {
                if (kv.second->tex)
                    ++active;
            }
            have_room = active < kMaxTextures;
        }
        if (!have_room)
            evict_one(url);

        Texture tex = renderer.load_texture_from_mem(pixels, w, h, 4, DkImageFormat_RGBA8_Unorm);
        stbi_image_free(pixels);
        if (tex.id == static_cast<DkResHandle>(-1)) {
            std::lock_guard<std::mutex> lock(mtx);
            auto it = entries.find(url);
            if (it != entries.end() && !it->second->tex)
                it->second->status = 3;
            continue;
        }

        std::lock_guard<std::mutex> lock(mtx);
        auto it = entries.find(url);
        if (it == entries.end()) {
            renderer.unregister_texture(tex);
            continue;
        }
        Entry &e = *it->second;
        e.tex = std::make_unique<Texture>(std::move(tex));
        e.status = 4;
        e.bytes.clear();
        lru.erase(std::remove(lru.begin(), lru.end(), url), lru.end());
        lru.push_back(url);
    }
}

void ImageStore::worker_loop()
{
    HttpClient http;
    for (;;) {
        std::string url;
        {
            std::unique_lock<std::mutex> lock(mtx);
            cv.wait(lock, [&]() { return stopping || !queue.empty(); });
            if (stopping && queue.empty())
                return;
            url = queue.front();
            queue.erase(queue.begin());
        }

        std::vector<unsigned char> data;
        bool ok = false;
        try {
            data = http.bytes(url);
            ok = !data.empty() && data.size() <= kMaxPosterBytes;
        } catch (...) {
            ok = false;
        }

        std::lock_guard<std::mutex> lock(mtx);
        auto it = entries.find(url);
        if (it == entries.end())
            continue;
        Entry &e = *it->second;
        if (ok) {
            e.bytes = std::move(data);
            e.status = 2;
        } else {
            e.status = 3;
        }
    }
}

void ImageStore::shutdown()
{
    {
        std::lock_guard<std::mutex> lock(mtx);
        if (stopping)
            return;
        stopping = true;
        queue.clear();
    }
    cv.notify_all();
    if (worker.joinable())
        worker.join();

    std::lock_guard<std::mutex> lock(mtx);
    for (auto &kv : entries) {
        Entry &e = *kv.second;
        if (e.tex) {
            renderer.unregister_texture(*e.tex);
            e.tex.reset();
        }
        e.bytes.clear();
        e.status = 3;
    }
    lru.clear();
}
