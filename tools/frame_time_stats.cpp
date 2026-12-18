#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <string>
#include <vector>

namespace
{
    std::vector<std::string> Split(const std::string& line)
    {
        std::vector<std::string> fields;
        size_t begin = 0;
        for (;;)
        {
            const size_t end = line.find(',', begin);
            fields.push_back(line.substr(begin, end == std::string::npos ? end : end - begin));
            if (end == std::string::npos) return fields;
            begin = end + 1;
        }
    }

    struct Sample
    {
        unsigned frame = 0;
        std::vector<double> values;
    };

    double Mean(const std::vector<Sample>& samples, size_t column)
    {
        double total = 0;
        for (const Sample& sample : samples) total += sample.values[column];
        return samples.empty() ? 0 : total / samples.size();
    }

    double Percentile(std::vector<double> values, double fraction)
    {
        if (values.empty()) return 0;
        const size_t index = static_cast<size_t>(std::ceil(fraction * values.size())) - 1;
        std::nth_element(values.begin(), values.begin() + index, values.end());
        return values[index];
    }
}

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::fprintf(stderr, "usage: %s <BurnoutPC.frames.csv>\n", argv[0]);
        return 2;
    }
    std::ifstream input(argv[1]);
    if (!input)
    {
        std::fprintf(stderr, "cannot open %s\n", argv[1]);
        return 1;
    }

    const std::vector<std::string> names = {
        "interval_ms", "active_ms", "update_ms", "dispatch_ms", "update_simulation_ms",
        "update_resource_ms", "update_publish_ms", "resource_load_ms", "resource_file_ms",
        "render_world_ms", "render_envmap_ms", "render_composite_ms", "present_ms",
        "present_copy_ms", "present_wait_ms", "object_to_mesh_ms", "mesh_technique_ms",
        "mesh_constants_ms", "mesh_buffers_ms", "world_draw_ms", "immediate_draw_ms", "postfx_ms",
        "update_mesh_prepare_ms", "update_sort_wait_ms", "render_sort_wait_ms",
        "texture_realize_ms", "texture_upload_ms", "geometry_create_ms"};
    std::string line;
    if (!std::getline(input, line)) return 1;
    const std::vector<std::string> header = Split(line);
    std::vector<size_t> columns(names.size(), static_cast<size_t>(-1));
    size_t frameColumn = static_cast<size_t>(-1);
    for (size_t i = 0; i < header.size(); ++i)
    {
        if (header[i] == "frame") frameColumn = i;
        for (size_t j = 0; j < names.size(); ++j)
            if (header[i] == names[j]) columns[j] = i;
    }
    if (frameColumn == static_cast<size_t>(-1) || columns[0] == static_cast<size_t>(-1)
        || columns[1] == static_cast<size_t>(-1))
    {
        std::fprintf(stderr, "CSV lacks frame, interval_ms, or active_ms\n");
        return 1;
    }

    std::vector<Sample> samples;
    while (std::getline(input, line))
    {
        if (line.empty()) continue;
        const std::vector<std::string> fields = Split(line);
        Sample sample;
        sample.frame = static_cast<unsigned>(std::stoul(fields[frameColumn]));
        bool valid = true;
        for (size_t column : columns)
        {
            if (column == static_cast<size_t>(-1)) sample.values.push_back(0);
            else if (column >= fields.size()) valid = false;
            else sample.values.push_back(std::stod(fields[column]));
        }
        if (valid) samples.push_back(std::move(sample));
    }
    if (samples.empty()) return 1;

    std::vector<double> intervals;
    std::vector<double> active;
    intervals.reserve(samples.size());
    active.reserve(samples.size());
    for (const Sample& sample : samples)
    {
        intervals.push_back(sample.values[0]);
        active.push_back(sample.values[1]);
    }
    const double meanInterval = Mean(samples, 0);
    std::cout << std::fixed << std::setprecision(3);
    std::cout << "frames: " << samples.size() << "\n";
    std::cout << "mean FPS: " << 1000.0 / meanInterval << "\n";
    std::cout << "interval ms mean/p95/p99: " << meanInterval << " / "
              << Percentile(intervals, .95) << " / " << Percentile(intervals, .99) << "\n";
    std::cout << "active ms mean/p95/p99: " << Mean(samples, 1) << " / "
              << Percentile(active, .95) << " / " << Percentile(active, .99) << "\n";
    for (double threshold : {20.0, 25.0, 34.0})
    {
        const size_t count = static_cast<size_t>(std::count_if(intervals.begin(), intervals.end(),
            [threshold](double value) { return value > threshold; }));
        std::cout << "intervals > " << threshold << " ms: " << count << " ("
                  << 100.0 * count / intervals.size() << "%)\n";
    }
    std::cout << "\n";

    std::vector<size_t> order(names.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        return Mean(samples, a) > Mean(samples, b);
    });
    std::cout << "mean subsystem ms:\n";
    for (size_t index : order)
        std::cout << "  " << names[index] << ": " << Mean(samples, index) << "\n";

    std::vector<size_t> slowest(samples.size());
    std::iota(slowest.begin(), slowest.end(), 0);
    const size_t count = std::min<size_t>(10, samples.size());
    std::partial_sort(slowest.begin(), slowest.begin() + count, slowest.end(), [&](size_t a, size_t b) {
        return samples[a].values[0] > samples[b].values[0];
    });
    std::cout << "\nslowest frames (frame, interval, active, update, dispatch, present):\n";
    for (size_t i = 0; i < count; ++i)
    {
        const Sample& sample = samples[slowest[i]];
        std::cout << "  " << sample.frame;
        for (size_t column : {size_t(0), size_t(1), size_t(2), size_t(3), size_t(12)})
            std::cout << ", " << sample.values[column];
        std::cout << "\n";
        for (size_t column = 4; column < names.size(); ++column)
            if (sample.values[column] > .005)
                std::cout << "      " << names[column] << "=" << sample.values[column] << "\n";
    }
    return 0;
}
