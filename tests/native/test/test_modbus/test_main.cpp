// RS-485 and Modbus RTU (verino_modbus.h) on the native backend: master and slave on two simulated UARTs that
// are wired to each other, frames checked byte by byte.
#include <unity.h>
#include <verino.h>
#include <verino_modbus.h>
#include <verino_native.h>
#include <cstring>

namespace native = vr::native;
using vr::Err;

constexpr vr::PinId DE = 9;
vr::Uart master_uart{{1, 10, 11}, 9600};
vr::Uart slave_uart{{2, 12, 13}, 9600};
vr::Rs485 bus{master_uart, DE};
vr::modbus::Master mb{bus};
vr::modbus::Slave dev{slave_uart, 7};

uint16_t hold[4];
uint16_t inputs[3] = {2301, 52, 0xBEEF};
uint8_t coils[2];
uint8_t discrete[1] = {0b101};
int writes = 0;
uint16_t last_addr = 0, last_count = 0;
bool de_high_while_sending = false;
bool corrupt_answer = false;

// The wire: what the master sends reaches the slave, which answers at once; and back.
static void to_slave(void*, const uint8_t* d, size_t n) {
  de_high_while_sending = native::pin_level(DE);
  native::uart_feed(2, d, n);
  dev.poll();
}
static void to_master(void*, const uint8_t* d, size_t n) {
  uint8_t c[vr::modbus::kMaxFrame];
  std::memcpy(c, d, n);
  if (corrupt_answer) c[n - 1] ^= 0x01;
  native::uart_feed(1, c, n);
}
static void on_write(void*, uint8_t, uint16_t addr, uint16_t count) {
  ++writes;
  last_addr = addr;
  last_count = count;
}

void setUp() {
  native::reset();
  native::log_quiet(true);
  TEST_ASSERT_TRUE(vr::detail::AutoBegin::begin_all());
  std::memset(hold, 0, sizeof hold);
  std::memset(coils, 0, sizeof coils);
  writes = 0;
  corrupt_answer = false;
  dev.holding(hold, 4, 0x10);   // registers 0x10..0x13
  dev.input(inputs, 3);
  dev.coils(coils, 12);
  dev.discrete(discrete, 3);
  dev.on_write(on_write);
  native::uart_on_write(1, to_slave);
  native::uart_on_write(2, to_master);
}
void tearDown() {}

static void test_crc_and_request_bytes() {
  const uint8_t f[] = {0x01, 0x03, 0x00, 0x00, 0x00, 0x0A};
  TEST_ASSERT_EQUAL_HEX16(0xCDC5, vr::modbus::crc16(f, sizeof f));   // sent C5 CD
  native::uart_on_write(1, nullptr);
  TEST_ASSERT_EQUAL(int(Err::Timeout), int(mb.read_holding(1, 0, 10, hold)));
  uint8_t out[16];
  TEST_ASSERT_EQUAL(8, native::uart_take(1, out, sizeof out));
  const uint8_t want[] = {0x01, 0x03, 0x00, 0x00, 0x00, 0x0A, 0xC5, 0xCD};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(want, out, 8);
}

static void test_read_input_and_holding() {
  uint16_t v[3] = {};
  TEST_ASSERT_EQUAL(int(Err::Ok), int(mb.read_input(7, 0, 3, v)));
  TEST_ASSERT_EQUAL_UINT16(2301, v[0]);
  TEST_ASSERT_EQUAL_UINT16(52, v[1]);
  TEST_ASSERT_EQUAL_HEX16(0xBEEF, v[2]);
  hold[1] = 77;
  TEST_ASSERT_EQUAL(int(Err::Ok), int(mb.read_holding(7, 0x11, 1, v)));
  TEST_ASSERT_EQUAL_UINT16(77, v[0]);
  TEST_ASSERT_TRUE(de_high_while_sending);
  TEST_ASSERT_FALSE(native::pin_level(DE));   // released after the frame
  TEST_ASSERT_EQUAL_UINT32(2, dev.requests());
}

static void test_writes() {
  TEST_ASSERT_EQUAL(int(Err::Ok), int(mb.write_register(7, 0x12, 1234)));
  TEST_ASSERT_EQUAL_UINT16(1234, hold[2]);
  const uint16_t vals[] = {1, 2, 3};
  TEST_ASSERT_EQUAL(int(Err::Ok), int(mb.write_registers(7, 0x11, 3, vals)));
  TEST_ASSERT_EQUAL_UINT16(1, hold[1]);
  TEST_ASSERT_EQUAL_UINT16(3, hold[3]);
  TEST_ASSERT_EQUAL(2, writes);
  TEST_ASSERT_EQUAL_UINT16(0x11, last_addr);
  TEST_ASSERT_EQUAL_UINT16(3, last_count);
}

