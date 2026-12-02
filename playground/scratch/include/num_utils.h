#pragma once

#include <iterator>
#include <numeric>
#include <type_traits>

namespace utils {

typedef unsigned long long ullong;

// meta programing for gcd
template <ullong A, ullong B>
struct GCD {
  static constexpr ullong value = GCD<B, A % B>::value;
};

template <ullong A>
struct GCD<A, 0> {
  static constexpr ullong value = A;
};

// meta programing for lcm
template <ullong A, ullong B>
struct LCM {
  static constexpr ullong value = A / GCD<A, B>::value * B;
};

constexpr ullong gcd(ullong a, ullong b) { return b == 0 ? a : gcd(b, a % b); }
constexpr ullong lcm(ullong a, ullong b) { return a / gcd(a, b) * b; }

namespace detail {

template <class T>
constexpr void check_integral() {
  static_assert(std::is_integral_v<T>, "requires integral type");
  static_assert(!std::is_same_v<std::remove_cv_t<T>, bool>, "bool is not supported");
}
}

template <class It>
auto gcd_range(It first, It last) {
  using T = typename std::iterator_traits<It>::value_type;
  detail::check_integral<T>();

  T u{0};
  for (; first != last; ++first) u = std::gcd(*first, u);
  return u;
}

template <class It>
auto lcm_range(It first, It last) {
  using T = typename std::iterator_traits<It>::value_type;
  detail::check_integral<T>();
  static_assert(sizeof(T) >= sizeof(int), "lcm overflows immediately on narrow types");

  T u{1};
  for (; first != last; ++first) {
    T x = *first;
    if (x != 0) u = std::lcm(u, x);
  }
  return u;
}

template <typename T, typename... Rest>
constexpr auto gcd_many(T first, Rest... rest) {
    using U = std::common_type_t<T, Rest...>;
    detail::check_integral<U>();

    U g = first < 0 ? static_cast<U>(-first) : first;
    ((g = std::gcd(g, static_cast<U>(rest))), ...);
    return g;
}

template <typename T, typename... Rest>
constexpr auto lcm_many(T first, Rest... rest) {
    using U = std::common_type_t<T, Rest...>;
    detail::check_integral<U>();
    static_assert(sizeof(U) >= sizeof(int), "lcm overflows immediately on narrow types");

    U u = static_cast<U>(first);
    // 跳过 0
    ((u = (rest == 0 ? u : std::lcm(u, static_cast<U>(rest)))), ...);
    return u;
}

}  // namespace utils