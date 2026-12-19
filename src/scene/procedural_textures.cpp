#include "scene/procedural_textures.hpp"

#include <algorithm>
#include <cmath>

namespace {

uint32_t hash2D(int x, int y, uint32_t seed) {
    uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u + seed * 2147483647u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

float hashFloat(int x, int y, uint32_t seed) {
    return static_cast<float>(hash2D(x, y, seed) & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
}

float smoothstep(float edge0, float edge1, float x) {
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0F, 1.0F);
    return t * t * (3.0F - 2.0F * t);
}

float valueNoise(float x, float y, int period, uint32_t seed) {
    const int x0 = static_cast<int>(std::floor(x));
    const int y0 = static_cast<int>(std::floor(y));
    const float fx = x - static_cast<float>(x0);
    const float fy = y - static_cast<float>(y0);
    const float u = fx * fx * (3.0F - 2.0F * fx);
    const float v = fy * fy * (3.0F - 2.0F * fy);
    auto wrap = [period](int value) {
        if (period <= 0) {
            return value;
        }
        const int m = value % period;
        return m < 0 ? m + period : m;
    };
    const float a = hashFloat(wrap(x0), wrap(y0), seed);
    const float b = hashFloat(wrap(x0 + 1), wrap(y0), seed);
    const float c = hashFloat(wrap(x0), wrap(y0 + 1), seed);
    const float d = hashFloat(wrap(x0 + 1), wrap(y0 + 1), seed);
    return (a * (1.0F - u) + b * u) * (1.0F - v) + (c * (1.0F - u) + d * u) * v;
}

float fbm(float x, float y, int period, uint32_t seed) {
    float value = 0.0F;
    float amplitude = 0.5F;
    float frequency = 1.0F;
    for (int octave = 0; octave < 4; ++octave) {
        value += amplitude *
                valueNoise(x * frequency, y * frequency, period * static_cast<int>(frequency), seed + octave);
        amplitude *= 0.5F;
        frequency *= 2.0F;
    }
    return value;
}

TextureData makeTexture(uint32_t size, bool sRGB) {
    TextureData texture;
    texture.width = size;
    texture.height = size;
    texture.sRGB = sRGB;
    texture.pixels.resize(static_cast<size_t>(size) * size * 4);
    return texture;
}

void setPixel(TextureData& texture, uint32_t x, uint32_t y, float r, float g, float b, float a = 1.0F) {
    const size_t index = (static_cast<size_t>(y) * texture.width + x) * 4;
    texture.pixels[index + 0] = static_cast<uint8_t>(std::clamp(r, 0.0F, 1.0F) * 255.0F + 0.5F);
    texture.pixels[index + 1] = static_cast<uint8_t>(std::clamp(g, 0.0F, 1.0F) * 255.0F + 0.5F);
    texture.pixels[index + 2] = static_cast<uint8_t>(std::clamp(b, 0.0F, 1.0F) * 255.0F + 0.5F);
    texture.pixels[index + 3] = static_cast<uint8_t>(std::clamp(a, 0.0F, 1.0F) * 255.0F + 0.5F);
}

void encodeNormal(TextureData& texture, uint32_t x, uint32_t y, float nx, float ny, float nz) {
    const float length = std::sqrt(nx * nx + ny * ny + nz * nz);
    nx /= length;
    ny /= length;
    nz /= length;
    setPixel(texture, x, y, nx * 0.5F + 0.5F, ny * 0.5F + 0.5F, nz * 0.5F + 0.5F);
}

} // namespace

TextureData makeDefaultWhiteTexture() {
    TextureData texture = makeTexture(1, true);
    setPixel(texture, 0, 0, 1.0F, 1.0F, 1.0F);
    return texture;
}

TextureData makeDefaultNormalTexture() {
    TextureData texture = makeTexture(1, false);
    setPixel(texture, 0, 0, 0.5F, 0.5F, 1.0F);
    return texture;
}

TextureData makeDefaultOrmTexture() {
    TextureData texture = makeTexture(1, false);
    setPixel(texture, 0, 0, 1.0F, 1.0F, 0.0F);
    return texture;
}

TextureData makeGroundAlbedoTexture(uint32_t size) {
    TextureData texture = makeTexture(size, true);
    constexpr int kTiles = 8;
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size);
            const float v = static_cast<float>(y) / static_cast<float>(size);
            const float tiledU = u * kTiles;
            const float tiledV = v * kTiles;
            const int tileX = static_cast<int>(std::floor(tiledU));
            const int tileY = static_cast<int>(std::floor(tiledV));
            const float localU = tiledU - std::floor(tiledU);
            const float localV = tiledV - std::floor(tiledV);
            const float edge = std::min(std::min(localU, 1.0F - localU), std::min(localV, 1.0F - localV));
            const float grout = 1.0F - smoothstep(0.025F, 0.06F, edge);
            const float tileTone = 0.34F + 0.14F * hashFloat(tileX, tileY, 11);
            const float grain = fbm(u * 24.0F, v * 24.0F, 24, 7) * 0.18F;
            const float speckle = (hashFloat(static_cast<int>(x), static_cast<int>(y), 3) - 0.5F) * 0.05F;
            float base = tileTone + grain + speckle;
            base = base * (1.0F - grout) + 0.09F * grout;
            setPixel(texture, x, y, base * 1.02F, base * 0.98F, base * 0.93F);
        }
    }
    return texture;
}

