/**
 * @file maxcdc_chunking.cpp
 * @brief Implementation of MaxCDC chunking, ported from
 * max_content_defined_chunker.go in github.com/buildbarn/go-cdc
 * (Apache-2.0)
 *
 */

#include "maxcdc_chunking.hpp"

#include <algorithm>
#include <iostream>

MaxCDC_Chunking::MaxCDC_Chunking(const Config& config) {
    min_block_size = config.get_maxcdc_min_block_size();
    max_block_size = config.get_maxcdc_max_block_size();
    technique_name = "MaxCDC";

    // The cut point depends on the next min + max bytes, so the buffer
    // must hold them all.
    if (min_block_size < 64 || max_block_size < min_block_size ||
        config.get_buffer_size() < min_block_size + max_block_size) {
        std::cerr << "MaxCDC needs 64 <= min <= max and buffer_size >= min + max"
                  << std::endl;
        exit(EXIT_FAILURE);
    }
    chunks.reserve((min_block_size + max_block_size) / min_block_size + 1);
}

void MaxCDC_Chunking::reset_chunking_state() {
    chunks.clear();
}

uint64_t MaxCDC_Chunking::find_cutpoint(char* data, uint64_t size) {
    const uint8_t* buff = (const uint8_t*)data;
    uint64_t len = std::min(size, min_block_size + max_block_size);

    // Near the end of the data, take all of it or leave at least min bytes.
    if (len < 2 * min_block_size) {
        reset_chunking_state();
        return len;
    }
    len -= min_block_size;

    Candidate previous{}, current{};
    if (chunks.size() > 2) {
        const uint64_t consumed = chunks.front().end;
        for (auto& chunk : chunks) {
            chunk.end -= consumed;
        }
        current = chunks.back();
        chunks.pop_back();
        previous = chunks.back();
        chunks.pop_back();
        chunks.erase(chunks.begin());
    } else {
        // No eligible look-ahead remains. Skip the minimum-sized prefix,
        // priming the rolling hash with only the preceding 64 bytes.
        chunks.clear();
        for (uint64_t i = min_block_size - 64; i < min_block_size; i++) {
            previous.hash = (previous.hash << 1) + GEAR_TABLE[buff[i]];
        }
        previous.end = min_block_size;
        current = previous;
    }

    while (true) {
        // Resume at the previous scan offset. At a minimum-sized gap,
        // preserve the candidate so it can be reused by the next call.
        const uint64_t count = std::min(len - current.end,
            min_block_size - (current.end - previous.end));
        if (count == 0) {
            if (current.end - previous.end == min_block_size) {
                chunks.push_back(previous);
                previous = current;
                continue;
            }
            chunks.push_back(previous);
            chunks.push_back(current);
            return chunks.front().end;
        }

        // Scalar Gear hashing; no manual loop unrolling.
        const uint64_t end = current.end + count;
        for (uint64_t i = current.end; i < end; i++) {
            current.hash = (current.hash << 1) + GEAR_TABLE[buff[i]];
            if (current.hash > previous.hash) {
                while (!chunks.empty() && current.hash > chunks.back().hash) {
                    chunks.pop_back();
                }
                previous = {current.hash, i + 1};
            }
        }
        current.end = end;
    }
}
