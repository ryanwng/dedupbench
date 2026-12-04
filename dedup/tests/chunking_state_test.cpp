// Compare the stateful ports against the original simple go-cdc algorithms.
#include "maxcdc_chunking.hpp"
#include "repmaxcdc_chunking.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>

bool disable_hashing = false;

namespace {
struct Parameters {
    bool repeated;
    uint64_t min;
    uint64_t extent;  // MaxCDC max size, or RepMaxCDC horizon size.

    uint64_t peek() const { return (repeated ? 2 : 1) * min + extent; }
};

// Keep these deliberately simple: no candidate caches or shared search logic
// with the optimized implementation. Strict > preserves the first tied cut.
uint64_t reference_cut(const char* data, uint64_t size, Parameters p) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(data);
    uint64_t end = std::min(size, p.peek());
    if (end < 2 * p.min) {
        return end;
    }
    end -= p.min;
    uint64_t start_hash = 0;
    for (uint64_t i = p.min - 64; i < p.min; i++) {
        start_hash = (start_hash << 1) + MaxCDC_Chunking::GEAR_TABLE[bytes[i]];
    }
    while (true) {
        uint64_t hash = start_hash, best = hash, cut = p.min;
        for (uint64_t i = p.min; i < end && (!p.repeated || i < cut + p.min); i++) {
            hash = (hash << 1) + MaxCDC_Chunking::GEAR_TABLE[bytes[i]];
            if (hash > best) {
                best = hash;
                cut = i + 1;
            }
        }
        if (!p.repeated || cut < 2 * p.min) {
            return cut;
        }
        end = cut - p.min;
    }
}

std::vector<uint64_t> reference_chunks(const std::string& data, Parameters p) {
    std::vector<uint64_t> sizes;
    for (uint64_t offset = 0; offset < data.size();) {
        const auto size = reference_cut(data.data() + offset, data.size() - offset, p);
        sizes.push_back(size);
        offset += size;
    }
    return sizes;
}

struct ConfigFile {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
        ("dedup-chunking-test-" + std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count()) + ".conf");

    explicit ConfigFile(Parameters p) {
        std::ofstream out(path);
        out << "buffer_size=" << p.peek() << '\n'
            << "maxcdc_min_block_size=" << p.min << '\n'
            << "maxcdc_max_block_size=" << p.extent << '\n'
            << "repmaxcdc_min_block_size=" << p.min << '\n'
            << "repmaxcdc_horizon_size=" << p.extent << '\n';
        if (!out) {
            throw std::runtime_error("Could not write test config");
        }
    }
    ~ConfigFile() { std::filesystem::remove(path); }
};

std::unique_ptr<Chunking_Technique> make_chunker(const Config& config, Parameters p) {
    if (p.repeated) {
        return std::make_unique<RepMaxCDC_Chunking>(config);
    }
    return std::make_unique<MaxCDC_Chunking>(config);
}

size_t checks = 0;

void compare(const std::vector<uint64_t>& actual, const std::vector<uint64_t>& expected,
             Parameters p, const std::string& context) {
    if (actual != expected) {
        const auto mismatch = std::mismatch(actual.begin(), actual.end(),
                                            expected.begin(), expected.end());
        throw std::runtime_error(std::string(p.repeated ? "RepMaxCDC" : "MaxCDC") +
            " min=" + std::to_string(p.min) + " extent=" + std::to_string(p.extent) +
            " " + context + " differs at chunk " +
            std::to_string(mismatch.first - actual.begin()));
    }
    checks++;
}

void check_direct(std::string data, const Config& config, Parameters p) {
    auto chunker = make_chunker(config, p);
    std::vector<uint64_t> sizes;
    for (uint64_t offset = 0; offset < data.size();) {
        const uint64_t size = chunker->find_cutpoint(data.data() + offset, data.size() - offset);
        if (size == 0 || size > data.size() - offset) {
            throw std::runtime_error("Invalid cutpoint");
        }
        sizes.push_back(size);
        offset += size;
    }
    compare(sizes, reference_chunks(data, p), p, "direct length=" + std::to_string(data.size()));
}

