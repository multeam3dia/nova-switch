#pragma once

#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "render.h"

// Laedt Poster im Hintergrund herunter und erzeugt die Texturen im
// Main-Thread.
class ImageStore {
public:
    explicit ImageStore(NovaRenderer &renderer);
    ~ImageStore();

    ImageStore(const ImageStore &) = delete;
    ImageStore &operator=(const ImageStore &) = delete;

    // Main-Thread, vor dem Zeichnen eines Frames aufrufen.
    void update();
    void prefetch(const std::vector<std::string> &urls);
    void shutdown();

    // Liefert die fertige Textur oder nullptr.
    const Texture *get(const std::string &url);

private:
    struct Entry {
        int status = 0; // 0 = neu, 1 = laedt, 2 = Bytes da, 3 = Fehler, 4 = Textur da
        std::vector<unsigned char> bytes;
        std::unique_ptr<Texture> tex;
    };

    void ensure(const std::string &url);
    void worker_loop();
    void evict_one(const std::string &keep);

    NovaRenderer &renderer;
    std::mutex mtx;
    std::condition_variable cv;
    std::map<std::string, std::shared_ptr<Entry>> entries;
    std::vector<std::string> queue;
    std::vector<std::string> lru;
    bool stopping = false;
    std::thread worker;
};
