#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <locale>
#include <numeric>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

namespace TaskVariant {

inline constexpr long double min_side = 0.1L;
inline constexpr long double max_side = 1'000'000.0L;
inline constexpr long double eps = std::numeric_limits<long double>::epsilon();
inline constexpr std::array<std::string_view, 4> fields{
    "сторона_a", "сторона_b", "сторона_c", "единицы_измерения"
};

struct Input {
    std::array<long double, 3> sides{};
    std::string units = "градусы";
    std::string parse_error;
};

struct Output {
    std::string type, angles, ratio;
};

namespace Detail {
class Reader {
    std::string_view body;
    std::size_t pos = 0;

    char next() const { return pos < body.size() ? body[pos] : '\0'; }

    bool take(char c) {
        if (pos == body.size() || body[pos] != c) return false;
        ++pos;
        return true;
    }

    bool digits() {
        auto start = pos;
        while (next() >= '0' && next() <= '9') ++pos;
        return pos != start;
    }

    bool hex4(unsigned& value) {
        value = 0;
        for (int i = 0; i < 4; ++i) {
            char c = next();
            int digit = c >= '0' && c <= '9' ? c - '0'
                      : c >= 'a' && c <= 'f' ? c - 'a' + 10
                      : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (digit < 0) return false;
            value = 16 * value + static_cast<unsigned>(digit);
            ++pos;
        }
        return true;
    }

    bool unicode(std::string& value) {
        unsigned cp;
        if (!hex4(cp)) return false;
        if (cp >= 0xD800 && cp <= 0xDFFF) {
            unsigned low;
            if (cp >= 0xDC00 || !take('\\') || !take('u') ||
                !hex4(low) || low < 0xDC00 || low > 0xDFFF) return false;
            cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
        }
        if (cp < 0x80) {
            value += static_cast<char>(cp);
        } else {
            auto append = [&](unsigned byte) { value += static_cast<char>(byte); };
            if (cp >= 0x10000) {
                append(0xF0 | (cp >> 18));
                append(0x80 | ((cp >> 12) & 63));
                append(0x80 | ((cp >> 6) & 63));
            } else if (cp >= 0x800) {
                append(0xE0 | (cp >> 12));
                append(0x80 | ((cp >> 6) & 63));
            } else {
                append(0xC0 | (cp >> 6));
            }
            append(0x80 | (cp & 63));
        }
        return true;
    }

public:
    explicit Reader(std::string_view text) : body(text) {}

    void spaces() {
        while (next() == ' ' || next() == '\t' ||
               next() == '\r' || next() == '\n') ++pos;
    }

    bool token(char c) { spaces(); return take(c); }
    bool done() { spaces(); return pos == body.size(); }

    bool string(std::string& value) {
        value.clear();
        if (!token('"')) return false;
        while (pos < body.size()) {
            char c = body[pos++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 32) return false;
            if (c != '\\') {
                value += c;
                continue;
            }
            if (pos == body.size()) return false;
            char escaped = body[pos++];
            constexpr std::string_view marks = "\"\\/bfnrt";
            constexpr std::string_view decoded = "\"\\/\b\f\n\r\t";
            auto index = marks.find(escaped);
            if (index != std::string_view::npos) {
                value += decoded[index];
            } else if (escaped != 'u' || !unicode(value)) {
                return false;
            }
        }
        return false;
    }

