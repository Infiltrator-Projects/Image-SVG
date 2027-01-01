// SPDX-License-Identifier: GPL-3.0-or-later
// Inspect the hosted Xvfb screen directly. Only the installed provider decodes files.
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
struct Screen {
    std::vector<unsigned char> data;
    unsigned start, stride;
    explicit Screen(const fs::path &path) {
        std::ifstream stream(path, std::ios::binary | std::ios::ate);
        const auto size = stream.tellg();
        if (size < 100 || size > 16000000) throw std::runtime_error("Missing Xvfb screen");
        data.resize(size);
        stream.seekg(0);
        stream.read(reinterpret_cast<char *>(data.data()), size);
        auto word = [&](unsigned index) {
            const auto *b = data.data() + 4 * index;
            return (unsigned(b[0]) << 24) | (unsigned(b[1]) << 16) | (unsigned(b[2]) << 8) | b[3];
        };
        start = word(0) + 12 * word(19);
        stride = word(12);
        if (!stream || word(1) != 7 || word(11) != 32 || word(7) != 0 ||
            word(4) != 1024 || word(5) != 768 || stride != 4096 ||
            start + 768ULL * stride > data.size()) throw std::runtime_error("Unexpected Xvfb layout");
    }
    const unsigned char *pixel(int x,int y) const {
        return data.data() + start + stride * std::clamp(y,0,767) + 4 * std::clamp(x,0,1023);
    }
    bool coast(int x,int y,int w,int h) const {
        static constexpr int points[][5] = {
            {50,50,139,123,154},{445,100,255,234,148},{50,280,22,104,131},
            {570,280,25,42,70},{494,145,207,73,69}};
        for (int width = 794; width <= std::min(w,1000); width += 2)
            for (int offset = -16; offset <= 36; offset += 2) {
                bool match = true;
                for (auto [u,v,r,g,b] : points) {
                    const auto *p = pixel(x + w/2 + (u-320)*width/640,
                                          y + h/2 + offset + (v-180)*width/640);
                    if (std::max({std::abs(p[2]-r),std::abs(p[1]-g),std::abs(p[0]-b)}) > 22) {
                        match = false;
                        break;
                    }
                }
                if (match) return true;
            }
        return false;
    }
    bool thumbnail(int x,int y) const {
        for (int yy = y+65; yy < y+220; ++yy)
            for (int xx = x+16; xx < x+105; ++xx) {
                auto *p = pixel(xx,yy);
                if (p[2]<=210 || p[1]<=165 || p[0]>=200) continue;
                for (int dx=0; dx<31 && xx-dx>x+14; ++dx) {
                    auto *water = pixel(xx-dx,yy+17);
                    if (water[2]<70 && water[1]>65 && water[1]<160 && water[0]>95) {
                        std::cout << xx << ' ' << yy << '\n';
                        return true;
                    }
                }
            }
        return false;
    }
};
int main(int argc,char **argv) {
    if (argc!=8) return 2;
    const int x=std::stoi(argv[4]), y=std::stoi(argv[5]), w=std::stoi(argv[6]), h=std::stoi(argv[7]);
    const std::string action(argv[1]);
    for (int n=0; n<60; ++n) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        Screen frame(argv[2]);
        if (action=="preview" || (action=="thumbnail" ? frame.thumbnail(x,y) : frame.coast(x,y,w,h))) {
            fs::copy_file(argv[2],argv[3],fs::copy_options::overwrite_existing);
            return 0;
        }
    }
    std::cerr << "Missing " << action << " pixels in the released viewer\n";
    return 1;
}
