// vr::format: every supported conversion, edge values, rounding and truncation.
#include <unity.h>
#include <verino.h>
#include <climits>
#include <cstring>

static char buf[64];
#define EXPECT(expected, ...)                                   \
  do {                                                          \
    size_t n_ = vr::format(buf, sizeof buf, __VA_ARGS__);       \
    TEST_ASSERT_EQUAL_STRING(expected, buf);                    \
    TEST_ASSERT_EQUAL_UINT(strlen(expected), n_);               \
  } while (0)

void setUp() {}
void tearDown() {}

static void test_integers() {
  EXPECT("0", "%d", 0);
  EXPECT("42 -42", "%d %i", 42, -42);
  EXPECT("2147483647", "%d", INT_MAX);
  EXPECT("-2147483648", "%d", INT_MIN);  // negation must not overflow
  EXPECT("4294967295", "%u", UINT_MAX);
  EXPECT("ff FF 0", "%x %X %x", 0xFFu, 0xFFu, 0u);
  EXPECT("deadbeef DEADBEEF", "%x %X", 0xDEADBEEFu, 0xDEADBEEFu);  // high bit set, unsigned
}

static void test_length_modifiers() {
  EXPECT("1795165200 -5 x", "%lld %lld %s", 1795165200LL, -5LL, "x");   // the argument after stays in place
  EXPECT("18446744073709551615", "%llu", ULLONG_MAX);
  EXPECT("-9223372036854775808", "%lld", LLONG_MIN);
  EXPECT("ffffffffff", "%llx", 0xFFFFFFFFFFULL);
  EXPECT("7 8 9 3 y", "%ld %zu %hd %hhu %s", 7L, size_t(8), short(9), (unsigned char)3, "y");
  EXPECT("123456789012", "%jd", intmax_t(123456789012));
}

static void test_width_and_padding() {
  EXPECT("   42", "%5d", 42);
  EXPECT("00042", "%05d", 42);
  EXPECT("-0042", "%05d", -42);
  EXPECT("  -42", "%5d", -42);
  EXPECT("0a", "%02x", 10u);
  EXPECT("123456", "%3d", 123456);  // width is a minimum
  EXPECT("   ab", "%5s", "ab");
  EXPECT("  x", "%3c", 'x');
}

static void test_text() {
  EXPECT("a-Z", "%c-%c", 'a', 'Z');
  EXPECT("hello world", "%s %s", "hello", "world");
  EXPECT("(null)", "%s", static_cast<const char*>(nullptr));
  EXPECT("abc", "%.3s", "abcdef");
  EXPECT("abc", "%.*s", 3, "abcdef");             // precision from the arguments
  const char data[3] = {'x', 'y', 'z'};           // not NUL-terminated, like MQTT payloads
  EXPECT("[xyz]", "[%.*s]", 3, data);
  EXPECT("abcdef", "%.*s", -1, "abcdef");         // negative precision: as if none
  EXPECT("  ab|7", "%4.*s|%d", 2, "abc", 7);      // width still applies, later arguments still line up
  EXPECT("100%", "%d%%", 100);
  EXPECT("plain", "plain");
}

static void test_unknown_and_lone_percent() {
  EXPECT("%q", "%q");
  EXPECT("50%", "50%");
}

static void test_floats() {
  EXPECT("3.14", "%f", 3.14159);  // default precision is 2
  EXPECT("3.1", "%.1f", 3.14159);
  EXPECT("3", "%.0f", 3.14159);
  EXPECT("-1.50", "%.2f", -1.5);
  EXPECT("0.05", "%.2f", 0.05);   // leading zeros of the fraction
  EXPECT("0.001", "%.3f", 0.001);
  EXPECT("1.000000", "%.6f", 1.0);
  EXPECT("1.000000", "%.9f", 1.0);  // precision above 6 is clamped to 6
}

static void test_float_rounding() {
  EXPECT("1.00", "%.2f", 0.999);    // carry into the whole part
  EXPECT("10.0", "%.1f", 9.96);
  EXPECT("2.5", "%.1f", 2.45f + 0.001f);
  EXPECT("0.00", "%.2f", -0.001);   // no "-0.00"
  EXPECT("25.1", "%.1f", 25.0825);
  EXPECT("  1.5", "%5.1f", 1.5);
  EXPECT("001.5", "%05.1f", 1.5);
  EXPECT("-01.5", "%05.1f", -1.5);
}

static void test_float_special() {
  volatile float zero = 0.0f;
  EXPECT("nan", "%f", double(zero / zero));
  EXPECT("inf", "%f", double(1.0f / zero));
  EXPECT("-inf", "%f", double(-1.0f / zero));
  EXPECT("ovf", "%f", 1e10);
  EXPECT("4000000000.00", "%f", 4e9);
}

static void test_truncation() {
  char small[6];
  size_t n = vr::format(small, sizeof small, "%s", "abcdefgh");
  TEST_ASSERT_EQUAL_STRING("abcde", small);  // always terminated
  TEST_ASSERT_EQUAL_UINT(8, n);              // full length, like snprintf
  n = vr::format(small, sizeof small, "%d", -123456);
  TEST_ASSERT_EQUAL_STRING("-1234", small);
  TEST_ASSERT_EQUAL_UINT(7, n);
  char one[1] = {'x'};
  TEST_ASSERT_EQUAL_UINT(3, vr::format(one, 1, "abc"));
  TEST_ASSERT_EQUAL_CHAR('\0', one[0]);
  TEST_ASSERT_EQUAL_UINT(3, vr::format(nullptr, 0, "abc"));  // size query
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_integers);
  RUN_TEST(test_width_and_padding);
  RUN_TEST(test_text);
  RUN_TEST(test_unknown_and_lone_percent);
  RUN_TEST(test_length_modifiers);
  RUN_TEST(test_floats);
  RUN_TEST(test_float_rounding);
  RUN_TEST(test_float_special);
  RUN_TEST(test_truncation);
  return UNITY_END();
}