TextureData makeGroundNormalTexture(uint32_t size) {
    TextureData texture = makeTexture(size, false);
    constexpr int kTiles = 8;
    auto heightAt = [&](float u, float v) {
        const float tiledU = u * kTiles;
        const float tiledV = v * kTiles;
        const float localU = tiledU - std::floor(tiledU);
        const float localV = tiledV - std::floor(tiledV);
        const float edge = std::min(std::min(localU, 1.0F - localU), std::min(localV, 1.0F - localV));
        const float groove = 1.0F - smoothstep(0.025F, 0.06F, edge);
        const float noise = fbm(u * 20.0F, v * 20.0F, 20, 23) * 0.08F;
        return groove * -0.55F + noise;
    };
    const float step = 1.0F / static_cast<float>(size);
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size);
            const float v = static_cast<float>(y) / static_cast<float>(size);
            const float dx = (heightAt(u + step, v) - heightAt(u - step, v)) / (2.0F * step);
            const float dy = (heightAt(u, v + step) - heightAt(u, v - step)) / (2.0F * step);
            encodeNormal(texture, x, y, -dx * 0.008F, -dy * 0.008F, 1.0F);
        }
    }
    return texture;
}

TextureData makeGroundOrmTexture(uint32_t size) {
    TextureData texture = makeTexture(size, false);
    constexpr int kTiles = 8;
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size);
            const float v = static_cast<float>(y) / static_cast<float>(size);
            const float tiledU = u * kTiles;
            const float tiledV = v * kTiles;
            const float localU = tiledU - std::floor(tiledU);
            const float localV = tiledV - std::floor(tiledV);
            const float edge = std::min(std::min(localU, 1.0F - localU), std::min(localV, 1.0F - localV));
            const float grout = 1.0F - smoothstep(0.025F, 0.06F, edge);
            const float noise = fbm(u * 28.0F, v * 28.0F, 28, 41);
            const float ao = (1.0F - grout * 0.55F) * (0.9F + noise * 0.1F);
            const float roughness = 0.78F + noise * 0.14F + grout * 0.08F;
            setPixel(texture, x, y, ao, roughness, 0.0F);
        }
    }
    return texture;
}

TextureData makeMetalAlbedoTexture(uint32_t size) {
    TextureData texture = makeTexture(size, true);
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size);
            const float v = static_cast<float>(y) / static_cast<float>(size);
            const float brushed = valueNoise(u * 120.0F, v * 10.0F, 0, 5) * 0.10F;
            const float panel = fbm(u * 6.0F, v * 6.0F, 6, 9) * 0.08F;
            const float seamX = std::abs((u * 4.0F) - std::round(u * 4.0F));
            const float seamY = std::abs((v * 2.0F) - std::round(v * 2.0F));
            const float seam = seamX < 0.012F || seamY < 0.02F ? 0.35F : 1.0F;
            const float value = (0.52F + brushed + panel) * seam;
            setPixel(texture, x, y, value * 0.92F, value * 0.96F, value * 1.02F);
        }
    }
    return texture;
}

TextureData makeMetalNormalTexture(uint32_t size) {
    TextureData texture = makeTexture(size, false);
    auto heightAt = [&](float u, float v) {
        const float brushed = valueNoise(u * 120.0F, v * 10.0F, 0, 5) * 0.22F;
        const float seamX = std::abs((u * 4.0F) - std::round(u * 4.0F));
        const float seamY = std::abs((v * 2.0F) - std::round(v * 2.0F));
        const float seam = (seamX < 0.012F || seamY < 0.02F) ? -0.5F : 0.0F;
        return brushed + seam;
    };
    const float step = 1.0F / static_cast<float>(size);
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size);
            const float v = static_cast<float>(y) / static_cast<float>(size);
            const float dx = (heightAt(u + step, v) - heightAt(u - step, v)) / (2.0F * step);
            const float dy = (heightAt(u, v + step) - heightAt(u, v - step)) / (2.0F * step);
            encodeNormal(texture, x, y, -dx * 0.006F, -dy * 0.006F, 1.0F);
        }
    }
    return texture;
}

