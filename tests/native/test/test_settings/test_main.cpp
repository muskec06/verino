// vr::Settings on the native backend: values, structs, strings, kinds, namespaces, erase, names.
#include <unity.h>
#include <verino.h>
#include <verino_native.h>
#include <verino_settings.h>

namespace native = vr::native;

void setUp() { native::reset(); native::log_quiet(true); }
void tearDown() {}

struct Cal { float offset_c; int16_t gain; uint8_t flags; };

static void test_values_survive_a_new_object() {
  {
    vr::Settings s{"app"};
    TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(s.set("offset_c", 0.4f)));
    TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(s.set("boots", uint32_t(7))));
    TEST_ASSERT_EQUAL(int(vr::Err::Ok), int(s.set("cal", Cal{1.5f, -3, 2})));
  }
  vr::Settings s{"app"};   // after a "reboot"
  TEST_ASSERT_EQUAL_FLOAT(0.4f, *s.get<float>("offset_c"));
  TEST_ASSERT_EQUAL_UINT32(7, *s.get<uint32_t>("boots"));
  Cal c = *s.get<Cal>("cal");
  TEST_ASSERT_EQUAL_FLOAT(1.5f, c.offset_c);
  TEST_ASSERT_EQUAL(-3, c.gain);
  TEST_ASSERT_EQUAL(2, c.flags);
}

static void test_absent_or_other_size_is_nothing() {
  vr::Settings s{"app"};
  TEST_ASSERT_FALSE(s.get<int>("none").has_value());
  s.set("small", uint8_t(5));
  TEST_ASSERT_FALSE(s.get<uint32_t>("small").has_value());   // stored with 1 byte
  TEST_ASSERT_EQUAL_FLOAT(2.0f, s.get<float>("none").value_or(2.0f));
}

static void test_strings() {
  vr::Settings s{"app"};
  s.set_str("name", "greenhouse-1");
  char buf[16];
  TEST_ASSERT_TRUE(s.get_str("name", buf, sizeof buf));
  TEST_ASSERT_EQUAL_STRING("greenhouse-1", buf);
  char tiny[4];
  TEST_ASSERT_FALSE(s.get_str("name", tiny, sizeof tiny));   // does not fit
  TEST_ASSERT_EQUAL_STRING("", tiny);
  TEST_ASSERT_FALSE(s.get<uint32_t>("name").has_value());   // a string is not a value
  TEST_ASSERT_TRUE(s.has("name"));
}

static void test_namespaces_and_erase() {
  vr::Settings a{"a"}, b{"b"};
  a.set("x", 1);
  b.set("x", 2);
  TEST_ASSERT_EQUAL(1, *a.get<int>("x"));
  TEST_ASSERT_EQUAL(2, *b.get<int>("x"));
  a.erase("x");
  TEST_ASSERT_FALSE(a.has("x"));
  b.set("y", 3);
  b.erase_all();
  TEST_ASSERT_FALSE(b.has("x"));
  TEST_ASSERT_FALSE(b.has("y"));
}

static void test_names_are_checked() {
  vr::Settings s{"app"};
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(s.set("a_key_longer_than_15", 1)));
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(s.set("", 1)));
  vr::Settings bad{"namespace_too_long"};
  TEST_ASSERT_EQUAL(int(vr::Err::Invalid), int(bad.set("k", 1)));
}

static void test_reset_erases() {
  vr::Settings s{"app"};
  s.set("k", 1);
  native::reset();
  TEST_ASSERT_FALSE(s.has("k"));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_values_survive_a_new_object);
  RUN_TEST(test_absent_or_other_size_is_nothing);
  RUN_TEST(test_strings);
  RUN_TEST(test_namespaces_and_erase);
  RUN_TEST(test_names_are_checked);
  RUN_TEST(test_reset_erases);
  return UNITY_END();
}
