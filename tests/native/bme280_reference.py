"""Independent BME280 model for the native driver test (Bosch datasheet, double-precision
compensation, section 8.1). Prints the I2C replay script and the expected values that
test/test_bme280/test_main.cpp uses. Run: python tests/native/bme280_reference.py"""
import struct

# Calibration: temperature and pressure from the datasheet example (section 8.2),
# humidity from a typical part.
T = (27504, 26435, -1000)
P = (36477, -10685, 3024, 2855, 140, -7, 15500, -14600, 6000)
H1, H2, H3, H4, H5, H6 = 75, 362, 0, 313, 50, 30
ADC_T, ADC_P, ADC_H = 519888, 415148, 30000


def calib_88():
    b = struct.pack("<HhhHhhhhhhhh", T[0], T[1], T[2], *P)
    return b + bytes([0x00, H1])  # 0xA0 reserved, 0xA1 = dig_H1


def calib_e1():
    return struct.pack("<hB", H2, H3) + bytes([
        (H4 >> 4) & 0xFF, (H4 & 0x0F) | ((H5 & 0x0F) << 4), (H5 >> 4) & 0xFF, H6 & 0xFF])


def data_f7():
    return bytes([ADC_P >> 12, (ADC_P >> 4) & 0xFF, (ADC_P & 0x0F) << 4,
                  ADC_T >> 12, (ADC_T >> 4) & 0xFF, (ADC_T & 0x0F) << 4,
                  ADC_H >> 8, ADC_H & 0xFF])


def compensate():
    v1 = (ADC_T / 16384.0 - T[0] / 1024.0) * T[1]
    v2 = (ADC_T / 131072.0 - T[0] / 8192.0) ** 2 * T[2]
    fine = v1 + v2
    t = fine / 5120.0
    v1 = fine / 2.0 - 64000.0
    v2 = v1 * v1 * P[5] / 32768.0 + v1 * P[4] * 2.0
    v2 = v2 / 4.0 + P[3] * 65536.0
    v1 = (P[2] * v1 * v1 / 524288.0 + P[1] * v1) / 524288.0
    v1 = (1.0 + v1 / 32768.0) * P[0]
    p = 1048576.0 - ADC_P
    p = (p - v2 / 4096.0) * 6250.0 / v1
    p += (P[8] * p * p / 2147483648.0 + p * P[7] / 32768.0 + P[6]) / 16.0
    h = fine - 76800.0
    h = (ADC_H - (H4 * 64.0 + H5 / 16384.0 * h)) * (
        H2 / 65536.0 * (1.0 + H6 / 67108864.0 * h * (1.0 + H3 / 67108864.0 * h)))
    h = min(100.0, max(0.0, h * (1.0 - H1 * h / 524288.0)))
    return t, p, h


def hexs(b):
    return " ".join(f"{x:02X}" for x in b)


if __name__ == "__main__":
    print(f"R 76 D0 > 60\nR 76 88 > {hexs(calib_88())}\nR 76 E1 > {hexs(calib_e1())}")
    print(f"R 76 F7 > {hexs(data_f7())}")
    print("expected T=%.4f C  P=%.3f Pa  H=%.4f %%" % compensate())
