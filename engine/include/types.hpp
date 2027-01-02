#pragma once
#include <charconv>
#include <cstdint>
#include <limits>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>

using OrderId = std::uint64_t;
using Quantity = std::int64_t;
using TimestampNs = std::uint64_t;
enum class Side : std::uint8_t { Buy, Sell };
enum class OrderType : std::uint8_t { LIMIT, MARKET };

template <typename T>
T parse_integer(std::string_view text) {
    static_assert(std::is_integral_v<T>);
    if (text.empty()) throw std::invalid_argument("Empty integer");
    T value{};
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.empty() || result.ec != std::errc{} || result.ptr != text.data() + text.size())
        throw std::invalid_argument("Invalid integer");
    return value;
}

// Storage unit = 0.0001 currency units. Instrument tick size is a separate rule.
// No implicit conversion from floating point or raw integers is allowed.
class Price {
public:
    static constexpr std::int64_t scale = 10'000;
    constexpr Price() = default;
    static Price from_units(std::int64_t units) {
        if (units < 0) throw std::invalid_argument("Negative price");
        return Price(units);
    }
    static Price from_decimal(std::string_view text) {
        if (text.empty()) throw std::invalid_argument("Empty price");
        std::int64_t whole = 0, fraction = 0;
        unsigned digits = 0;
        bool dot = false, whole_digit = false;
        for (char c : text) {
            if (c == '.' && !dot && whole_digit) { dot = true; continue; }
            if (c < '0' || c > '9') throw std::invalid_argument("Invalid decimal price");
            const int digit = c - '0';
            if (dot) {
                if (++digits > 4) throw std::invalid_argument("Price has more than four decimals");
                fraction = fraction * 10 + digit;
            } else {
                whole_digit = true;
                if (whole > (std::numeric_limits<std::int64_t>::max() / scale - digit) / 10)
                    throw std::out_of_range("Price overflow");
                whole = whole * 10 + digit;
            }
        }
        if (dot && digits == 0) throw std::invalid_argument("Missing price fraction");
        while (digits++ < 4) fraction *= 10;
        if (whole > (std::numeric_limits<std::int64_t>::max() - fraction) / scale)
            throw std::out_of_range("Price overflow");
        return Price(whole * scale + fraction);
    }
    constexpr std::int64_t units() const { return units_; }
    // Explicit boundary conversion for legacy reporting only, never book keys.
    double to_double() const { return static_cast<double>(units_) / scale; }
    std::string to_string() const {
        const auto fraction = std::to_string(units_ % scale);
        return std::to_string(units_ / scale) + "." + std::string(4 - fraction.size(), '0') + fraction;
    }
    friend constexpr bool operator<(Price a, Price b) { return a.units_ < b.units_; }
    friend constexpr bool operator>(Price a, Price b) { return b < a; }
    friend constexpr bool operator==(Price a, Price b) { return a.units_ == b.units_; }
    friend constexpr bool operator!=(Price a, Price b) { return !(a == b); }
    friend std::ostream& operator<<(std::ostream& out, Price p) { return out << p.to_string(); }
private:
    explicit constexpr Price(std::int64_t units) : units_(units) {}
    std::int64_t units_ = 0;
};
