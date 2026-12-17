// deko3d-Renderer mit mpv-Videoausgabe und ImGui.
// Angelehnt an NXMP (https://github.com/proconsule/nxmp, GPL-3.0).
// Die urspruengliche deko3d-Routine stammt von averne/Fizeau und
// averne/SwitchWave.

#pragma once

#include <array>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <stop_token>
#include <string_view>
#include <thread>

#include <switch.h>
#include <deko3d.hpp>
#include <mpv/client.h>
#include <mpv/render_dk3d.h>

#include "imgui.h"
#include "imgui_deko3d.h"
#include "imgui_nx.h"

struct Texture {
    dk::Image image;
    dk::UniqueMemBlock memblock;
    DkResHandle id = -1;
    unsigned int width = 0;
    unsigned int height = 0;
};

class NovaRenderer {
public:
    constexpr static auto FB_NUM = 3u;
    constexpr static auto MPV_NUM = 3u;
    constexpr static auto CMDBUF_SIZE = 0x10000;
    constexpr static auto MaxNumDescriptors = 64;

    unsigned int s_width = 1280;
    unsigned int s_height = 720;

    constexpr auto align_down(auto v, auto a) { return v & ~(a - 1); }
    constexpr auto align_up(auto v, auto a) { return align_down(v + a - 1, a); }

    ~NovaRenderer();

    int initialize();
    void Init_ImGui();
    void Init_ImGui_deko3d();

    void GetFBImage();
    void UpdateVO();
    void begin_frame();
    void end_frame();

    int create_mpv_render_context(mpv_handle *mpv);
    void destroy_mpv_render_context();

    Texture create_texture(int width, int height, DkImageFormat format,
                           std::uint32_t flags = 0);
    Texture load_texture(std::string_view path, DkImageFormat format,
                         std::uint32_t flags = 0);
    Texture load_texture_from_mem(unsigned char *image_data, int width, int height,
                                  int channels, DkImageFormat format,
                                  std::uint32_t flags = 0);

    void unregister_texture(const Texture &tex) { free_descriptor_slot(tex.id & mask(20)); }

    dk::Device get_device() const { return this->s_device; }
    dk::Queue get_queue() const { return this->s_queue; }

    mpv_render_context *mpv_context = nullptr;

private:
    void rebuild_swapchain();
    int find_descriptor_slot();
    void free_descriptor_slot(int slot);
    void mpv_render_thread_fn(std::stop_token token);

    constexpr auto mask(auto bit) {
        return (static_cast<decltype(bit)>(1) << bit) - 1;
    }

    std::jthread mpv_render_thread;

    std::mutex render_mtx;

    std::condition_variable mpv_redraw_condvar;
    std::mutex mpv_redraw_mutex;
    std::atomic_int mpv_redraw_count = 0;

    dk::UniqueDevice s_device;

    dk::UniqueMemBlock s_fbMemBlock;
    dk::Image s_frameBuffers[FB_NUM];
    dk::Image mpv_images[MPV_NUM];
    dk::Fence mpv_copy_fences[MPV_NUM];

    dk::UniqueMemBlock s_cmdMemBlock;
    dk::UniqueCmdBuf s_cmdBuf;
    dk::Fence s_cmdBufFences[FB_NUM];

    dk::UniqueMemBlock s_descriptorMemBlock;
    dk::SamplerDescriptor *s_samplerDescriptors = nullptr;
    dk::ImageDescriptor *s_imageDescriptors = nullptr;

    dk::UniqueQueue s_queue;
    dk::UniqueSwapchain s_swapchain;

    std::array<std::uint64_t, 2> allocated_descriptors = {};

    int imageSlot = 0;
    std::atomic_int cur_libmpv_image = -1;
};
