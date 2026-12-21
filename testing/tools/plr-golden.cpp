// plr-golden: compares a captured frame (PAM, from PLR_CAPTURE_OUT) with a golden PNG.
//   plr-golden <actual.pam> <golden dir> <name> <out dir> [--tolerance N] [--max-mismatch F]
// Exit code 0 on a match (or after writing the reference with PLR_UPDATE_GOLDEN=1), 1 otherwise.
// Used by plr_add_render_test (cmake/PlrRenderTest.cmake).
#include "plr/testing/GoldenImage.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

int main(int argc, char** argv) {
    if (argc < 5) {
        std::fprintf(stderr, "usage: plr-golden <actual.pam> <golden dir> <name> <out dir> "
                             "[--tolerance N] [--max-mismatch F]\n");
        return 2;
    }
    plr::testing::GoldenOptions options;
    for (int i = 5; i + 1 < argc; i += 2) {
        if (!std::strcmp(argv[i], "--tolerance")) options.channelTolerance = std::atoi(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--max-mismatch")) options.maxMismatchFraction = std::atof(argv[i + 1]);
        else {
            std::fprintf(stderr, "unknown option %s\n", argv[i]);
            return 2;
        }
    }
    plr::testing::Image image;
    std::string error;
    if (!plr::testing::readPam(argv[1], image, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    const auto r = plr::testing::compareGolden(argv[2], argv[4], argv[3], image.rgba, image.width,
                                               image.height, options);
    std::printf("%s\n", r.message.c_str());
    return r.ok ? 0 : 1;
}
