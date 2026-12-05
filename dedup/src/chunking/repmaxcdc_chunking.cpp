/**
 * @file repmaxcdc_chunking.cpp
 * @brief Implementation of RepMaxCDC chunking, ported from
 * rep_max_content_defined_chunker.go in github.com/buildbarn/go-cdc,
 * retaining its state reuse but using scalar byte loops throughout
 * (Apache-2.0)
 *
 */

#include "repmaxcdc_chunking.hpp"

#include <algorithm>
#include <iostream>

RepMaxCDC_Chunking::RepMaxCDC_Chunking(const Config& config) {
    min_block_size = config.get_repmaxcdc_min_block_size();
    horizon_size = config.get_repmaxcdc_horizon_size();
    technique_name = "RepMaxCDC";

    // The cut point depends on the next 2 * min + horizon bytes, so the
    // buffer must hold them all.
    if (min_block_size < 64 ||
        config.get_buffer_size() < 2 * min_block_size + horizon_size) {
        std::cerr << "RepMaxCDC needs min >= 64 and buffer_size >= 2 * min + horizon"
                  << std::endl;
        exit(EXIT_FAILURE);
    }
    complete_chunks.reserve((2 * min_block_size + horizon_size) / min_block_size);
    incomplete_chunks.reserve(32);
}

void RepMaxCDC_Chunking::reset_chunking_state() {
    complete_chunks.clear();
    incomplete_chunks.clear();
    current_hash = 0;
    best_hash = 0;
}

