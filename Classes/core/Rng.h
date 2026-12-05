#pragma once

#include <cstdint>
#include <cstddef>
#include <utility>
#include <vector>

namespace ht {

// 线性同余发生器。同一个种子必然产出同一串结果，
// 所以「这一局的牌序」可以完全复现，方便调 bug 和做录像回放。
class Rng {
public:
    explicit Rng(std::uint32_t seed = 1u)
        : _state(seed == 0u ? 1u : seed) {}

    std::uint32_t next() {
        _state = _state * 1664525u + 1013904223u;
        return _state;
    }

    int range(int lo, int hi) {
        if (hi <= lo) {
            return lo;
        }
        const std::uint32_t span = static_cast<std::uint32_t>(hi - lo + 1);
        // 取高位而不是低位：这个 LCG 的低位相关性极强 —— next() % 2 的奇偶
        // 是严格交替的，next() % 小数字基本等于一个周期很短的固定序列。
        // 拿它做「按权重抽档位」时，配置的 60/30/10 会实测成 72/22/6，
        // 概率表当场变成一句空话。高位没有这个问题。
        return lo + static_cast<int>((next() >> 11) % span);
    }

    template <typename T>
    void shuffle(std::vector<T>& items) {
        for (std::size_t i = items.size(); i > 1; --i) {
            // 同上：低位取模会让「最后几次交换」退化成固定节拍，
            // 洗出来的牌堆前几张几乎没动过。
            const std::size_t j = static_cast<std::size_t>((next() >> 11) % i);
            std::swap(items[i - 1], items[j]);
        }
    }

private:
    std::uint32_t _state;
};

}
