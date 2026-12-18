#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    uint32_t TiledOffset(uint32_t x, uint32_t y, uint32_t width, uint32_t texelPitch)
    {
        const uint32_t alignedWidth = (width + 31) & ~31u;
        const uint32_t logBpp = (texelPitch >> 2) + ((texelPitch >> 1) >> (texelPitch >> 2));
        const uint32_t macro = ((x >> 5) + (y >> 5) * (alignedWidth >> 5)) << (logBpp + 7);
        const uint32_t micro = ((x & 7) + ((y & 6) << 2)) << logBpp;
        const uint32_t offset = macro + ((micro & ~0xFu) << 1) + (micro & 0xF)
            + ((y & 8) << (3 + logBpp)) + ((y & 1) << 4);
        return ((offset & ~0x1FFu) << 3) + ((offset & 0x1C0) << 2) + (offset & 0x3F)
            + ((y & 16) << 7) + (((((y & 8) >> 2) + (x >> 3)) & 3) << 6);
    }

    void StoreLe32(std::array<uint8_t, 128>& header, size_t offset, uint32_t value)
    {
        header[offset] = static_cast<uint8_t>(value);
        header[offset + 1] = static_cast<uint8_t>(value >> 8);
        header[offset + 2] = static_cast<uint8_t>(value >> 16);
        header[offset + 3] = static_cast<uint8_t>(value >> 24);
    }

    void DecodeBlock(const uint8_t* source, std::vector<uint8_t>& output,
                     uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t destinationY)
    {
        uint8_t block[16];
        for (uint32_t i = 0; i < 16; ++i) block[i] = source[i ^ 1];

        uint8_t alpha[8] = {block[0], block[1]};
        if (alpha[0] > alpha[1])
        {
            for (uint32_t i = 1; i < 7; ++i)
                alpha[i + 1] = static_cast<uint8_t>(((7 - i) * alpha[0] + i * alpha[1]) / 7);
        }
        else
        {
            for (uint32_t i = 1; i < 5; ++i)
                alpha[i + 1] = static_cast<uint8_t>(((5 - i) * alpha[0] + i * alpha[1]) / 5);
            alpha[6] = 0;
            alpha[7] = 255;
        }

        uint64_t alphaBits = 0;
        for (uint32_t i = 0; i < 6; ++i) alphaBits |= static_cast<uint64_t>(block[2 + i]) << (8 * i);
        const uint32_t colourBits = static_cast<uint32_t>(block[12]) | (static_cast<uint32_t>(block[13]) << 8)
            | (static_cast<uint32_t>(block[14]) << 16) | (static_cast<uint32_t>(block[15]) << 24);
        const uint16_t packed[2] = {
            static_cast<uint16_t>(block[8] | (block[9] << 8)),
            static_cast<uint16_t>(block[10] | (block[11] << 8))};
        uint8_t colours[4][3];
        for (uint32_t i = 0; i < 2; ++i)
        {
            colours[i][0] = static_cast<uint8_t>(((packed[i] >> 11) & 31) * 255 / 31);
            colours[i][1] = static_cast<uint8_t>(((packed[i] >> 5) & 63) * 255 / 63);
            colours[i][2] = static_cast<uint8_t>((packed[i] & 31) * 255 / 31);
        }
        for (uint32_t channel = 0; channel < 3; ++channel)
        {
            colours[2][channel] = static_cast<uint8_t>((2 * colours[0][channel] + colours[1][channel]) / 3);
            colours[3][channel] = static_cast<uint8_t>((colours[0][channel] + 2 * colours[1][channel]) / 3);
        }

        for (uint32_t py = 0; py < 4; ++py)
        {
            for (uint32_t px = 0; px < 4; ++px)
            {
                const uint32_t i = py * 4 + px;
                const uint32_t colour = (colourBits >> (2 * i)) & 3;
                const uint32_t a = (alphaBits >> (3 * i)) & 7;
                const uint32_t dx = x + px;
                const uint32_t dy = destinationY + y + py;
                if (dx >= width || dy >= height) continue;
                const size_t out = (static_cast<size_t>(dy) * width + dx) * 4;
                output[out] = colours[colour][2];
                output[out + 1] = colours[colour][1];
                output[out + 2] = colours[colour][0];
                output[out + 3] = alpha[a];
            }
        }
    }

    uint64_t Integer(const char* text)
    {
        return std::stoull(text, nullptr, 0);
    }
}

int main(int argc, char** argv)
{
    if (argc < 7 || argc > 9)
    {
        std::fprintf(stderr, "usage: %s <loaded-image> <image-base> <texture-va> <width> <height> <output.dds> [source-height [destination-y]]\n", argv[0]);
        return 2;
    }
    try
    {
        std::ifstream input(argv[1], std::ios::binary);
        if (!input) throw std::runtime_error("cannot open input image");
        const std::vector<uint8_t> image((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        const uint64_t base = Integer(argv[2]);
        const uint64_t address = Integer(argv[3]);
        const uint32_t width = static_cast<uint32_t>(Integer(argv[4]));
        const uint32_t height = static_cast<uint32_t>(Integer(argv[5]));
        const uint32_t sourceHeight = argc >= 8 ? static_cast<uint32_t>(Integer(argv[7])) : height;
        const uint32_t destinationY = argc == 9 ? static_cast<uint32_t>(Integer(argv[8])) : 0;
        if (address < base || width == 0 || height == 0 || sourceHeight == 0
            || destinationY + sourceHeight > height || (width & 3) || (height & 3) || (sourceHeight & 3))
            throw std::runtime_error("invalid image base, texture address, or dimensions");
        const uint64_t offset = address - base;
        const uint64_t sourceBytes = static_cast<uint64_t>(width) * sourceHeight;
        if (offset + sourceBytes > image.size()) throw std::runtime_error("texture source exceeds input image");

        std::vector<uint8_t> pixels(static_cast<size_t>(width) * height * 4, 0);
        for (uint32_t by = 0; by < sourceHeight / 4; ++by)
        {
            for (uint32_t bx = 0; bx < width / 4; ++bx)
            {
                const uint64_t tiled = offset + TiledOffset(bx, by, width / 4, 16);
                if (tiled + 16 > image.size()) throw std::runtime_error("tiled block exceeds input image");
                DecodeBlock(image.data() + tiled, pixels, bx * 4, by * 4, width, height, destinationY);
            }
        }

        std::array<uint8_t, 128> header{};
        StoreLe32(header, 0, 0x20534444);
        StoreLe32(header, 4, 124);
        StoreLe32(header, 8, 0x100F);
        StoreLe32(header, 12, height);
        StoreLe32(header, 16, width);
        StoreLe32(header, 20, width * 4);
        StoreLe32(header, 76, 32);
        StoreLe32(header, 80, 0x41);
        StoreLe32(header, 88, 32);
        StoreLe32(header, 92, 0x00FF0000);
        StoreLe32(header, 96, 0x0000FF00);
        StoreLe32(header, 100, 0x000000FF);
        StoreLe32(header, 104, 0xFF000000);
        StoreLe32(header, 108, 0x1000);

        std::ofstream output(argv[6], std::ios::binary);
        if (!output) throw std::runtime_error("cannot open output DDS");
        output.write(reinterpret_cast<const char*>(header.data()), header.size());
        output.write(reinterpret_cast<const char*>(pixels.data()), pixels.size());
        if (!output) throw std::runtime_error("failed to write output DDS");
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "error: %s\n", error.what());
        return 1;
    }
    return 0;
}
