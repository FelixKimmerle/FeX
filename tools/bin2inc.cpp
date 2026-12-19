// Portable binary-to-C-byte-list generator for embedding assets as .inc files.
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

int main(int argc, char** argv)
{
    if (argc != 3)
    {
        std::fprintf(stderr, "usage: %s <input> <output.inc>\n", argc > 0 ? argv[0] : "bin2inc");
        return 1;
    }

    const char* in_path = argv[1];
    const char* out_path = argv[2];

    std::ifstream in(in_path, std::ios::binary | std::ios::ate);
    if (!in)
    {
        std::fprintf(stderr, "bin2inc: failed to open input file: %s\n", in_path);
        return 1;
    }

    const std::streamsize size = in.tellg();
    if (size <= 0)
    {
        std::fprintf(stderr, "bin2inc: input file is empty or unreadable: %s\n", in_path);
        return 1;
    }

    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    in.seekg(0, std::ios::beg);
    if (!in.read(reinterpret_cast<char*>(bytes.data()), size))
    {
        std::fprintf(stderr, "bin2inc: failed to read input file: %s\n", in_path);
        return 1;
    }

    std::string out_buf;
    out_buf.reserve(bytes.size() * 4 + 64);

    for (size_t i = 0; i < bytes.size(); ++i)
    {
        out_buf += std::to_string(static_cast<unsigned int>(bytes[i]));
        out_buf += ',';
        if ((i + 1) % 24 == 0)
        {
            out_buf += '\n';
        }
    }
    if (!out_buf.empty() && out_buf.back() != '\n')
    {
        out_buf += '\n';
    }

    std::ofstream out(out_path, std::ios::binary | std::ios::trunc);
    if (!out)
    {
        std::fprintf(stderr, "bin2inc: failed to open output file: %s\n", out_path);
        return 1;
    }
    if (!out.write(out_buf.data(), static_cast<std::streamsize>(out_buf.size())))
    {
        std::fprintf(stderr, "bin2inc: failed to write output file: %s\n", out_path);
        return 1;
    }

    return 0;
}
