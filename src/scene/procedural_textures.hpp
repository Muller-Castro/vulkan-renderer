#pragma once

#include <cstdint>
#include <vector>

struct TextureData {
    uint32_t width = 1;
    uint32_t height = 1;
    bool sRGB = false;
    std::vector<uint8_t> pixels; // tightly packed RGBA8
};

TextureData makeDefaultWhiteTexture();
TextureData makeDefaultNormalTexture();
TextureData makeDefaultOrmTexture();

TextureData makeGroundAlbedoTexture(uint32_t size = 512);
TextureData makeGroundNormalTexture(uint32_t size = 512);
TextureData makeGroundOrmTexture(uint32_t size = 512);

TextureData makeMetalAlbedoTexture(uint32_t size = 256);
TextureData makeMetalNormalTexture(uint32_t size = 256);
TextureData makeMetalOrmTexture(uint32_t size = 256);

TextureData makeRobotAlbedoTexture(uint32_t size = 512);
TextureData makeRobotNormalTexture(uint32_t size = 512);
TextureData makeRobotOrmTexture(uint32_t size = 512);
