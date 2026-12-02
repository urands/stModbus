/**
 * stModbus host-side regression test
 *
 * Drives the RTU state machine (mbus_poll) with reference CRC-16/MODBUS
 * frames and asserts the PDU the library sends back. Also cross-checks the
 * library CRC tables against the bitwise reference implementation.
 *
 * Build: see Makefile in this directory (make test).
 * Exit code: number of failed checks (0 = all green).
 */
#include <modbus.h>
#include <string.h>
#include <stdio.h>

#define BUF_SZ 64

static uint8_t recvbuf[BUF_SZ];
static uint8_t sendbuf[BUF_SZ];

static uint8_t last[128];
static int last_len;

static uint8_t g_coils;
static uint8_t g_discrete;
static uint16_t g_in[8];    /* 30001..30008 */
static uint16_t g_out[8];   /* 40001..40008 */

/* ---------- reference CRC-16/MODBUS (bitwise, independent of the lib) */
static uint16_t ref_crc(const uint8_t *d, size_t n) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < n; i++) {
    crc ^= d[i];
    for (int j = 0; j < 8; j++) crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1;
  }
  return crc;
}

/* ---------- device model ---------- */
static int fake_send(const mbus_t ctx, const uint8_t *d, const uint16_t s) {
  (void)ctx;
  last_len = s;
  memcpy(last, d, s);
  return s;
}

static uint16_t fake_read(const uint32_t la) {
  if (la >= 1 && la <= 8)
    return (g_coils >> (la - 1)) & 1u;
  if (la >= 10001 && la <= 10008)
    return (g_discrete >> (la - 10001)) & 1u;
  if (la >= 30001 && la <= 30008)
    return g_in[la - 30001];
  if (la >= 40001 && la <= 40008)
    return g_out[la - 40001];
  if (la == 40010)
    return (uint16_t)mbus_error(MBUS_RESPONSE_SERVICE_DEVICE_FAILURE);
  return 0;
}

static uint16_t fake_write(const uint32_t la, uint16_t value) {
  if (la >= 1 && la <= 8) {
    if (value & 0x8000u)
      g_coils |= (uint8_t)(1u << (la - 1));
    else
      g_coils &= (uint8_t)~(1u << (la - 1));
  }
  if (la >= 40001 && la <= 40008)
    g_out[la - 40001] = value;
  return value;
}

/* ---------- test plumbing ---------- */
static int fails;

static void check(int ok, const char *what) {
  if (ok) {
    printf("  ok   %s\n", what);
  } else {
    fails++;
    printf("  FAIL %s\n", what);
  }
}

static void frame_ok(const char *what) {
  /* last must be a valid Modbus frame: reference CRC over the whole thing is 0 */
  check(last_len >= 5 && ref_crc(last, (size_t)last_len) == 0, what);
}

static void pdu_ok(const char *what, const uint8_t *exp, int n) {
  int ok = last_len >= n && 0 == memcmp(last, exp, n) &&
           ref_crc(last, (size_t)last_len) == 0;
  if (!ok) {
    printf("        sent %d: ", last_len);
    for (int i = 0; i < last_len && i < 32; i++) printf("%02X ", last[i]);
    printf("\n");
  }
  check(ok, what);
}

static mbus_t mb;

static void feed(const uint8_t *f, int len) {
  last_len = 0;
  for (int i = 0; i < len; i++) mbus_poll(mb, f[i]);
}

/* append reference CRC (low byte first) and feed the frame */
static void feed_frame(const uint8_t *f, int len) {
  uint8_t fr[80];
  memcpy(fr, f, len);
  uint16_t crc = ref_crc(f, len);
  fr[len] = crc & 0xFF;
  fr[len + 1] = crc >> 8;
  feed(fr, len + 2);
}

static void no_response(const char *what) {
  check(last_len == 0, what);
}

