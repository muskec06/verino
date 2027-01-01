// Test hooks of the native (host) backend. Include only in tests; Apache-2.0.
// The native backend runs Core and drivers on the PC: a simulated clock, simulated pins, a
// bus that replays a recorded transaction script instead of talking to hardware, and
// serial ports fed from the test.
#pragma once
#include "verino.h"

namespace verino::native {

// Back to the power-on state: clock 0, pins unconfigured, no script, ports and log empty.
void reset();

// Simulated clock. delay_ms/delay_us (and waiting Uart reads) advance it; nothing else does.
void set_micros(uint32_t us);
void advance_ms(uint32_t ms);
void advance_us(uint32_t us);   // vr::Timer callbacks run at their own times while the clock moves

// Simulated pins.
bool pin_configured(PinId id);
PinMode pin_mode(PinId id);
bool pin_level(PinId id);              // output latch or driven input level
void drive(PinId id, bool level);      // set an input level; fires on_falling/on_rising
                                       // (held back while a vr::NoIrq lives, like a masked IRQ)

// Simulated ADC: every pin has an input, 12 bit, full scale 3300 mV (VDDA). read_raw() returns
// round(mv * 4095 / 3300), read_mv() the voltage set here, cut at 3300 mV.
void analog_set_mv(PinId id, uint16_t mv);
void analog_unavailable(PinId id, bool busy);
// AnalogStream samples: the voltage at each sample's own time (us on the simulated clock); nullptr goes
// back to analog_set_mv.
void analog_set_wave(PinId id, uint16_t (*mv_at)(uint64_t us));   // reads fail, like ESP32 ADC2 while Wi-Fi uses it

// Simulated network (vr::net, verino_net.h): the link is up by default; taking it down drops the address
// (on_change(false)), raising it gives it back. Like an access point that goes away and comes back.
void net_link(bool up);
// Simulated SNTP server for vr::net::sync_time(): the Unix time it answers at the moment of this call; it runs
// on with the simulated clock. 0 (default): no server answers (sync_time() returns Timeout).
void net_sntp_time(int64_t unix_s);

// Simulated PWM: 8 timers with 4 channels each; channels on one timer share the frequency.
uint16_t pwm_duty_permille(PinId id);   // last duty set on the pin (0 before begin())
uint32_t pwm_hz(PinId id);              // 0 when no Pwm runs on the pin

// Simulated DAC: 8-bit channels on pins 25 and 26 (like the ESP32), output 0 .. 3300 mV.
int dac_raw(PinId id);                  // last value written, -1 before AnalogOut::begin()
uint16_t dac_mv(PinId id);              // that value as millivolts (raw * 3300 / 255)

// Counter and Encoder count the edges made with drive(), also while a vr::NoIrq is held (hardware).
void pulses(PinId id, uint32_t n);                 // n full pulses (up, down) on an input
void quadrature(PinId a, PinId b, int32_t counts); // A/B signal for that many counts (negative: backwards)

// Bus replay script. One transaction per line, hex bytes, '#' starts a comment.
//   I2C, address first:
//     W 76 F4 27            write F4 27 to 0x76
//     R 76 D0 > 60          write D0, then read one byte: 60
//     R 76 F7 > ?8          write F7, read 8 bytes, any content accepted (returns zeros)
//     W 3C 00 AE = nack     the device answers with NACK (also: = timeout, = busy)
//   SPI, chip-select pin first:
//     S 05 9F > EF 40 18    CS pin 5: send 9F, then read EF 40 18
//     S 05 02 00 10 AA      CS pin 5: send only
//     X 05 01 02 > 0A 0B    CS pin 5: full duplex, send 01 02 while receiving 0A 0B
// Transactions must come in script order. A mismatch or an extra transaction fails the call
// with Err::Invalid and is reported by script_error(). Without a loaded script every I2C
// address NACKs, like an empty bus, and SPI reads return zeros.
bool script_load(const char* script);  // false and script_error() on a parse error
// A register-file I2C device at addr, answering before the script: the first byte written sets the
// register pointer, further bytes are written from there, reads return successive registers (the
// pointer wraps at 256). Most sensors work so. Returns its 256 registers to fill or check.
uint8_t* i2c_device(uint8_t addr);
bool script_done();                    // every line used and no mismatch
const char* script_error();            // "" when fine
const char* trace();                   // every bus transaction seen, in the script format

// Serial ports: bytes the test sends to the device, and what the device wrote.
void uart_feed(uint8_t port, const char* text);
void uart_feed(uint8_t port, const uint8_t* data, size_t n);
const char* uart_output(uint8_t port);
size_t uart_take(uint8_t port, uint8_t* buf, size_t n);   // binary-safe: moves up to n written bytes out
// Called on every Uart::write to the port (after the bytes are recorded): a simulated device on the line can
// answer at once with uart_feed, so a program waiting for the answer gets it (reset() removes the hook).
using UartWriteHook = void (*)(void* ctx, const uint8_t* data, size_t n);
void uart_on_write(uint8_t port, UartWriteHook fn, void* ctx = nullptr);
uint32_t uart_baud(uint8_t port);      // 0 until Uart::begin()

// Log capture: every vr::log line, newline separated, also printed to stdout.
const char* log_text();
void log_quiet(bool quiet);            // stop echoing to stdout

// vr::log::fatal calls this handler; it must not return (tests use longjmp). Default: exit(1).
using FatalHandler = void (*)(const char* message);
void set_fatal_handler(FatalHandler handler);

// vr::sleep (verino_sleep.h): deep() records here and returns; the wake reason a test wants the next start
// to see (0 PowerOn, 1 Timer, 2 Pin, 3 Other; reset() sets PowerOn).
unsigned deep_sleep_count();
uint32_t deep_sleep_ms();              // of the last deep() call
PinId deep_sleep_pin();                // kNoPin when none
void set_wake_reason(uint8_t wake);

// vr::watchdog (verino_watchdog.h): begin() and feed() are recorded against the simulated clock.
uint32_t watchdog_timeout_ms();        // 0: not started (reset() stops it)
bool watchdog_expired();               // the last feed (or begin) is at least the timeout ago
void set_reset_reason(uint8_t reason); // what vr::reset_reason() returns, as vr::Reset (reset(): PowerOn)
unsigned restart_count();              // vr::restart() calls

// vr::power (verino_power.h)
void set_supply_mv(uint32_t mv);       // the board's supply, 3300 after reset(); a fall below the level of power::warn() calls its function

}  // namespace verino::native
