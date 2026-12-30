#pragma once

#include "CleanupTypes.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <vector>

namespace tattle::cleanup::crf {

inline constexpr double kNegInf = -std::numeric_limits<double>::infinity();

template <std::size_t N> inline bool isFiniteWeights(const CrfWeights<N>& w) noexcept {
    for (std::size_t i = 0; i < N; ++i) {
        if (!std::isfinite(w.start[i]) || !std::isfinite(w.end[i])) {
            return false;
        }
        for (std::size_t j = 0; j < N; ++j) {
            if (!std::isfinite(w.trans[i][j])) {
                return false;
            }
        }
    }
    return true;
}

inline double logSumExpAdd(double a, double b) noexcept {
    if (a == kNegInf) {
        return b;
    }
    if (b == kNegInf) {
        return a;
    }
    const double hi = std::max(a, b);
    return hi + std::log1p(std::exp(-std::abs(a - b)));
}

template <std::size_t N> struct Posteriors {
    std::vector<std::array<double, N>> alpha;
    std::vector<std::array<double, N>> beta;
    double z = kNegInf;
};

template <std::size_t N> class LinearChainCrf {
public:
    explicit LinearChainCrf(CrfWeights<N> weights)
        : m_weights(std::move(weights)) { }

    [[nodiscard]] const CrfWeights<N>& weights() const noexcept { return m_weights; }

    [[nodiscard]] std::vector<std::size_t> viterbi(const std::vector<std::array<float, N>>& emissions) const {
        const std::size_t n = emissions.size();
        if (n == 0) {
            return {};
        }
        std::array<double, N> prev {};
        for (std::size_t j = 0; j < N; ++j) {
            prev[j] = m_weights.start[j] + static_cast<double>(emissions[0][j]);
        }
        std::vector<std::array<std::size_t, N>> back(n);
        for (std::size_t t = 1; t < n; ++t) {
            std::array<double, N> curr {};
            for (std::size_t j = 0; j < N; ++j) {
                std::size_t bestFrom = 0;
                double bestVal = kNegInf;
                for (std::size_t i = 0; i < N; ++i) {
                    const double cand = prev[i] + m_weights.trans[i][j];
                    if (cand > bestVal) {
                        bestVal = cand;
                        bestFrom = i;
                    }
                }
                back[t][j] = bestFrom;
                curr[j] = bestVal + static_cast<double>(emissions[t][j]);
            }
            prev = curr;
        }
        std::vector<std::size_t> path(n, 0);
        std::size_t bestLast = 0;
        double bestEnd = kNegInf;
        for (std::size_t i = 0; i < N; ++i) {
            const double cand = prev[i] + m_weights.end[i];
            if (cand > bestEnd) {
                bestEnd = cand;
                bestLast = i;
            }
        }
        path[n - 1] = bestLast;
        for (std::size_t t = n - 1; t > 0; --t) {
            path[t - 1] = back[t][path[t]];
        }
        return path;
    }

    [[nodiscard]] std::vector<std::size_t> gated(const std::vector<std::array<float, N>>& emissions,
                                                 double floor) const {
        std::vector<std::size_t> path = viterbi(emissions);
        if (path.empty()) {
            return path;
        }
        const auto post = posteriors(emissions);
        if (!post.has_value()) {
            std::ranges::fill(path, 0);
            return path;
        }
        const std::size_t n = path.size();
        std::size_t a = 0;
        while (a < n) {
            if (path[a] == 0) {
                ++a;
                continue;
            }
            std::size_t b = a;
            while (b < n && path[b] != 0) {
                ++b;
            }
            std::array<double, N> restricted = post->alpha[a];
            restricted[0] = kNegInf;
            for (std::size_t t = a + 1; t < b; ++t) {
                restricted = forwardStep(emissions[t], restricted, true);
            }
            double mass = kNegInf;
            for (std::size_t j = 1; j < N; ++j) {
                mass = logSumExpAdd(mass, restricted[j] + post->beta[b - 1][j]);
            }
            if (std::exp(mass - post->z) < floor) {
                for (std::size_t t = a; t < b; ++t) {
                    path[t] = 0;
                }
            }
            a = b;
        }
        return path;
    }

    [[nodiscard]] std::vector<std::size_t> gatedBio(const std::vector<std::array<float, N>>& emissions,
                                                    double floor) const {
        std::vector<std::size_t> path = viterbi(emissions);
        if (path.empty()) {
            return path;
        }
        const auto post = posteriors(emissions);
        if (!post.has_value()) {
            std::ranges::fill(path, 0);
            return path;
        }
        const std::size_t n = path.size();
        std::size_t a = 0;
        while (a < n) {
            if (path[a] % 2 == 0) {
                path[a] = 0;
                ++a;
                continue;
            }
            const std::size_t inside = path[a] + 1;
            std::size_t b = a + 1;
            double internal = 0.0;
            while (b < n && path[b] == inside) {
                internal += m_weights.trans[path[b - 1]][inside] + static_cast<double>(emissions[b][inside]);
                ++b;
            }
            const double mass = post->alpha[a][path[a]] + internal + post->beta[b - 1][path[b - 1]];
            if (std::exp(mass - post->z) < floor) {
                for (std::size_t t = a; t < b; ++t) {
                    path[t] = 0;
                }
            }
            a = b;
        }
        return path;
    }

private:
    std::array<double, N> forwardStep(const std::array<float, N>& row, const std::array<double, N>& prev,
                                      bool deletedOnly) const noexcept {
        std::array<double, N> out {};
        for (std::size_t j = 0; j < N; ++j) {
            if (deletedOnly && j == 0) {
                out[j] = kNegInf;
                continue;
            }
            double acc = kNegInf;
            for (std::size_t i = 0; i < N; ++i) {
                acc = logSumExpAdd(acc, prev[i] + m_weights.trans[i][j]);
            }
            out[j] = static_cast<double>(row[j]) + acc;
        }
        return out;
    }

    std::optional<Posteriors<N>> posteriors(const std::vector<std::array<float, N>>& emissions) const {
        const std::size_t n = emissions.size();
        if (n == 0) {
            return std::nullopt;
        }
        Posteriors<N> post;
        post.alpha.assign(n, {});
        for (std::size_t j = 0; j < N; ++j) {
            post.alpha[0][j] = m_weights.start[j] + static_cast<double>(emissions[0][j]);
        }
        for (std::size_t t = 1; t < n; ++t) {
            post.alpha[t] = forwardStep(emissions[t], post.alpha[t - 1], false);
        }
        post.beta.assign(n, {});
        post.beta[n - 1] = m_weights.end;
        for (std::size_t t = n - 1; t > 0; --t) {
            for (std::size_t i = 0; i < N; ++i) {
                double acc = kNegInf;
                for (std::size_t j = 0; j < N; ++j) {
                    acc = logSumExpAdd(acc,
                                       m_weights.trans[i][j] + static_cast<double>(emissions[t][j]) + post.beta[t][j]);
                }
                post.beta[t - 1][i] = acc;
            }
        }
        double z = kNegInf;
        for (std::size_t i = 0; i < N; ++i) {
            z = logSumExpAdd(z, post.alpha[n - 1][i] + m_weights.end[i]);
        }
        if (!std::isfinite(z)) {
            return std::nullopt;
        }
        post.z = z;
        return post;
    }

    CrfWeights<N> m_weights;
};

inline bool actionBegins(std::size_t j) noexcept {
    return j == 0 || j == 1 || j == 3 || j == 4 || j == 7 || j == 8 || j == 11;
}

inline bool actionAllowed(std::size_t i, std::size_t j) noexcept {
    switch (i) {
        case 4:
        case 5:
            return j == 5 || j == 6;
        case 8:
        case 9:
            return j == 9 || j == 10;
        case 11:
        case 12:
            return j == 12 || j == 13;
        case 1:
        case 2:
            return j == 2 || actionBegins(j);
        case 13:
        case 14:
            return j == 14 || actionBegins(j);
        default:
            return actionBegins(j);
    }
}

inline LinearChainCrf<kActionStateCount> makeActionCrf(const CrfWeights<kActionStateCount>& weights, double keepBias) {
    CrfWeights<kActionStateCount> w = weights;
    for (std::size_t j = 0; j < kActionStateCount; ++j) {
        w.start[j] = actionBegins(j) ? (w.start[j] - (j != 0 ? keepBias : 0.0)) : kNegInf;
        if (j == 4 || j == 5 || j == 8 || j == 9 || j == 11 || j == 12) {
            w.end[j] = kNegInf;
        }
        for (std::size_t i = 0; i < kActionStateCount; ++i) {
            if (actionAllowed(i, j)) {
                w.trans[i][j] = w.trans[i][j] - ((i == 0 && j != 0) ? keepBias : 0.0);
            } else {
                w.trans[i][j] = kNegInf;
            }
        }
    }
    return LinearChainCrf<kActionStateCount>(w);
}

inline LinearChainCrf<kSpanStateCount> makeSpanCrf() {
    CrfWeights<kSpanStateCount> w {};
    for (std::size_t j = 2; j < kSpanStateCount; j += 2) {
        w.start[j] = kNegInf;
        for (std::size_t i = 0; i < kSpanStateCount; ++i) {
            if (i != j && i != j - 1) {
                w.trans[i][j] = kNegInf;
            }
        }
    }
    return LinearChainCrf<kSpanStateCount>(w);
}

inline Action actionForState(std::size_t state) noexcept {
    if (state == 0) {
        return Action::Keep;
    }
    if (state == 1 || state == 2) {
        return Action::DeleteOpener;
    }
    if (state >= 3 && state <= 6) {
        return Action::DeleteFiller;
    }
    if (state >= 7 && state <= 10) {
        return Action::DeleteRestart;
    }
    return Action::DeleteCorrection;
}

} // namespace tattle::cleanup::crf

namespace tattle::cleanup {

template <std::size_t N> bool CrfWeights<N>::isValid() const noexcept {
    return crf::isFiniteWeights(*this);
}

} // namespace tattle::cleanup
