#include "DiscLayout.hpp"
#include "Archive.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>

namespace fs = std::filesystem;
using std::string;

static void check(bool ok, const char *message) {
    if (!ok) throw std::runtime_error(message);
}

template<class F>
static void mustReject(F test) {
    try { test(); }
    catch (const std::runtime_error &) { return; }
    throw std::runtime_error("Expected rejection");
}

static string contents(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    check(in.good(), "Cannot open test file");
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

static string build(const string &archive, const string &output) {
    const string path = fs::absolute(archive).string();
    lwdisc::Layout layout;
    lwzip::walk(path, [&](const string &key, bool dir, uint64_t length) {
        layout.add(key, dir, length);
    }, {});
    layout.arrange();
    check(layout.byName.size() == 3 && layout.dirs.size() == 2, "Incorrect member count");
    check(layout.total == 6 + 9*32768 && layout.length % (32*2048) == 0,
          "Incorrect total length or padding");

    const int fd = open(output.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    check(fd >= 0, "Cannot create layout");
    layout.initialize(fd);
    uint64_t offset = 0, remaining = 0;
    lwzip::walk(path, [&](const string &key, bool dir, uint64_t length) {
        check(remaining == 0, "Missing member bytes");
        if (dir) return;
        auto node = layout.byName.at(key);
        check(node->size == length && !node->written, "Member changed between reads");
        node->written = true;
        offset = node->block * lwdisc::sector;
        remaining = length;
    }, [&](const void *bytes, size_t count) {
        check(count <= remaining, "Member overflow");
        lwdisc::writeAll(fd, bytes, count, offset);
        offset += count;
        remaining -= count;
    });
    check(close(fd) == 0 && !remaining, "Incomplete final member");
    string image = contents(output);
    check(image.size() == layout.length && image.substr(34*2048+14, 5) == "notes" &&
          image.substr(35*2048+14, 10) == "page 1.txt", "Unexpected directory layout");
    for (const auto &[name, node] : layout.byName) {
        check(node->written && image.substr(node->block * lwdisc::sector, node->size)
              == contents(fs::path("input") / name), "Payload differs from original");
    }
    return image;
}

int main() {
    try {
        const auto stored = build("level0.zip", "stored.bin");
        const auto deflated = build("level6.zip", "deflated.bin");
        check(stored == deflated, "ZIP compression changed layout");
        mustReject([] {
            lwzip::walk(fs::absolute("incomplete.zip").string(),
                        [](const string &, bool, uint64_t) {}, {});
        });
        mustReject([] {
            lwdisc::Layout l;
            l.add("test", false, 5);
            l.add("TEST", false, 1);
            l.arrange();
        });
        mustReject([] {
            lwdisc::Layout l;
            l.add("item", false, 1);
            l.add("item/file", false, 1);
        });
        std::cout << "PASS stored and deflated ZIP, nested and empty data, layout, "
                     "truncation, conflicting names\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