uint64_t RepMaxCDC_Chunking::find_cutpoint(char* data, uint64_t size) {
    if (!complete_chunks.empty()) {
        const uint64_t first = complete_chunks.back();
        complete_chunks.pop_back();
        return first;
    }

    const uint64_t* table = MaxCDC_Chunking::GEAR_TABLE;
    const uint8_t* buff = (const uint8_t*)data;
    uint64_t len = std::min(size, 2 * min_block_size + horizon_size);

    // Near the end of the data, take all of it or leave at least min bytes.
    if (len < 2 * min_block_size) {
        reset_chunking_state();
        return len;
    }
    const uint64_t end = len - min_block_size;

    // Keep the rolling state local while scanning, then save it once for
    // the next call. Updating members per byte can force memory traffic
    // because the input byte pointer may alias the chunker object.
    uint64_t scan_hash = current_hash;
    uint64_t scan_best = best_hash;
    uint64_t current_chunk = 0;
    if (incomplete_chunks.size() >= 2) {
        current_chunk = incomplete_chunks.back();
        incomplete_chunks.pop_back();
    } else {
        incomplete_chunks.assign(1, 0);
        scan_hash = 0;
        for (uint64_t i = min_block_size - 64; i < min_block_size; i++) {
            scan_hash = (scan_hash << 1) + table[buff[i]];
        }
        scan_best = scan_hash;
    }

    uint64_t scan = min_block_size + current_chunk;
    while (true) {
        // A candidate becomes final once min-1 following positions have
        // failed to improve its hash. Stop before the next eligible cut.
        uint64_t count = end - scan;
        const uint64_t before_min = incomplete_chunks.back() +
            min_block_size - 1 - current_chunk;
        size_t original_count = 0;
        if (count > before_min) {
            count = before_min;
            original_count = incomplete_chunks.size();
        } else if (count == 0) {
            break;
        }

        // Preserve record maxima, hashing one byte per iteration.
        for (uint64_t i = 0; i < count; i++) {
            scan_hash = (scan_hash << 1) + table[buff[scan + i]];
            if (scan_best < scan_hash) {
                scan_best = scan_hash;
                incomplete_chunks.push_back(current_chunk + i + 1);
            }
        }

        if (incomplete_chunks.size() == original_count) {
            // Backtrack through the saved candidates to complete every
            // chunk leading to this final cut, without rehashing input.
            const size_t previous_count = complete_chunks.size();
            uint64_t next = incomplete_chunks.back();
            for (std::ptrdiff_t i = static_cast<std::ptrdiff_t>(incomplete_chunks.size()) - 3;
                 next >= min_block_size; i--) {
                const uint64_t chunk = incomplete_chunks[i];
                if (next - chunk >= min_block_size) {
                    complete_chunks.push_back(next - chunk);
                    next = chunk;
                    i--;
                }
            }
            complete_chunks.push_back(min_block_size + next);
            std::reverse(complete_chunks.begin() + previous_count, complete_chunks.end());

            incomplete_chunks.resize(1);
            current_chunk = 0;
            scan_hash = (scan_hash << 1) + table[buff[scan + count]];
            scan_best = scan_hash;
            scan += count + 1;
        } else {
            current_chunk += count;
            scan += count;
        }
    }

    current_hash = scan_hash;
    best_hash = scan_best;
    incomplete_chunks.push_back(current_chunk);
    if (!complete_chunks.empty()) {
        std::reverse(complete_chunks.begin(), complete_chunks.end());
        const uint64_t first = complete_chunks.back();
        complete_chunks.pop_back();
        return first;
    }

    // The horizon ended before a final cut was found. Select a cut below
    // 2*min that still permits reaching the best candidate in the horizon.
    size_t first_index = incomplete_chunks.size() - 2;
    uint64_t candidate = incomplete_chunks[first_index];
    for (std::ptrdiff_t i = static_cast<std::ptrdiff_t>(first_index) - 2;
         candidate >= min_block_size; i--) {
        if (incomplete_chunks[i] <= candidate - min_block_size) {
            first_index = static_cast<size_t>(i);
            candidate = incomplete_chunks[i];
            i--;
        }
    }
    const uint64_t first = min_block_size + incomplete_chunks[first_index];

    // Remove candidates that would put the next cut below min. Rebase the
    // surviving offsets to the next chunk's first eligible position.
    size_t reusable = first_index + 1;
    while (reusable < incomplete_chunks.size() && incomplete_chunks[reusable] < first) {
        reusable++;
    }
    if (reusable == incomplete_chunks.size()) {
        incomplete_chunks.resize(1);
        return first;
    }
    const uint64_t offset = incomplete_chunks[reusable] - first;
    for (size_t i = reusable; i < incomplete_chunks.size(); i++) {
        incomplete_chunks[i] -= first;
    }
    if (offset == 0) {
        incomplete_chunks.erase(incomplete_chunks.begin(), incomplete_chunks.begin() + reusable);
        return first;
    }

    // As in go-cdc, a horizon-limited cut can expose earlier candidates
    // previously hidden by a larger maximum. Recompute only that prefix;
    // retain the scanned suffix and its rolling hash. This is rare for
    // sufficiently large horizons, but necessary for identical boundaries.
    uint64_t hash = 0;
    for (uint64_t i = first + min_block_size - 64; i < first + min_block_size; i++) {
        hash = (hash << 1) + table[buff[i]];
    }
    uint64_t best = hash;
    incomplete_chunks[0] = 0;
    size_t recomputed = 1;
    const size_t original_count = incomplete_chunks.size();
    for (uint64_t i = 1; i < offset; i++) {
        hash = (hash << 1) + table[buff[first + min_block_size + i - 1]];
        if (best < hash) {
            best = hash;
            if (recomputed < reusable) {
                incomplete_chunks[recomputed++] = i;
            } else {
                incomplete_chunks.push_back(i);
            }
        }
    }
    if (recomputed < reusable) {
        incomplete_chunks.erase(incomplete_chunks.begin() + recomputed,
                                incomplete_chunks.begin() + reusable);
    } else if (incomplete_chunks.size() > original_count) {
        std::rotate(incomplete_chunks.begin() + reusable,
                    incomplete_chunks.begin() + original_count,
                    incomplete_chunks.end());
    }
    return first;
}