int main(void) {
  for (int i = 0; i < 8; i++) {
    g_in[i] = 0x3000 + i;
    g_out[i] = 0x4000 + i;
  }
  g_discrete = 0x55;

  Modbus_Conf_t conf;
  memset(&conf, 0, sizeof(conf));
  conf.devaddr = 1;
  /* coils: discrete inputs are counted by logical address (1..N) */
  conf.coils = 9;
  conf.discrete = 9;
  conf.send = fake_send;
  conf.read = fake_read;
  conf.write = fake_write;
  conf.sendbuf = sendbuf;
  conf.sendbuf_sz = BUF_SZ;
  conf.recvbuf = recvbuf;
  conf.recvbuf_sz = BUF_SZ;
  mb = mbus_open(&conf);
  check(mb == 0, "mbus_open returns context 0");
  check(mbus_context(0) != 0, "mbus_context returns open context");

  printf("CRC tables vs reference:\n");
  {
    uint8_t sample[6] = {0x01, 0x03, 0x00, 0x00, 0x00, 0x02};
    check(usModbusCRC16(sample, 6) == ref_crc(sample, 6),
          "usModbusCRC16 matches reference");
  }

  printf("read:\n");
  {
    uint8_t exp[13] = {0x01, 0x03, 0x08,
                       0x40, 0x00, 0x40, 0x01, 0x40, 0x02, 0x40, 0x03};
    feed_frame((uint8_t[]){0x01, 0x03, 0x00, 0x00, 0x00, 0x04}, 6);
    pdu_ok("READ_REGS(3) 40001..40004 -> byte count 8, big-endian values", exp, 10);
    frame_ok("READ_REGS(3) crc valid");
  }
  {
    uint8_t exp[9] = {0x01, 0x04, 0x04, 0x30, 0x00, 0x30, 0x01};
    feed_frame((uint8_t[]){0x01, 0x04, 0x00, 0x00, 0x00, 0x02}, 6);
    pdu_ok("READ_INPUT_REGS(4) 30001..30002", exp, 7);
  }

  printf("write registers:\n");
  {
    feed_frame((uint8_t[]){0x01, 0x06, 0x00, 0x00, 0x12, 0x34}, 6);
    pdu_ok("WRITE_REG(6) echo 01 06 0000 1234",
           (uint8_t[]){0x01, 0x06, 0x00, 0x00, 0x12, 0x34}, 6);
    check(g_out[0] == 0x1234, "WRITE_REG(6) register updated (0x1234)");
  }
  {
    feed_frame((uint8_t[]){0x01, 0x10, 0x00, 0x00, 0x00, 0x03, 0x06,
                           0x01, 0x02, 0x03, 0x04, 0x05, 0x06}, 13);
    pdu_ok("WRITE_REGS(16) echo 01 10 0000 0003",
           (uint8_t[]){0x01, 0x10, 0x00, 0x00, 0x00, 0x03}, 6);
    check(g_out[0] == 0x0102 && g_out[1] == 0x0304 && g_out[2] == 0x0506,
          "WRITE_REGS(16) values keep big-endian byte order");
  }

  printf("coils:\n");
  {
    feed_frame((uint8_t[]){0x01, 0x05, 0x00, 0x00, 0xFF, 0x00}, 6);
    pdu_ok("WRITE_COIL(5) echo 01 05 0000 FF00",
           (uint8_t[]){0x01, 0x05, 0x00, 0x00, 0xFF, 0x00}, 6);
    check(g_coils & 0x01, "WRITE_COIL(5) coil 1 on");
  }
  {
    /* bit field 0x81: coil 1 and coil 8 on (MSB first) */
    g_coils = 0;
    feed_frame((uint8_t[]){0x01, 0x0F, 0x00, 0x00, 0x00, 0x08, 0x01, 0x81}, 8);
    pdu_ok("WRITE_COILS(15) echo 01 0F 0000 0008",
           (uint8_t[]){0x01, 0x0F, 0x00, 0x00, 0x00, 0x08}, 6);
    check(g_coils == 0x81, "WRITE_COILS(15) bit field decoded MSB-first");
  }
  {
    /* declared byte count does not match num -> frame must be rejected */
    g_coils = 0;
    feed_frame((uint8_t[]){0x01, 0x0F, 0x00, 0x00, 0x00, 0x08, 0x02, 0x81, 0x00}, 9);
    no_response("WRITE_COILS(15) wrong data byte count rejected");
  }
  {
    /* g_coils here is 0 (the previous scenario zeroed it) */
    feed_frame((uint8_t[]){0x01, 0x01, 0x00, 0x00, 0x00, 0x08}, 6);
    pdu_ok("READ_COILS(1) all-off -> byte 0x00",
           (uint8_t[]){0x01, 0x01, 0x01, 0x00}, 4);
    /* set coils 1 and 8 again, then re-read */
    g_coils = 0x81;
    feed_frame((uint8_t[]){0x01, 0x01, 0x00, 0x00, 0x00, 0x08}, 6);
    pdu_ok("READ_COILS(1) coils 1+8 -> 0x81 MSB-first",
           (uint8_t[]){0x01, 0x01, 0x01, 0x81}, 4);
  }
  {
    /* g_discrete = 0x55: contact N maps to bit (7-N) of the field byte
     * (MSB-first) -> 0xAA */
    feed_frame((uint8_t[]){0x01, 0x02, 0x00, 0x00, 0x00, 0x08}, 6);
    pdu_ok("READ_DISCRETE(2) 8 contacts -> 1 byte, MSB-first",
           (uint8_t[]){0x01, 0x02, 0x01, 0xAA}, 4);
  }

  printf("addressing and errors:\n");
  {
    feed_frame((uint8_t[]){0x00, 0x03, 0x00, 0x00, 0x00, 0x04}, 6);
    no_response("broadcast (addr 0) -> no response");
  }
  {
    feed_frame((uint8_t[]){0x02, 0x03, 0x00, 0x00, 0x00, 0x04}, 6);
    no_response("foreign slave address -> no response");
  }
  {
    uint8_t fr[8];
    memcpy(fr, (const uint8_t[]){0x01, 0x03, 0x00, 0x00, 0x00, 0x04}, 6);
    uint16_t crc = ref_crc(fr, 6);
    fr[6] = crc & 0xFF;
    fr[7] = (crc >> 8) ^ 0x55; /* corrupt CRC */
    feed(fr, 8);
    no_response("bad CRC -> no response");
  }
  printf("broadcast and frame limits:\n");
  {
    g_out[0] = 0;
    feed_frame((uint8_t[]){0x00, 0x06, 0x00, 0x00, 0x12, 0x34}, 6);
    no_response("broadcast WRITE_REG(6) addr 0 -> executed, no response");
    check(g_out[0] == 0x1234, "broadcast WRITE_REG(6) register updated");
  }
  {
    g_coils = 0;
    feed_frame((uint8_t[]){0x00, 0x0F, 0x00, 0x00, 0x00, 0x08, 0x01, 0x81}, 8);
    no_response("broadcast WRITE_COILS(15) addr 0 -> executed, no response");
    check(g_coils == 0x81, "broadcast WRITE_COILS(15) coils updated");
  }
  {
    g_out[0] = 0;
    /* num = 33, declared data field 66 bytes > recvbuf_sz (64):
     * the count is self-consistent, only the buffer bound must stop it */
    uint8_t pdu[7 + 66];
    memset(pdu, 0, sizeof(pdu));
    pdu[0] = 0x01; pdu[1] = 0x10;
    pdu[2] = 0x00; pdu[3] = 0x00; /* address 40001 */
    pdu[4] = 0x00; pdu[5] = 33;   /* quantity */
    pdu[6] = 66;                  /* byte count */
    feed_frame(pdu, (int)sizeof(pdu));
    no_response("WRITE_REGS data field > recvbuf_sz rejected, no OOB write");
    check(g_out[0] == 0, "rejected frame did not touch the register");
  }
  {
    feed_frame((uint8_t[]){0x01, 0x03, 0xFF, 0x00, 0x00, 0x04}, 6);
    pdu_ok("OOB holding address -> exception 02",
           (uint8_t[]){0x01, 0x83, 0x02}, 3);
  }
  {
    feed_frame((uint8_t[]){0x01, 0x03, 0x00, 0x00, 0x00, 200}, 6);
    pdu_ok("READ num=200 (>125) -> exception 03",
           (uint8_t[]){0x01, 0x83, 0x03}, 3);
  }
  {
    /* num=60 would need 125 response bytes, sendbuf is 64 -> no overflow */
    feed_frame((uint8_t[]){0x01, 0x03, 0x00, 0x00, 0x00, 60}, 6);
    pdu_ok("response bigger than sendbuf -> exception 03, no crash",
           (uint8_t[]){0x01, 0x83, 0x03}, 3);
  }
  {
    feed_frame((uint8_t[]){0x01, 0x03, 0x00, 0x09, 0x00, 0x01}, 6); /* 40010 */
    pdu_ok("user mbus_error() in read callback -> exception 04",
           (uint8_t[]){0x01, 0x83, 0x04}, 3);
  }

  printf("context management:\n");
  {
    mbus_close(0);
    check(mbus_context(0) == 0, "mbus_close releases the context");
  }

  printf("%s: %d failure(s)\n", fails ? "TEST SUITE FAILED" : "ALL TESTS PASSED",
         fails);
  return fails ? 1 : 0;
}