class RecordingHash : public Hashing_Technique {
   public:
    std::vector<uint64_t> sizes;
    std::string bytes;
    void hash_chunk(File_Chunk& chunk) override {
        sizes.push_back(chunk.get_size());
        bytes.append(chunk.get_data(), chunk.get_size());
    }
};

void check_streams(const std::string& data, const Config& config, Parameters p) {
    for (uint64_t buffer_size : {p.peek(), p.peek() + 1, 2 * p.peek()}) {
        auto chunker = make_chunker(config, p);
        chunker->stream_buffer_size = buffer_size;
        auto recorder = std::make_unique<RecordingHash>();
        auto* recording = recorder.get();
        chunker->hash_method = std::move(recorder);

        // Leave an unfinished direct search behind before starting the first
        // stream. Repeat with empty/short streams and reuse the same object.
        for (const auto& input : {data, std::string(), data.substr(0, p.min - 1), data}) {
            std::string prefix = data;
            chunker->find_cutpoint(prefix.data(), prefix.size());
            recording->sizes.clear();
            recording->bytes.clear();
            std::istringstream stream(input);
            std::vector<std::string> hashes;
            chunker->chunk_stream(hashes, stream);
            compare(recording->sizes, reference_chunks(input, p), p,
                    "stream buffer=" + std::to_string(buffer_size));
            if (recording->bytes != input || hashes.size() != recording->sizes.size()) {
                throw std::runtime_error("Stream lost, duplicated, or reordered bytes");
            }
        }
    }
}

void check_parameters(Parameters p, std::mt19937_64& rng) {
    ConfigFile file(p);
    Config config(file.path.string());
    std::string data(4 * p.peek() + 2 * p.min + 13, '\0');
    for (char& byte : data) {
        byte = static_cast<char>(rng());
    }
    for (uint64_t length : {uint64_t(0), uint64_t(1), p.min - 1, p.min,
                            2 * p.min - 1, 2 * p.min, 2 * p.min + 1,
                            p.peek() - 1, p.peek(), p.peek() + 1,
                            static_cast<uint64_t>(data.size())}) {
        check_direct(data.substr(0, length), config, p);
    }
    check_streams(data, config, p);
    for (int i = 0; i < 8; i++) {
        for (char& byte : data) {
            byte = static_cast<char>(rng());
        }
        check_direct(data, config, p);
    }
    // Constant hashes exercise tie ordering and minimum-sized chunks. Use
    // every possible byte for the smallest minimum, plus periodic inputs.
    for (int byte = 0; byte < 256; byte += (p.min == 64 ? 1 : 255)) {
        check_direct(std::string(data.size(), static_cast<char>(byte)), config, p);
    }
    for (uint64_t period : {uint64_t(2), uint64_t(31), uint64_t(64), p.min - 1, p.min + 1}) {
        const std::string pattern = data.substr(0, period);
        for (size_t i = 0; i < data.size(); i++) {
            data[i] = pattern[i % pattern.size()];
        }
        check_direct(data, config, p);
    }
    // Long low-entropy regions separated by random bytes, including a short tail.
    for (size_t i = 0; i < data.size(); i++) {
        data[i] = (i / (3 * p.min)) % 2 ? static_cast<char>(rng()) : '\0';
    }
    check_direct(data, config, p);
    check_streams(data, config, p);
}
}  // namespace

int main() {
    try {
        std::mt19937_64 rng(0x7265706d6178ULL);
        for (uint64_t min : {64, 65, 127, 512, 4670, 6124}) {
            for (uint64_t max : {min, min + 1, 2 * min, 5 * min / 2, 8 * min}) {
                check_parameters({false, min, max}, rng);
            }
            for (uint64_t horizon : {uint64_t(0), uint64_t(1), min - 1, min,
                                     2 * min - 2, 2 * min, 8 * min, 16 * min}) {
                check_parameters({true, min, horizon}, rng);
            }
        }
        std::cout << "Passed " << checks << " boundary and stream comparisons\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
