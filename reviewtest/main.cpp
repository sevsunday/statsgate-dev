// TEST ONLY: throwaway checks for the code review. Not part of statsgate.
#include "thread_guard.h"
#include "statsgate.pb.h"
#include <google/protobuf/io/gzip_stream.h>
#include <google/protobuf/io/zero_copy_stream_impl.h>
#include <glaze/glaze.hpp>
#include <glaze/toml.hpp>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
using clk = std::chrono::steady_clock;
static double ms(clk::time_point a) { return std::chrono::duration<double, std::milli>(clk::now() - a).count(); }
struct cfg { bool enable_recorder = true; std::string output_directory = "x"; };

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "mem")
    {
        namespace io = google::protobuf::io;
        statsgate::ClientStatSession all, s;
        {
            std::ifstream f(argv[2], std::ios::binary);
            io::IstreamInputStream in(&f);
            io::GzipInputStream gz(&in);
            if (!all.ParseFromZeroCopyStream(&gz)) { printf("parse failed\n"); return 1; }
        }
        *s.mutable_header() = all.header();
        int ticks = 0;
        for (const auto& e : all.event_stream())
        {
            if (e.event_type_case() == statsgate::StatEvent::EVENT_TYPE_NOT_SET) continue; // old, removed event type
            if (e.has_update_tick()) ticks++;
            *s.add_event_stream() = e;
        }
        all.Clear();
        printf("events %d ticks %d minutes %.1f SpaceUsedLong %.1f MB\n", s.event_stream_size(), ticks, ticks / 20.0 / 60, s.SpaceUsedLong() / 1e6);
        for (int level : {9, 6})
        {
            auto t = clk::now();
            std::ofstream f("out.gz", std::ios::binary);
            io::OstreamOutputStream o(&f);
            io::GzipOutputStream::Options opt; opt.format = io::GzipOutputStream::GZIP; opt.compression_level = level;
            io::GzipOutputStream gz(&o, opt);
            bool ok = s.SerializeToZeroCopyStream(&gz);
            gz.Flush(); f.flush();
            printf("save level %d ok=%d %.0f ms\n", level, ok, ms(t));
        }
    }
    else if (mode == "utf8")
    {
        statsgate::ClientStatSession s;
        s.mutable_header()->add_players()->set_nickname("Jos\xe9");
        std::string out; bool ok = s.SerializeToString(&out);
        statsgate::ClientStatSession r; bool back = r.ParseFromString(out);
        printf("bad nickname: saved ok=%d, reads back=%d\n", ok, back);
    }
    else if (mode == "disk")
    {
        // same order of calls as last_tick, with a file that cannot be opened
        namespace io = google::protobuf::io;
        statsgate::ClientStatSession s; s.mutable_header()->set_map("m");
        std::ofstream f("no_such_folder/x.gz", std::ios::binary);
        io::OstreamOutputStream o(&f); io::GzipOutputStream gz(&o);
        bool ok = s.SerializeToZeroCopyStream(&gz);
        printf("unopened file: is_open=%d, serialize says ok=%d\n", f.is_open(), ok);
    }
    else if (mode == "term")
    {
        std::thread([] { std::set_terminate([] { printf("HANDLER RAN\n"); _exit(7); }); }).join();
        printf("handler set on a loader-style thread, now throwing on another\n");
        std::thread t([] { throw std::runtime_error("x"); });
        t.join();
    }
    else if (mode == "termsame")
    {
        std::set_terminate([] { printf("HANDLER RAN\n"); _exit(7); });
        throw std::runtime_error("x");
    }
    else if (mode == "toml")
    {
        std::string b; cfg c;
        auto e = glz::write_file_toml(c, "missing_dir/statsgate.toml", b);
        printf("write config into missing folder: error=%d exists=%d\n", bool(e), std::filesystem::exists("missing_dir/statsgate.toml"));
    }
    else if (mode == "guard")
    {
        // game-like threads allocating memory while thread_guard runs repeatedly
        std::atomic<bool> stop{false}; std::vector<std::thread> v;
        for (int i = 0; i < 8; i++) v.emplace_back([&] { while (!stop) { std::vector<std::string> x; for (int k = 0; k < 20; k++) x.emplace_back(size_t(100 + k * 300), 'a'); } });
        std::atomic<int> n{0};
        for (int i = 0; i < 2000; i++) { { thread_guard g; } n++; if (i % 100 == 0) printf("guard %d\n", n.load()); }
        stop = true; for (auto& t : v) t.join();
        printf("guard finished %d\n", n.load());
    }
    return 0;
}