static void test_coils_and_discrete() {
  TEST_ASSERT_EQUAL(int(Err::Ok), int(mb.write_coil(7, 9, true)));
  TEST_ASSERT_EQUAL_HEX8(0x02, coils[1]);
  const uint8_t bits[] = {0xA5};
  TEST_ASSERT_EQUAL(int(Err::Ok), int(mb.write_coils(7, 0, 8, bits)));
  TEST_ASSERT_EQUAL_HEX8(0xA5, coils[0]);
  uint8_t got[2] = {};
  TEST_ASSERT_EQUAL(int(Err::Ok), int(mb.read_coils(7, 0, 10, got)));
  TEST_ASSERT_EQUAL_HEX8(0xA5, got[0]);
  TEST_ASSERT_EQUAL_HEX8(0x02, got[1]);   // coil 9
  TEST_ASSERT_EQUAL(int(Err::Ok), int(mb.read_discrete(7, 0, 3, got)));
  TEST_ASSERT_EQUAL_HEX8(0x05, got[0]);
}

static void test_exceptions() {
  uint16_t v[2];
  TEST_ASSERT_EQUAL(int(Err::Nack), int(mb.read_holding(7, 0x13, 2, v)));   // 0x14 is past the table
  TEST_ASSERT_EQUAL_UINT8(vr::modbus::IllegalAddress, mb.exception());
  TEST_ASSERT_EQUAL(int(Err::Invalid), int(mb.read_holding(7, 0x10, 0, v)));   // refused before sending
  TEST_ASSERT_EQUAL(int(Err::Nack), int(mb.write_coil(7, 100, true)));
  TEST_ASSERT_EQUAL_UINT8(vr::modbus::IllegalAddress, mb.exception());
  TEST_ASSERT_EQUAL(int(Err::Ok), int(mb.read_input(7, 0, 1, v)));
  TEST_ASSERT_EQUAL_UINT8(0, mb.exception());
}

static void test_other_unit_and_bad_answer() {
  uint16_t v[1];
  TEST_ASSERT_EQUAL(int(Err::Timeout), int(mb.read_input(8, 0, 1, v)));   // nobody is unit 8
  corrupt_answer = true;
  TEST_ASSERT_EQUAL(int(Err::Invalid), int(mb.read_input(7, 0, 1, v)));
}

static void test_broadcast_write() {
  TEST_ASSERT_EQUAL(int(Err::Ok), int(mb.write_register(0, 0x10, 99)));
  TEST_ASSERT_EQUAL_UINT16(99, hold[0]);
  uint8_t out[16];
  TEST_ASSERT_EQUAL(0, native::uart_take(2, out, sizeof out));   // the slave did not answer
  TEST_ASSERT_EQUAL(0u, master_uart.available());
}

static void test_slave_unknown_function_and_half_frame() {
  native::uart_on_write(2, nullptr);
  uint8_t f[6] = {7, 0x2B, 0x0E, 0x01};   // read device identification: not served
  vr::modbus::detail::seal(f, 4);
  native::uart_feed(2, f, 6);
  TEST_ASSERT_FALSE(dev.poll());          // length unknown: wait for the silence
  native::advance_ms(60);
  TEST_ASSERT_TRUE(dev.poll());
  uint8_t out[8];
  TEST_ASSERT_EQUAL(5, native::uart_take(2, out, sizeof out));
  TEST_ASSERT_EQUAL_HEX8(0xAB, out[1]);
  TEST_ASSERT_EQUAL_HEX8(vr::modbus::IllegalFunction, out[2]);
  const uint8_t half[] = {7, 3, 0, 0x10};
  native::uart_feed(2, half, sizeof half);
  TEST_ASSERT_FALSE(dev.poll());
  native::advance_ms(60);
  TEST_ASSERT_FALSE(dev.poll());          // dropped
  uint8_t q[8] = {7, 3, 0, 0x10, 0, 1};
  vr::modbus::detail::seal(q, 6);
  native::uart_feed(2, q, 8);
  TEST_ASSERT_TRUE(dev.poll());           // the next whole frame is served
  TEST_ASSERT_EQUAL(7, native::uart_take(2, out, sizeof out));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_crc_and_request_bytes);
  RUN_TEST(test_read_input_and_holding);
  RUN_TEST(test_writes);
  RUN_TEST(test_coils_and_discrete);
  RUN_TEST(test_exceptions);
  RUN_TEST(test_other_unit_and_bad_answer);
  RUN_TEST(test_broadcast_write);
  RUN_TEST(test_slave_unknown_function_and_half_frame);
  return UNITY_END();
}
