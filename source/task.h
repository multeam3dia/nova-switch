#pragma once

#include <atomic>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

// Fuehrt eine Funktion in einem Hintergrund-Thread aus und liefert das
// Ergebnis spaeter im Main-Thread ab.
template <typename T>
class AsyncResult {
public:
    AsyncResult() : state(std::make_shared<State>()) {}

    void start(std::function<T()> fn)
    {
        auto s = state;
        s->status.store(1);
        std::thread([s, fn = std::move(fn)]() {
            try {
                T value = fn();
                {
                    std::lock_guard<std::mutex> lock(s->mtx);
                    s->value = std::move(value);
                }
                s->status.store(2);
            } catch (const std::exception &e) {
                {
                    std::lock_guard<std::mutex> lock(s->mtx);
                    s->error = e.what() ? e.what() : "";
                }
                if (s->error.empty())
                    s->error = "Etwas hat nicht geklappt. Bitte nochmal versuchen.";
                s->status.store(3);
            } catch (...) {
                {
                    std::lock_guard<std::mutex> lock(s->mtx);
                    s->error = "Etwas hat nicht geklappt. Bitte nochmal versuchen.";
                }
                s->status.store(3);
            }
        }).detach();
    }

    bool running() const { return state->status.load() == 1; }
    bool done() const { return state->status.load() >= 2; }
    bool ok() const { return state->status.load() == 2; }

    const std::string &error() const { return state->error; }

    T take()
    {
        std::lock_guard<std::mutex> lock(state->mtx);
        return std::move(state->value);
    }

    // Trennt sich vom laufenden Auftrag; ein spaeter fertiges Ergebnis wird
    // verworfen.
    void reset() { state = std::make_shared<State>(); }

private:
    struct State {
        std::atomic<int> status{0}; // 0 = leer, 1 = laeuft, 2 = fertig, 3 = Fehler
        T value{};
        std::string error;
        std::mutex mtx;
    };

    std::shared_ptr<State> state;
};
