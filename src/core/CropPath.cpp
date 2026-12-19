#include "core/CropPath.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace tc {

namespace {

constexpr double kMiddle = 0.5;
constexpr double kStill = 0.01;  // moves smaller than 1% of the frame are not worth following

std::string num(double v) {
    std::string s = std::format("{:.3f}", v);
    while (s.back() == '0') {
        s.pop_back();
    }
    if (s.back() == '.') {
        s.pop_back();
    }
    return s;
}

}  // namespace

std::optional<double> people_center(const std::vector<PersonBox>& people, double window) {
    if (people.empty()) {
        return std::nullopt;
    }
    double weight = 0.0;
    double sum = 0.0;
    double left = 1.0;
    double right = 0.0;
    const PersonBox* biggest = &people.front();
    for (const auto& p : people) {
        const double w = std::max(1e-6, p.width * p.height * p.confidence);
        sum += (p.x + p.width / 2.0) * w;
        weight += w;
        left = std::min(left, p.x);
        right = std::max(right, p.x + p.width);
        if (p.width * p.height * p.confidence > biggest->width * biggest->height * biggest->confidence) {
            biggest = &p;
        }
    }
    if (right - left <= window) {
        return sum / weight;
    }
    return biggest->x + biggest->width / 2.0;
}

std::vector<CropKey> crop_path(const std::vector<CropSample>& samples, double window) {
    const double half = std::clamp(window, 0.0, 1.0) / 2.0;
    const auto clamp_center = [&](double c) { return std::clamp(c, half, 1.0 - half); };
    std::vector<CropKey> raw;
    std::optional<double> held;
    for (const auto& s : samples) {
        if (const auto c = people_center(s.people, window)) {
            held = c;
        }
        raw.push_back({s.t_s, held.value_or(-1.0)});
    }
    if (!held) {
        return {{0.0, clamp_center(kMiddle)}};
    }
    // Before the first detection: the first position seen.
    const auto first = std::ranges::find_if(raw, [](const CropKey& k) { return k.center >= 0.0; });
    for (auto it = raw.begin(); it != first; ++it) {
        it->center = first->center;
    }
    // Smooth over neighbours, then limit the speed.
    std::vector<CropKey> keys = raw;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        const std::size_t a = i == 0 ? 0 : i - 1;
        const std::size_t b = std::min(raw.size() - 1, i + 1);
        double sum = 0.0;
        for (std::size_t j = a; j <= b; ++j) {
            sum += raw[j].center;
        }
        keys[i].center = sum / static_cast<double>(b - a + 1);
    }
    for (std::size_t i = 1; i < keys.size(); ++i) {
        const double dt = std::max(0.0, keys[i].t_s - keys[i - 1].t_s);
        const double limit = kCropMaxSpeed * dt;
        keys[i].center = std::clamp(keys[i].center, keys[i - 1].center - limit, keys[i - 1].center + limit);
    }
    for (auto& k : keys) {
        k.center = clamp_center(k.center);
    }
    const auto [lo, hi] = std::ranges::minmax(keys, {}, &CropKey::center);
    if (hi.center - lo.center < kStill) {
        double sum = 0.0;
        for (const auto& k : keys) {
            sum += k.center;
        }
        return {{0.0, sum / static_cast<double>(keys.size())}};
    }
    keys.front().t_s = 0.0;
    return keys;
}

std::string crop_x_expression(const std::vector<CropKey>& keys, int scaled_width, int out_width) {
    const auto px = [&](double center) {
        const double x = center * scaled_width - out_width / 2.0;
        return std::clamp(x, 0.0, static_cast<double>(std::max(0, scaled_width - out_width)));
    };
    if (keys.empty()) {
        return num(px(kMiddle));
    }
    if (keys.size() == 1) {
        return num(std::round(px(keys.front().center)));
    }
    // if(lt(t,t1), x0+(x1-x0)*(t-t0)/(t1-t0), if(lt(t,t2), ...)), holding the last position.
    std::string expr = num(std::round(px(keys.back().center)));
    for (std::size_t i = keys.size() - 1; i > 0; --i) {
        const auto& a = keys[i - 1];
        const auto& b = keys[i];
        const double span = std::max(1e-3, b.t_s - a.t_s);
        const double xa = px(a.center);
        const double xb = px(b.center);
        const std::string line = std::format("{}+{}*(t-{})", num(xa), num((xb - xa) / span), num(a.t_s));
        expr = std::format("if(lt(t,{}),{},{})", num(b.t_s), line, expr);
    }
    return expr;
}

}  // namespace tc
