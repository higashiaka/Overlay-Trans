#include "overlaytrans/speech/Transcribe.h"
#include "overlaytrans/audio/WavInput.h"
#include "overlaytrans/monitoring/Latency.h"
#include "overlaytrans/config/Settings.h"
#include <chrono>
#include <algorithm>
#include <iostream>
#include <fstream>
#ifdef _WIN32
#include <windows.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <psapi.h>
#endif

int main(int argc, char** argv) try {
    if (argc != 3) throw std::runtime_error("speech_benchmark MODEL.bin FILE.wav");
    std::ifstream input(argv[2], std::ios::binary);
    auto audio = overlaytrans::audio::readWav(input);
    const int index = overlaytrans::config::setting("OVERLAYTRANS_WHISPER_GPU", -1, -1, 64);
    const auto init = std::chrono::steady_clock::now();
    auto recognize = overlaytrans::speech::loadRecognizer(argv[1], "ja",
        index < 0 ? std::nullopt : std::optional<int>(index));
    std::cout << "load_ms=" << std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - init).count() << std::endl;
    overlaytrans::monitoring::Latency timings;
#ifdef _WIN32
    const auto cpuMs = [] {
        FILETIME start{}, end{}, kernel{}, user{};
        GetProcessTimes(GetCurrentProcess(), &start, &end, &kernel, &user);
        const auto ticks = [](FILETIME value) {
            return (static_cast<unsigned long long>(value.dwHighDateTime) << 32) | value.dwLowDateTime;
        };
        return (ticks(kernel) + ticks(user)) / 10000.;
    };
    double initialCpu{};
#endif
    double warmMs{};
    for (int i = 0; i < 11; ++i) {
#ifdef _WIN32
        if (i == 1) initialCpu = cpuMs();
#endif
        auto start = std::chrono::steady_clock::now();
        auto text = recognize(audio);
        const double time = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count();
        if (!i) std::cout << "first_ms=" << time << " bytes=" << text.size() << '\n';
        else { timings.add(time); warmMs += time; }
    }
#ifdef _WIN32
    std::cout << "warm_cpu_pct=" << (cpuMs() - initialCpu) * 100 / (warmMs * GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)) << '\n';
#endif
    std::cout << "rtf=" << warmMs * 1.6 / audio.size() << '\n';
    std::cout << timings.json() << '\n';
    std::fill(audio.begin(), audio.end(), 0.f);
    std::cout << "silence_bytes=" << recognize(audio).size() << std::endl;
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
        std::cout << "peak_working_MiB=" << counters.PeakWorkingSetSize / 1048576 << '\n';
    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
        for (UINT i = 0; ; ++i) {
            Microsoft::WRL::ComPtr<IDXGIAdapter1> device;
            if (FAILED(factory->EnumAdapters1(i, &device))) break;
            Microsoft::WRL::ComPtr<IDXGIAdapter3> adapter;
            DXGI_QUERY_VIDEO_MEMORY_INFO info{};
            if (SUCCEEDED(device.As(&adapter)) &&
                SUCCEEDED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)) &&
                info.CurrentUsage) std::cout << "dxgi_" << i << "_local_MiB=" << info.CurrentUsage / 1048576 << '\n';
        }
    }
#endif
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
