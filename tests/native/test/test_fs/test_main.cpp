// vr::fs on the native backend: FatFs on a simulated card in RAM.
#include <unity.h>
#include <verino.h>
#include <verino_fs.h>
#include <verino_native.h>
#include <cstring>

namespace native = vr::native;
using vr::Err;

vr::Spi spi{{1, 10, 11, 12}};
vr::fs::SdCard sd{spi, 13};

void setUp() {
  native::reset();
  native::log_quiet(true);
  native::sd_card(16384);   // 8 MiB, blank
}
void tearDown() {}

static void test_blank_card_needs_format() {
  TEST_ASSERT_EQUAL(int(Err::Invalid), int(sd.begin()));
  TEST_ASSERT_FALSE(sd.mounted());
  TEST_ASSERT_EQUAL(int(Err::Ok), int(sd.format()));
  TEST_ASSERT_TRUE(sd.mounted());
  TEST_ASSERT_GREATER_THAN_UINT32(7000, sd.free_kb());
}

static void test_no_card() {
  native::sd_card(0);
  TEST_ASSERT_EQUAL(int(Err::Timeout), int(sd.begin()));
}

static void test_write_append_read_lines() {
  TEST_ASSERT_EQUAL(int(Err::Ok), int(sd.format()));
  vr::fs::File f;
  TEST_ASSERT_EQUAL(int(Err::Ok), int(f.open(sd, "/LOG.CSV", vr::fs::Write)));
  f.print("t,v\r\n");
  TEST_ASSERT_EQUAL(int(Err::Ok), int(f.close()));
  for (int i = 0; i < 3; ++i) {
    TEST_ASSERT_EQUAL(int(Err::Ok), int(f.open(sd, "/LOG.CSV", vr::fs::Append)));
    f.print("%d,%d\n", i, i * 10);
    f.close();
  }
  TEST_ASSERT_EQUAL_INT32(5 + 4 + 5 + 5, sd.size("/LOG.CSV"));
  TEST_ASSERT_EQUAL(int(Err::Ok), int(f.open(sd, "/LOG.CSV", vr::fs::Read)));
  char line[16];
  TEST_ASSERT_TRUE(f.read_line(line, sizeof line));
  TEST_ASSERT_EQUAL_STRING("t,v", line);
  TEST_ASSERT_TRUE(f.read_line(line, sizeof line));
  TEST_ASSERT_TRUE(f.read_line(line, sizeof line));
  TEST_ASSERT_TRUE(f.read_line(line, sizeof line));
  TEST_ASSERT_EQUAL_STRING("2,20", line);
  TEST_ASSERT_FALSE(f.read_line(line, sizeof line));
}

static void test_survives_remount() {
  sd.format();
  vr::fs::File f;
  f.open(sd, "/CONFIG.TXT", vr::fs::Write);
  f.write("interval=5\n");
  f.close();
  native::reset();          // a restart: the card keeps its data (sd_card() was not called)
  TEST_ASSERT_EQUAL(int(Err::Ok), int(sd.begin()));
  TEST_ASSERT_TRUE(sd.exists("/CONFIG.TXT"));
  TEST_ASSERT_EQUAL(int(Err::Ok), int(f.open(sd, "/CONFIG.TXT", vr::fs::Read)));
  uint8_t buf[32] = {};
  TEST_ASSERT_EQUAL(11, f.read(buf, sizeof buf));
  TEST_ASSERT_EQUAL_MEMORY("interval=5\n", buf, 11);
}

static void test_dirs_rename_remove_and_errors() {
  sd.format();
  TEST_ASSERT_EQUAL(int(Err::Ok), int(sd.mkdir("/DATA")));
  vr::fs::File f;
  TEST_ASSERT_EQUAL(int(Err::Ok), int(f.open(sd, "/DATA/A.TXT", vr::fs::Write)));
  f.write("x");
  f.close();
  TEST_ASSERT_EQUAL(int(Err::Ok), int(sd.rename("/DATA/A.TXT", "/DATA/B.TXT")));
  TEST_ASSERT_FALSE(sd.exists("/DATA/A.TXT"));
  TEST_ASSERT_EQUAL_INT32(1, sd.size("/DATA/B.TXT"));
  TEST_ASSERT_EQUAL(int(Err::Invalid), int(sd.remove("/DATA")));   // not empty
  TEST_ASSERT_EQUAL(int(Err::Ok), int(sd.remove("/DATA/B.TXT")));
  TEST_ASSERT_EQUAL(int(Err::Ok), int(sd.remove("/DATA")));
  TEST_ASSERT_EQUAL(int(Err::Invalid), int(f.open(sd, "/MISSING.TXT", vr::fs::Read)));
  TEST_ASSERT_EQUAL(int(Err::Invalid), int(f.open(sd, "/A_LONG_NAME_FILE.TXT", vr::fs::Write)));   // 8.3 only
  TEST_ASSERT_EQUAL_INT32(-1, sd.size("/MISSING.TXT"));
}

static void test_seek_and_overwrite() {
  sd.format();
  vr::fs::File f;
  f.open(sd, "/N.BIN", vr::fs::Write);
  f.write("0123456789");
  f.close();
  TEST_ASSERT_EQUAL(int(Err::Ok), int(f.open(sd, "/N.BIN", vr::fs::ReadWrite)));
  f.seek(4);
  f.write("ab");
  TEST_ASSERT_EQUAL_UINT32(6, f.position());
  TEST_ASSERT_EQUAL_UINT32(10, f.size());
  f.seek(0);
  uint8_t buf[10];
  f.read(buf, 10);
  TEST_ASSERT_EQUAL_MEMORY("0123ab6789", buf, 10);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_blank_card_needs_format);
  RUN_TEST(test_no_card);
  RUN_TEST(test_write_append_read_lines);
  RUN_TEST(test_survives_remount);
  RUN_TEST(test_dirs_rename_remove_and_errors);
  RUN_TEST(test_seek_and_overwrite);
  return UNITY_END();
}