    bool number(long double& value) {
        spaces();
        auto start = pos;
        take('-');
        if (!take('0') && !digits()) return false;
        if (take('.') && !digits()) return false;
        if (take('e') || take('E')) {
            if (!take('+')) take('-');
            if (!digits()) return false;
        }
        std::istringstream input{std::string(body.substr(start, pos - start))};
        input.imbue(std::locale::classic());
        return (input >> value) && input.eof() && std::isfinite(value);
    }
};

inline std::array<long double, 3> sorted(std::array<long double, 3> sides) {
    std::sort(sides.begin(), sides.end());
    return sides;
}

inline long double cosine_numerator(long double side, long double u, long double v) {
    if (u < v) std::swap(u, v);
    return std::fma(v, v, (u - side) * (u + side));
}

inline bool equal(long double a, long double b) {
    return std::abs(a - b) <= 8 * eps * std::max(a, b);
}

inline std::string ratio(const std::array<long double, 3>& sides) {
    constexpr long double scale = 1'000'000.0L;
    std::array<std::int64_t, 3> integers{};
    bool on_grid = true;
    for (std::size_t i = 0; i < sides.size(); ++i) {
        long double scaled = sides[i] * scale;
        long double nearest = std::round(scaled);
        integers[i] = static_cast<std::int64_t>(nearest);
        on_grid = on_grid && std::abs(scaled - nearest) <= 4 * eps * scaled;
    }
    std::ostringstream text;
    text.imbue(std::locale::classic());
    if (on_grid) {
        auto [a, b, c] = integers;
        auto divisor = std::gcd(std::gcd(a, b), c);
        text << a / divisor << ':' << b / divisor << ':' << c / divisor;
    } else {
        auto base = *std::min_element(sides.begin(), sides.end());
        text << std::fixed << std::setprecision(6)
             << sides[0] / base << ':' << sides[1] / base << ':' << sides[2] / base;
    }
    return text.str();
}
}  // namespace Detail

inline Input parse(const std::string& body) {
    Detail::Reader reader(body);
    Input in;
    auto fail = [&](std::string message) {
        in.parse_error = std::move(message);
        return in;
    };

    if (!reader.token('{')) return fail("Ожидается объект JSON");
    std::array<bool, 4> seen{};
    if (!reader.token('}')) {
        do {
            std::string key;
            if (!reader.string(key) || !reader.token(':'))
                return fail("Некорректный объект JSON");
            auto field = std::find(fields.begin(), fields.end(), key);
            if (field == fields.end()) return fail("Неизвестный параметр");
            auto i = static_cast<std::size_t>(field - fields.begin());
            if (seen[i]) return fail("Параметр задан повторно: " + key);
            seen[i] = true;
            if (i < in.sides.size()) {
                if (!reader.number(in.sides[i]))
                    return fail(key + " — ожидается конечное число JSON");
            } else if (!reader.string(in.units)) {
                return fail(key + " — ожидается строка");
            }
        } while (reader.token(','));
        if (!reader.token('}')) return fail("Некорректный объект JSON");
    }
    if (!reader.done()) return fail("Лишние символы после объекта JSON");
    for (std::size_t i = 0; i < in.sides.size(); ++i) {
        if (!seen[i]) return fail("Отсутствует параметр: " + std::string(fields[i]));
    }
    return in;
}

inline std::string validate(const Input& in) {
    if (!in.parse_error.empty()) return in.parse_error;
    for (std::size_t i = 0; i < in.sides.size(); ++i) {
        auto side = in.sides[i];
        if (!std::isfinite(side) || side < min_side || side > max_side)
            return std::string(fields[i]) + " вне диапазона [0.1; 1000000]";
    }
    if (in.units != "градусы" && in.units != "радианы")
        return "Допустимые единицы измерения — градусы или радианы";
    auto [x, y, z] = Detail::sorted(in.sides);
    if (x - (z - y) <= 4 * eps * z)
        return "Стороны не образуют невырожденный треугольник";
    return {};
}

inline Output calculate(const Input& in) {
    auto [x, y, z] = Detail::sorted(in.sides);
    auto difference = z - y;
    auto four_area = std::sqrt((z + (y + x)) * (x - difference) *
                               (x + difference) * (z + (y - x)));

    auto delta = Detail::cosine_numerator(z, x, y);
    auto tolerance = 8 * eps * std::max(x * x, difference * (z + y));
    std::string angle_type = "прямоугольный";
    if (delta > tolerance) angle_type = "остроугольный";
    if (delta < -tolerance) angle_type = "тупоугольный";

    std::string type = angle_type;
    if (Detail::equal(x, z)) {
        type = "равносторонний";
    } else if (Detail::equal(x, y) || Detail::equal(y, z)) {
        type = "равнобедренный, " + angle_type;
    }

    bool degrees = in.units == "градусы";
    long double factor = degrees ? 180.0L / std::acos(-1.0L) : 1.0L;
    std::ostringstream angles;
    angles.imbue(std::locale::classic());
    angles << "Углы: " << std::fixed << std::setprecision(2);
    for (std::size_t i = 0; i < in.sides.size(); ++i) {
        if (i != 0) angles << ", ";
        auto cos_num = Detail::cosine_numerator(
            in.sides[i], in.sides[(i + 1) % 3], in.sides[(i + 2) % 3]);
        angles << std::atan2(four_area, cos_num) * factor
               << (degrees ? "°" : " рад");
    }
    return {"Тип: " + type, angles.str(), "Соотношение: " + Detail::ratio(in.sides)};
}

inline std::string to_json(const Output& out) {
    // Значения сформированы модулем из констант и десятичных чисел.
    return "{\"тип_треугольника\":\"" + out.type +
           "\",\"значения_углов\":\"" + out.angles +
           "\",\"соотношение_сторон\":\"" + out.ratio + "\"}";
}

}  // namespace TaskVariant