TextureData makeMetalOrmTexture(uint32_t size) {
    TextureData texture = makeTexture(size, false);
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size);
            const float v = static_cast<float>(y) / static_cast<float>(size);
            const float noise = valueNoise(u * 40.0F, v * 40.0F, 0, 17);
            const float seamX = std::abs((u * 4.0F) - std::round(u * 4.0F));
            const float seamY = std::abs((v * 2.0F) - std::round(v * 2.0F));
            const float seam = seamX < 0.012F || seamY < 0.02F ? 1.0F : 0.0F;
            const float roughness = std::clamp(0.28F + noise * 0.22F + seam * 0.35F, 0.05F, 1.0F);
            const float ao = 1.0F - seam * 0.35F;
            setPixel(texture, x, y, ao, roughness, 1.0F);
        }
    }
    return texture;
}

TextureData makeRobotAlbedoTexture(uint32_t size) {
    TextureData texture = makeTexture(size, true);
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size);
            const float v = static_cast<float>(y) / static_cast<float>(size);
            const float plates = valueNoise(u * 7.0F, v * 7.0F, 7, 61);
            const float seamU = std::abs((u * 5.0F) - std::round(u * 5.0F));
            const float seamV = std::abs((v * 5.0F) - std::round(v * 5.0F));
            const bool seam = seamU < 0.025F || seamV < 0.025F;
            const float accentBand = smoothstep(0.42F, 0.46F, v) * (1.0F - smoothstep(0.58F, 0.62F, v));
            const float wear = fbm(u * 30.0F, v * 30.0F, 30, 77) * 0.12F;

            float r = 0.22F + plates * 0.12F + wear;
            float g = 0.25F + plates * 0.12F + wear;
            float b = 0.32F + plates * 0.14F + wear;
            if (accentBand > 0.5F) {
                r = 0.85F;
                g = 0.32F;
                b = 0.10F;
            }
            if (seam) {
                r *= 0.35F;
                g *= 0.35F;
                b *= 0.35F;
            }
            setPixel(texture, x, y, r, g, b);
        }
    }
    return texture;
}

TextureData makeRobotNormalTexture(uint32_t size) {
    TextureData texture = makeTexture(size, false);
    auto heightAt = [&](float u, float v) {
        const float seamU = std::abs((u * 5.0F) - std::round(u * 5.0F));
        const float seamV = std::abs((v * 5.0F) - std::round(v * 5.0F));
        const float seam = (seamU < 0.02F || seamV < 0.02F) ? -0.5F : 0.0F;
        return seam + fbm(u * 18.0F, v * 18.0F, 18, 33) * 0.08F;
    };
    const float step = 1.0F / static_cast<float>(size);
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size);
            const float v = static_cast<float>(y) / static_cast<float>(size);
            const float dx = (heightAt(u + step, v) - heightAt(u - step, v)) / (2.0F * step);
            const float dy = (heightAt(u, v + step) - heightAt(u, v - step)) / (2.0F * step);
            encodeNormal(texture, x, y, -dx * 0.006F, -dy * 0.006F, 1.0F);
        }
    }
    return texture;
}

TextureData makeRobotOrmTexture(uint32_t size) {
    TextureData texture = makeTexture(size, false);
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size);
            const float v = static_cast<float>(y) / static_cast<float>(size);
            const float noise = fbm(u * 25.0F, v * 25.0F, 25, 53);
            const float seamU = std::abs((u * 5.0F) - std::round(u * 5.0F));
            const float seamV = std::abs((v * 5.0F) - std::round(v * 5.0F));
            const float seam = seamU < 0.02F || seamV < 0.02F ? 1.0F : 0.0F;
            const float roughness = std::clamp(0.36F + noise * 0.16F + seam * 0.45F, 0.05F, 1.0F);
            const float metallic = seam > 0.5F ? 0.2F : 0.95F;
            const float ao = 1.0F - seam * 0.4F;
            setPixel(texture, x, y, ao, roughness, metallic);
        }
    }
    return texture;
}
