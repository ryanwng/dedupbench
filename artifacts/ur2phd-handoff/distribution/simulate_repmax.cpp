#include <algorithm>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <random>
#include <vector>

using Number = std::uint32_t;
using Count = std::uint64_t;

// In an interval of iid continuous priorities, its maximum is uniformly
// located. Conditional on that location, each side's ordering is independently
// uniform. Materialize maxima on demand and retain them across overlapping
// queries, so a position has the same priority throughout the file.
class RandomMaxima {
    struct Node {
        Number position;
        Number left = 0;
        Number right = 0;
    };
    std::mt19937_64& rng;
    std::vector<Node> nodes{{}};
    Number length;
public:
    RandomMaxima(Number length, std::mt19937_64& rng) : rng(rng), length(length) {
        nodes.reserve(1 + length / 1024);
        nodes.push_back({choose(0, length - 1)});
    }
    Number choose(Number first, Number last) {
        return std::uniform_int_distribution<Number>(first, last)(rng);
    }
    Number max_position(Number query_begin, Number query_end) {
        Number first = 0;
        Number last = length - 1;
        Number id = 1;
        while (true) {
            const Number pivot = nodes[id].position;
            if (query_begin <= pivot && pivot <= query_end) {
                return pivot;
            }
            const bool go_left = pivot > query_end;
            if (go_left) {
                last = pivot - 1;
            } else {
                first = pivot + 1;
            }
            Number child = go_left ? nodes[id].left : nodes[id].right;
            if (!child) {
                child = static_cast<Number>(nodes.size());
                (go_left ? nodes[id].left : nodes[id].right) = child;
                nodes.push_back({choose(first, last)});
            }
            id = child;
        }
    }
};

template<typename MaxPosition>
Number cut(Number offset, Number size, Number minimum, Number horizon, MaxPosition max_position) {
    // Schouten, Algorithm 8. Both endpoints of the candidate interval
    // are eligible, and repeated searches share the same random priorities.
    Number extent = std::min(size - offset, 2 * minimum + horizon);
    while (extent >= 2 * minimum) {
        extent = max_position(offset + minimum, offset + extent - minimum) - offset;
    }
    return extent;
}

void verify() {
    std::mt19937_64 rng(2026);
    // Materialize one random priority order, then check the range query
    // against a linear scan, including all overlapping intervals.
    for (Number length = 2; length <= 100; ++length) {
        RandomMaxima maxima(length, rng);
        std::vector<Number> rank(length);
        Number remaining = length;
        const auto assign = [&](auto&& assign, Number a, Number b) -> void {
            if (a > b) return;
            const Number pivot = maxima.max_position(a, b);
            rank[pivot] = remaining--;
            if (pivot > a) assign(assign, a, pivot - 1);
            if (pivot < b) assign(assign, pivot + 1, b);
        };
        assign(assign, 0, length - 1);
        auto linear = [&](Number a, Number b) -> Number {
            return std::max_element(rank.begin() + a, rank.begin() + b + 1) - rank.begin();
        };
        for (Number a = 0; a < length; ++a) {
            for (Number b = a; b < length; ++b) {
                assert(maxima.max_position(a,b) == linear(a,b));
            }
        }
        for (Number minimum = 1; minimum <= 30; ++minimum) {
            for (Number h : {0u, minimum, 8 * minimum}) {
                for (Number i = 0; i < length;) {
                    const Number size = cut(i, length, minimum, h, [&](Number a, Number b) {
                        return maxima.max_position(a,b);
                    });
                    assert(size == cut(i, length, minimum, h, linear));
                    assert((length < minimum ? size == length : size >= minimum) && size < 2 * minimum);
                    i += size;
                }
            }
        }
    }
}

int main(int argc, char** argv) {
    verify();
    if (argc == 1) return 0;
    if (argc < 6) return 1;
    const Number n = std::stoul(argv[1]);
    const Number h = std::stoul(argv[2]);
    std::mt19937_64 rng(std::stoull(argv[3]));
    const int repeats = std::stoi(argv[4]);
    std::vector<Count> counts(2 * n);
    for (int repeat = 0; repeat < repeats; ++repeat) {
        for (int f = 5; f < argc; ++f) {
            const Number length = std::stoul(argv[f]);
            RandomMaxima maxima(length, rng);
            for (Number offset = 0; offset < length;) {
                const Number size = cut(offset, length, n, h, [&](Number a, Number b) {
                    return maxima.max_position(a, b);
                });
                assert((length < n ? size == length : size >= n) && size < 2 * n);
                ++counts[size];
                offset += size;
            }
        }
    }
    for (Number size = 0; size < counts.size(); ++size) {
        if (counts[size]) std::cout << size << ',' << counts[size] << '\n';
    }
}
