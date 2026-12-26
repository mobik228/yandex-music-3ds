#pragma once

#include <3ds.h>
#include <atomic>
#include <citro2d.h>
#include <string>

struct Track;

class CoverImage {
public:
    CoverImage();
    ~CoverImage();

    CoverImage(const CoverImage&) = delete;
    CoverImage& operator=(const CoverImage&) = delete;

    bool load(const Track& track);
    void draw(float x, float y) const;
    void clear();
    bool available() const { return m_ready.load(); }

private:
    std::atomic<bool> m_ready{false};
    C3D_Tex* m_tex = nullptr;
    Tex3DS_SubTexture* m_subtex = nullptr;
};
