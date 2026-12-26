#include "cover_image.hpp"

#include "network.hpp"
#include "yandex_api.hpp"

#include <jpeglib.h>

#include <algorithm>
#include <csetjmp>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {
constexpr int TEXTURE_SIZE = 128;

struct JpegError {
    jpeg_error_mgr manager;
    jmp_buf jump;
};

void jpegErrorExit(j_common_ptr info) {
    JpegError* error = reinterpret_cast<JpegError*>(info->err);
    longjmp(error->jump, 1);
}

uint32_t mortonOffset(int x, int y) {
    return static_cast<uint32_t>((((y >> 3) * (TEXTURE_SIZE >> 3) + (x >> 3)) << 6) +
        ((x & 1) | ((y & 1) << 1) | ((x & 2) << 1) |
         ((y & 2) << 2) | ((x & 4) << 2) | ((y & 4) << 3)));
}
}

CoverImage::CoverImage() = default;

CoverImage::~CoverImage() {
    clear();
}

void CoverImage::clear() {
    m_ready = false;
    if (m_tex) {
        C3D_TexDelete(m_tex);
        free(m_tex);
        m_tex = nullptr;
    }
    if (m_subtex) {
        free(m_subtex);
        m_subtex = nullptr;
    }
}

bool CoverImage::load(const Track& track) {
    clear();
    if (track.coverUri.empty()) return false;

    std::string path = track.coverUri;
    const size_t marker = path.find("%%");
    if (marker != std::string::npos) path.replace(marker, 2, "200x200");
    const std::string url = path.compare(0, 4, "http") == 0 ? path : "https://" + path;
    const Network::Response response = Network::get(url);
    if (!response.ok() || response.body.empty()) return false;

    jpeg_decompress_struct jpeg = {};
    JpegError error = {};
    jpeg.err = jpeg_std_error(&error.manager);
    error.manager.error_exit = jpegErrorExit;
    if (setjmp(error.jump)) {
        jpeg_destroy_decompress(&jpeg);
        clear();
        return false;
    }
    jpeg_create_decompress(&jpeg);
    jpeg_mem_src(&jpeg, reinterpret_cast<const unsigned char*>(response.body.data()), response.body.size());
    jpeg_read_header(&jpeg, TRUE);
    jpeg.out_color_space = JCS_RGB;
    const int largest = std::max(jpeg.image_width, jpeg.image_height);
    jpeg.scale_denom = std::max(1, (static_cast<int>(largest) + TEXTURE_SIZE - 1) / TEXTURE_SIZE);
    jpeg_calc_output_dimensions(&jpeg);
    jpeg_start_decompress(&jpeg);

    const int width = static_cast<int>(jpeg.output_width);
    const int height = static_cast<int>(jpeg.output_height);
    if (width <= 0 || height <= 0 || jpeg.output_components != 3) {
        jpeg_destroy_decompress(&jpeg);
        return false;
    }
    std::vector<uint8_t> pixels(static_cast<size_t>(width) * height * 3);
    while (jpeg.output_scanline < jpeg.output_height) {
        uint8_t* row = pixels.data() + static_cast<size_t>(jpeg.output_scanline) * width * 3;
        jpeg_read_scanlines(&jpeg, &row, 1);
    }
    jpeg_finish_decompress(&jpeg);
    jpeg_destroy_decompress(&jpeg);

    m_tex = static_cast<C3D_Tex*>(calloc(1, sizeof(C3D_Tex)));
    m_subtex = static_cast<Tex3DS_SubTexture*>(calloc(1, sizeof(Tex3DS_SubTexture)));
    if (!m_tex || !m_subtex || !C3D_TexInit(m_tex, TEXTURE_SIZE, TEXTURE_SIZE, GPU_RGBA8)) {
        clear();
        return false;
    }
    m_subtex->width = TEXTURE_SIZE;
    m_subtex->height = TEXTURE_SIZE;
    m_subtex->left = 0.0f;
    m_subtex->top = 1.0f;
    m_subtex->right = 1.0f;
    m_subtex->bottom = 0.0f;
    C3D_TexSetFilter(m_tex, GPU_LINEAR, GPU_LINEAR);

    uint32_t* output = static_cast<uint32_t*>(m_tex->data);
    for (int y = 0; y < TEXTURE_SIZE; ++y) {
        const int sourceY = std::min(height - 1, y * height / TEXTURE_SIZE);
        for (int x = 0; x < TEXTURE_SIZE; ++x) {
            const int sourceX = std::min(width - 1, x * width / TEXTURE_SIZE);
            const uint8_t* pixel = pixels.data() + (static_cast<size_t>(sourceY) * width + sourceX) * 3;
            output[mortonOffset(x, y)] = (pixel[0] << 24) | (pixel[1] << 16) | (pixel[2] << 8) | 0xffu;
        }
    }
    DSP_FlushDataCache(m_tex->data, TEXTURE_SIZE * TEXTURE_SIZE * sizeof(uint32_t));
    m_ready = true;
    return true;
}

void CoverImage::draw(float x, float y) const {
    if (!m_ready.load() || !m_tex || !m_subtex) return;
    const C2D_Image image = {m_tex, m_subtex};
    C2D_DrawImageAt(image, x, y, 0.25f, nullptr, 1.0f, 1.0f);
}
