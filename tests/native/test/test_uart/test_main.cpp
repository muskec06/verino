// Uart on the native backend: write, print, buffered and waiting reads, read_line.
#include <unity.h>
#include <verino.h>
#include <verino_native.h>

namespace native = vr::native;
vr::Uart gps{{1, 17, 16}, 9600};  // port, TX, RX

void setUp() { native::reset(); native::log_quiet(true); }
void tearDown() {}

static void test_begin_and_write() {
  TEST_ASSERT_TRUE(vr::detail::AutoBegin::begin_all());
  TEST_ASSERT_EQUAL_UINT32(9600, native::uart_baud(1));
  gps.write("$PMTK220,1000*1F\r\n");
  gps.print("rate=%d ok=%s", 5, "yes");
  TEST_ASSERT_EQUAL_STRING("$PMTK220,1000*1F\r\nrate=5 ok=yes", native::uart_output(1));
}

static void test_read_non_blocking_and_timeout() {
  uint8_t b[8];
  TEST_ASSERT_EQUAL_UINT(0, gps.read(b, sizeof b));  // nothing buffered, returns at once
  TEST_ASSERT_EQUAL_UINT32(0, vr::millis());
  native::uart_feed(1, "abc");
  TEST_ASSERT_EQUAL_UINT(3, gps.available());
  TEST_ASSERT_EQUAL_UINT(2, gps.read(b, 2));
  TEST_ASSERT_EQUAL_UINT(1, gps.read(b, 4, 50));     // waits up to 50 ms for 4 bytes
  TEST_ASSERT_EQUAL_CHAR('c', b[0]);
  TEST_ASSERT_EQUAL_UINT32(50, vr::millis());
}

static void test_read_line_across_calls() {
  char line[32];
  native::uart_feed(1, "$GPGGA,1");
  TEST_ASSERT_FALSE(gps.read_line(line, sizeof line));  // partial line stays in the buffer
  native::uart_feed(1, "23\r\n$GP");
  TEST_ASSERT_TRUE(gps.read_line(line, sizeof line));
  TEST_ASSERT_EQUAL_STRING("$GPGGA,123", line);
  TEST_ASSERT_FALSE(gps.read_line(line, sizeof line));
  native::uart_feed(1, "RMC\n");
  TEST_ASSERT_TRUE(gps.read_line(line, sizeof line));
  TEST_ASSERT_EQUAL_STRING("$GPRMC", line);
}

static void test_read_line_cuts_long_lines() {
  char line[5];
  native::uart_feed(1, "0123456789\nok\n");
  TEST_ASSERT_TRUE(gps.read_line(line, sizeof line));
  TEST_ASSERT_EQUAL_STRING("0123", line);
  TEST_ASSERT_TRUE(gps.read_line(line, sizeof line));
  TEST_ASSERT_EQUAL_STRING("ok", line);
}

static void test_read_line_timeout() {
  char line[8];
  TEST_ASSERT_FALSE(gps.read_line(line, sizeof line, 20));
  TEST_ASSERT_EQUAL_UINT32(20, vr::millis());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_begin_and_write);
  RUN_TEST(test_read_non_blocking_and_timeout);
  RUN_TEST(test_read_line_across_calls);
  RUN_TEST(test_read_line_cuts_long_lines);
  RUN_TEST(test_read_line_timeout);
  return UNITY_END();
}
