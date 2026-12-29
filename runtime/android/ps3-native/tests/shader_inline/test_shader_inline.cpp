// See run.sh. Translates each file as the game does, with both shader
// qualities, and fails when the inputs are still copied.
#include "../../external/ps3recomp/libs/video/rsx_shader_spirv.cpp"
#include <fstream>
#include <sstream>

static int s_quality;
extern "C" int gfx_live(int) { return s_quality; }

int main(int argc, char** argv)
{
    int bad = 0;
    for (int i = 2; i < argc; i++) {
        std::ifstream in(argv[i]);
        std::stringstream text;
        text << in.rdbuf();
        std::vector<unsigned int> spirv;
        char log[4096] = "";
        const char* name = strrchr(argv[i], '/') + 1;
        if (translate(text.str().c_str(), RSX_SHADER_STAGE_FRAGMENT, spirv, log, sizeof log) != 0) {
            printf("%s: does not compile: %s\n", name, log);
            return 1;
        }
        int calls = 0, copies = 0;
        std::unordered_map<u32, u32> pointee;
        std::unordered_set<u32> structs;
        for (size_t at = 5; at < spirv.size(); at += spirv[at] >> 16) {
            const u32 op = spirv[at] & 0xFFFFu;
            if (op == 30) structs.insert(spirv[at + 1]);
            if (op == 32) pointee[spirv[at + 1]] = spirv[at + 3];
            if (op == 57) calls++;
            /* A whole structure of the inputs has more than 4 members. */
            if (op == 59 && spirv[at + 3] == 7 && structs.count(pointee[spirv[at + 1]])) {
                for (size_t t = 5; t < at; t += spirv[t] >> 16)
                    if ((spirv[t] & 0xFFFFu) == 30 && spirv[t + 1] == pointee[spirv[at + 1]] &&
                        (spirv[t] >> 16) > 2 + 4)
                        copies++;
            }
        }
        if (calls || copies) {
            printf("%s: %d calls, %d copies of the inputs\n", name, calls, copies);
            bad++;
        }
        std::ofstream(std::string(argv[1]) + "/" + name + ".spv", std::ios::binary)
            .write((const char*)spirv.data(), (std::streamsize)(spirv.size() * 4));
    }
    printf("%d shaders, %d bad\n", argc - 2, bad);
    return bad != 0;
}
