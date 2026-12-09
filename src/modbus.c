/**
 * stModbus Libary: A tiny Modbus implementation for Modbus ASCII/RTU
 * Copyright (c) 2017+ [Iurii Bell] ds@inbox.ru (http://www.bel-tech.ru/)
 * All rights reserved.
 *
 * [MIT License](http://www.opensource.org/licenses/mit-license.php)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 * @copyright   Copyright (C) 2017+
 * @author      Iurii Bell (ds@inbox.ru)
 * @license     MIT
 * @package     stModbus
 */

#ifdef __cplusplus
extern "C" {
#endif

#include "modbus.h"

#include <stdio.h>
#include <string.h>

// Global variable for modbus context
_stmodbus_context_t g_mbusContext[STMODBUS_COUNT_CONTEXT];

/* Context being served right now; user callbacks report exceptions to it
 * through mbus_error() */
static _stmodbus_context_t *g_active_ctx = 0;

/* Public entry points must not index g_mbusContext[] out of bounds or touch
 * a closed context: an invalid index is rejected, not dereferenced. */
static int mbus_ctx_valid(mbus_t mb_context) {
  return (mb_context >= 0) && (mb_context < STMODBUS_COUNT_CONTEXT) &&
         g_mbusContext[mb_context].open;
}

/*
 * function mbus_open()
 * open new modbus context for new port
 * return: MODBUS_ERROR - if can't open context
 */
mbus_t mbus_open(Modbus_Conf_t *pconf) {
  mbus_t context;
  /* Buffers are used by the protocol path: validate them up front.
   * sendbuf: 4-byte exception + 2 CRC; recvbuf: value of a single write. */
  if ((pconf == 0) || (pconf->sendbuf == 0) || (pconf->recvbuf == 0) ||
      (pconf->sendbuf_sz < 6) || (pconf->recvbuf_sz < 2))
    return (mbus_t)MBUS_ERROR;
  for (context = 0; context < STMODBUS_COUNT_CONTEXT; context++) {
    if (g_mbusContext[context].open == 0) {
      break;
    }
  }
  if (context == STMODBUS_COUNT_CONTEXT)
    return (mbus_t)MBUS_ERROR;
  // Clear context
  memset(&g_mbusContext[context], 0, sizeof(_stmodbus_context_t));
  // Copy config to context
  memcpy((void *)&g_mbusContext[context].conf, (void *)pconf,
         sizeof(Modbus_Conf_t));

  g_mbusContext[context].open = 1;
  return context;
}

mbus_status_t mbus_flush(const mbus_t context) {
  if (!mbus_ctx_valid(context))
    return MBUS_ERROR;
  _stmodbus_context_t *ctx = &g_mbusContext[context];
  ctx->crc16 = 0xFFFF;
  ctx->state = MBUS_STATE_IDLE;
  memset(&ctx->header, 0, sizeof(ctx->header));
  return MBUS_OK;
}

mbus_status_t mbus_response(mbus_t mb_context, Modbus_ResponseType response) {
  if (response != MBUS_RESPONSE_OK) {
    return mbus_send_error(mb_context, response);
  }
  return MBUS_OK;
}

uint16_t mbus_error(Modbus_ResponseType error) {
  if (g_active_ctx != 0)
    g_active_ctx->user_error = (uint8_t)error;
  return 0;
}

/*
 * function mbus_close()
 * close modbus context
 * return: none
 */
void mbus_close(mbus_t mb_context) {
  if ((mb_context < 0) || (mb_context >= STMODBUS_COUNT_CONTEXT))
    return;
  g_mbusContext[mb_context].open = 0;
}

mbus_status_t mbus_poll_response(mbus_t mb_context) {
  stmbCallBackFunc func = 0;
  if (!mbus_ctx_valid(mb_context))
    return MBUS_ERROR;
  _stmodbus_context_t *ctx = &g_mbusContext[mb_context];
  int read = 1;

  /* Request limits according to the Modbus specification */
  switch (ctx->header.func) {
  case MBUS_FUNC_READ_COILS:
    if ((ctx->header.num == 0) || (ctx->header.num > 2000)) {
      return mbus_response(mb_context, MBUS_RESPONSE_ILLEGAL_DATA_VALUE);
    }
    if (ctx->header.addr + ctx->header.num > ctx->conf.coils) {
      return mbus_response(mb_context, MBUS_RESPONSE_ILLEGAL_DATA_ADDRESS);
    }
    break;
  case MBUS_FUNC_READ_DISCRETE:
    if ((ctx->header.num == 0) || (ctx->header.num > 2000)) {
      return mbus_response(mb_context, MBUS_RESPONSE_ILLEGAL_DATA_VALUE);
    }
    if (ctx->header.addr + ctx->header.num > ctx->conf.discrete) {
      return mbus_response(mb_context, MBUS_RESPONSE_ILLEGAL_DATA_ADDRESS);
    }
    break;
  case MBUS_FUNC_WRITE_COILS:
    if ((ctx->header.num == 0) || (ctx->header.num > 1968)) {
      return mbus_response(mb_context, MBUS_RESPONSE_ILLEGAL_DATA_VALUE);
    }
    if (ctx->header.addr + ctx->header.num > ctx->conf.coils) {
      return mbus_response(mb_context, MBUS_RESPONSE_ILLEGAL_DATA_ADDRESS);
    }
    break;
  case MBUS_FUNC_READ_REGS:
  case MBUS_FUNC_READ_INPUT_REGS:
    if ((ctx->header.num == 0) || (ctx->header.num > 125)) {
      return mbus_response(mb_context, MBUS_RESPONSE_ILLEGAL_DATA_VALUE);
    }
    break;
  case MBUS_FUNC_WRITE_REGS:
    if ((ctx->header.num == 0) || (ctx->header.num > 123)) {
      return mbus_response(mb_context, MBUS_RESPONSE_ILLEGAL_DATA_VALUE);
    }
    break;
  case MBUS_FUNC_WRITE_COIL: {
    /* FC5: the value field must be 0x0000 (OFF) or 0xFF00 (ON) */
    uint16_t v = ((uint16_t)ctx->conf.recvbuf[1] << 8) | ctx->conf.recvbuf[0];
    if ((v != 0x0000) && (v != 0xFF00)) {
      return mbus_response(mb_context, MBUS_RESPONSE_ILLEGAL_DATA_VALUE);
    }
    if (ctx->header.addr + 1 > ctx->conf.coils) {
      return mbus_response(mb_context, MBUS_RESPONSE_ILLEGAL_DATA_ADDRESS);
    }
    break;
  }
  default:
    break;
  }

#if STMODBUS_COUNT_FUNC > 0
  for (int i = 0; i < STMODBUS_COUNT_FUNC; i++) {
    if ((ctx->func[i].code == ctx->header.func)) {
      func = ctx->func[i].func;
      break;
    }
  }
#endif
  if (func != 0) {
    /* a custom handler reports errors through mbus_error(): it needs the
     * active context, like the built-in read path */
    ctx->user_error = MBUS_RESPONSE_OK;
    g_active_ctx = ctx;
    mbus_status_t st = func(mb_context);
    g_active_ctx = 0;
    if (ctx->user_error != MBUS_RESPONSE_OK)
      return mbus_send_error(mb_context, (Modbus_ResponseType)ctx->user_error);
    return st;
  }

  int la = mbus_proto_address((Modbus_ConnectFuncType)ctx->header.func, &read);
  if (la > 0) {
    la += ctx->header.addr;
  }
  /* The requested range must stay inside the address space (..49999) */
  if ((la > 0) && (la + ctx->header.num > 50000)) {
    return mbus_response(mb_context, MBUS_RESPONSE_ILLEGAL_DATA_ADDRESS);
  }

  if (read && ctx->conf.read) {
    int byte_count;
    int bit_area = (ctx->header.func == MBUS_FUNC_READ_COILS) ||
                   (ctx->header.func == MBUS_FUNC_READ_DISCRETE);
    byte_count = bit_area ? ((ctx->header.num + 7) >> 3)
                          : (int)ctx->header.num * 2;
    /* The whole response must fit into the send buffer */
    if (5u + (unsigned)byte_count > ctx->conf.sendbuf_sz) {
      return mbus_response(mb_context, MBUS_RESPONSE_ILLEGAL_DATA_VALUE);
    }
    ctx->conf.sendbuf[0] = ctx->header.devaddr;
    ctx->conf.sendbuf[1] = ctx->header.func;
    ctx->conf.sendbuf[2] = (uint8_t)byte_count;
    for (int i = 0; i < byte_count; i++) {
      ctx->conf.sendbuf[3 + i] = 0;
    }
    ctx->user_error = MBUS_RESPONSE_OK;
    g_active_ctx = ctx;
    for (int i = 0; i < ctx->header.num; i++) {
      uint16_t d = ctx->conf.read(la + i);
      if (bit_area) {
        /* one bit per contact, MSB-first within the byte */
        if (d & 1u)
          ctx->conf.sendbuf[3 + (i >> 3)] |= (uint8_t)(0x80u >> (i & 7));
      } else {
        ctx->conf.sendbuf[3 + (i << 1)] = (uint8_t)(d >> 8);
        ctx->conf.sendbuf[3 + (i << 1) + 1] = (uint8_t)(d & 0xFF);
      }
    }
    g_active_ctx = 0;
    if (ctx->user_error == MBUS_RESPONSE_OK) {
      return mbus_send_data(mb_context, 3 + byte_count);
    } else {
      return mbus_response(mb_context, (Modbus_ResponseType)ctx->user_error);
    }
  } else if (ctx->conf.write) {
    switch (ctx->header.func) {
    case MBUS_FUNC_WRITE_REG:
    case MBUS_FUNC_WRITE_COIL:
      /* echo the same packet that we received:
       * 6 bytes of data + 2 CRC bytes = 8 bytes.
       * recvbuf holds the value as [0] = low byte, [1] = high byte. */
      ctx->conf.write(la, ((uint16_t)ctx->conf.recvbuf[1] << 8) |
                          ctx->conf.recvbuf[0]);
      ctx->conf.sendbuf[0] = ctx->header.devaddr;
      ctx->conf.sendbuf[1] = ctx->header.func;
      ctx->conf.sendbuf[2] = ctx->header.addr >> 8;
      ctx->conf.sendbuf[3] = ctx->header.addr & 0xFF;
      ctx->conf.sendbuf[4] = ctx->conf.recvbuf[1];
      ctx->conf.sendbuf[5] = ctx->conf.recvbuf[0];
      return mbus_send_data(mb_context, 6);

    case MBUS_FUNC_WRITE_REGS:
      /* Frame data is big-endian; assemble each register byte-by-byte.
       * No (uint16_t *) cast: safe on Cortex-M0/M0+ and any endianness. */
      for (int i = 0; i < ctx->header.num; i++) {
        ctx->conf.write(la + i,
                        ((uint16_t)ctx->conf.recvbuf[i * 2] << 8) |
                        ctx->conf.recvbuf[i * 2 + 1]);
      }
      ctx->conf.sendbuf[0] = ctx->header.devaddr;
      ctx->conf.sendbuf[1] = ctx->header.func;
      ctx->conf.sendbuf[2] = ctx->header.addr >> 8;
      ctx->conf.sendbuf[3] = ctx->header.addr & 0xFF;
      ctx->conf.sendbuf[4] = ctx->header.num >> 8;
      ctx->conf.sendbuf[5] = ctx->header.num & 0xFF;
      return mbus_send_data(mb_context, 6);

    case MBUS_FUNC_WRITE_COILS:
      /* bit field: bit i (MSB-first) is the state of coil la + i */
      for (int i = 0; i < ctx->header.num; i++) {
        uint8_t bit = (ctx->conf.recvbuf[i >> 3] >> (7 - (i & 7))) & 1u;
        ctx->conf.write(la + i, bit ? 0xFF00 : 0x0000);
      }
      ctx->conf.sendbuf[0] = ctx->header.devaddr;
      ctx->conf.sendbuf[1] = ctx->header.func;
      ctx->conf.sendbuf[2] = ctx->header.addr >> 8;
      ctx->conf.sendbuf[3] = ctx->header.addr & 0xFF;
      ctx->conf.sendbuf[4] = ctx->header.num >> 8;
      ctx->conf.sendbuf[5] = ctx->header.num & 0xFF;
      return mbus_send_data(mb_context, 6);
    }
  }
  return mbus_response(mb_context, MBUS_RESPONSE_ILLEGAL_FUNCTION);
}
/*
 * function mbus_close()
 * close modbus context
 * return: none
 */
mbus_status_t mbus_poll(mbus_t mb_context, uint8_t byte) {
  // State machine
  if (!mbus_ctx_valid(mb_context))
    return MBUS_ERROR;
  _stmodbus_context_t *ctx = &g_mbusContext[mb_context];

  stmbEnterCriticalSection();
  if (mbus_tickcount() - ctx->timer > STMODBUS_CHAR_TIMEOUT) {
    mbus_flush(mb_context);
  }
  ctx->timer = mbus_tickcount();

  switch (ctx->state) {
  case MBUS_STATE_IDLE:
    mbus_flush(mb_context);
    ctx->state = MBUS_STATE_FUNCTION;
    ctx->header.devaddr = byte;
    break;
  case MBUS_STATE_FUNCTION:
    ctx->header.func = byte;
    switch (byte) {
    case MBUS_FUNC_WRITE_REG:
      ctx->header.rnum = 1;
      ctx->header.num = 1;
      ctx->state = MBUS_STATE_REGADDR_HI;
      break;
    case MBUS_FUNC_WRITE_COIL:
      ctx->header.rnum = 1;
      ctx->header.num = 1;
      ctx->state = MBUS_STATE_REGADDR_HI;
      break;
    case MBUS_FUNC_WRITE_REGS:
      /* data = num * 2 bytes, num comes from the frame */
      ctx->header.rnum = 1;
      ctx->header.num = 0;
      ctx->state = MBUS_STATE_REGADDR_HI;
      break;
    case MBUS_FUNC_WRITE_COILS:
      /* data = bit field, its size comes from the frame */
      ctx->header.rnum = 1;
      ctx->header.num = 0;
      ctx->state = MBUS_STATE_REGADDR_HI;
      break;
    case MBUS_FUNC_READ_INPUT_REGS:
    case MBUS_FUNC_READ_COILS:
    case MBUS_FUNC_READ_DISCRETE:
    case MBUS_FUNC_READ_REGS:
      ctx->state = MBUS_STATE_REGADDR_HI;
      ctx->header.rnum = 0;
      ctx->header.num = 0;
      break;
    default:
      // ctx->state = MBUS_STATE_IDLE;
      mbus_flush(mb_context);
      break;
    }
    break;
  case MBUS_STATE_REGADDR_HI:
    ctx->state = MBUS_STATE_REGADDR_LO;
    ctx->header.addr = byte << 8;
    break;
  case MBUS_STATE_REGADDR_LO:
    ctx->header.addr |= byte;
    if (ctx->header.num == 1 && ctx->header.rnum == 1) {
      ctx->state = MBUS_STATE_DATA_HI;
    } else {
      ctx->state = MBUS_STATE_REGNUM_HI;
    }
    break;
  case MBUS_STATE_DATA_HI:
    ctx->state = MBUS_STATE_DATA_LO;
    ctx->conf.recvbuf[2 * (ctx->header.num - ctx->header.rnum) + 1] = byte;
    break;
  case MBUS_STATE_DATA_LO:
    ctx->conf.recvbuf[2 * (ctx->header.num - ctx->header.rnum)] = byte;
    ctx->header.rnum--;
    if (ctx->header.rnum == 0) {
      ctx->state = MBUS_STATE_CRC_LO;
    } else {
      ctx->state = MBUS_STATE_DATA_HI;
    }
    break;
  case MBUS_STATE_DATA_SIZE:
    /* For WRITE_REGS/WRITE_COILS the declared size is cross-checked against
     * the requested count; a mismatch drops the frame (crc will not match
     * after the wrong number of bytes either way). */
    if ((ctx->header.func == MBUS_FUNC_WRITE_REGS) &&
        (ctx->header.num > 0) && (byte != (uint8_t)(ctx->header.num * 2))) {
      mbus_flush(mb_context);
      stmbLeaveCriticalSection();
      return MBUS_ERROR;
    }
    if ((ctx->header.func == MBUS_FUNC_WRITE_COILS) &&
        (ctx->header.num > 0) &&
        (byte != ((ctx->header.num + 7) >> 3))) {
      mbus_flush(mb_context);
      stmbLeaveCriticalSection();
      return MBUS_ERROR;
    }
    /* The data field must fit into the receive buffer */
    if (byte > ctx->conf.recvbuf_sz) {
      mbus_flush(mb_context);
      stmbLeaveCriticalSection();
      return MBUS_ERROR;
    }
    ctx->state = MBUS_STATE_DATA;
    ctx->header.size = byte;
    ctx->header.rsize = byte;
    break;
  case MBUS_STATE_DATA:
    if (ctx->header.size > 0) {
      ctx->conf.recvbuf[ctx->header.size - ctx->header.rsize] = byte;
      ctx->header.rsize--;
      if (ctx->header.rsize == 0) {
        ctx->state = MBUS_STATE_CRC_LO;
      }
    }
    break;
  case MBUS_STATE_REGNUM_HI:
    ctx->state = MBUS_STATE_REGNUM_LO;
    ctx->header.num = byte << 8;
    break;
  case MBUS_STATE_REGNUM_LO:
    ctx->header.num |= byte;
    if (ctx->header.rnum == 0) {
      ctx->state = MBUS_STATE_CRC_LO;
    } else if (ctx->header.func == MBUS_FUNC_WRITE_COILS) {
      /* data follows: byte count, then the bit field */
      ctx->state = MBUS_STATE_DATA_SIZE;
    } else {
      ctx->header.rnum = ctx->header.num;
      ctx->state = MBUS_STATE_DATA_HI;
      if (ctx->header.func == MBUS_FUNC_WRITE_REGS) {
        ctx->state = MBUS_STATE_DATA_SIZE;
      }
    }

    break;
  case MBUS_STATE_CRC_LO:
    ctx->state = MBUS_STATE_CRC_HI;
    break;
  case MBUS_STATE_CRC_HI:
    ctx->state = MBUS_STATE_FINISH;
    break;
  // We can't processing any more before callback not returned
  case MBUS_STATE_RESPONSE:
    stmbLeaveCriticalSection();
    return MBUS_ERROR;
  default:
    mbus_flush(mb_context);
    break;
  }

  ctx->crc16 = mbus_crc16(ctx->crc16, byte);

  /* Decide under the critical section whether this frame is ours to answer;
   * the (potentially slow) response is built after leaving it, so user
   * callbacks never run inside a critical section. */
  int do_response = 0;
  if (ctx->state == MBUS_STATE_FINISH) {
    if (ctx->crc16 != 0) {
      mbus_flush(mb_context);
    } else if ((ctx->header.devaddr == ctx->conf.devaddr) ||
               (ctx->header.devaddr == 0)) {
      /* devaddr 0 is a broadcast request: execute it, but no response
       * is sent (mbus_send_data suppresses it) */
      ctx->state = MBUS_STATE_RESPONSE;
      do_response = 1;
    } else {
      mbus_flush(mb_context);
    }
  }
  stmbLeaveCriticalSection();

  if (do_response) {
    if (mbus_poll_response(mb_context) == MBUS_OK) {
      mbus_flush(mb_context);
      return MBUS_OK;
    }
    mbus_flush(mb_context);
    return MBUS_ERROR;
  }
  return MBUS_OK;
}

mbus_context_t mbus_device(mbus_t mb_context) {
  if (!mbus_ctx_valid(mb_context))
    return 0;
  return (mbus_context_t)&g_mbusContext[mb_context];
}

mbus_context_t mbus_context(mbus_t mb_context) {
  if (g_mbusContext[mb_context].open)
    return (mbus_context_t)&g_mbusContext[mb_context];
  return 0;
}

mbus_status_t mbus_send_error(mbus_t mb_context, Modbus_ResponseType response) {
  if (!mbus_ctx_valid(mb_context))
    return MBUS_ERROR;
  _stmodbus_context_t *ctx = &g_mbusContext[mb_context];
  ctx->conf.sendbuf[0] = ctx->header.devaddr;
  ctx->conf.sendbuf[1] = ctx->header.func | 0x80;
  ctx->conf.sendbuf[2] = (uint8_t)response;
  return mbus_send_data(mb_context, 4);
}

mbus_status_t mbus_send_data(mbus_t mb_context, uint16_t size) {
  // if size > ( conf.send_sz-2) error
  uint16_t crc32 = 0xFFFF;
  if (!mbus_ctx_valid(mb_context))
    return MBUS_ERROR;
  const _stmodbus_context_t *ctx = &g_mbusContext[mb_context];
  uint8_t *pbuf = ctx->conf.sendbuf;
  /* broadcast requests are executed but not answered */
  if (ctx->header.devaddr == 0)
    return MBUS_OK;
  if (ctx->conf.send == 0 || pbuf == 0 || ctx->conf.sendbuf_sz < (size + 2))
    return MBUS_ERROR;
  for (int i = 0; i < size; i++) {
    crc32 = mbus_crc16(crc32, pbuf[i]);
  }
  pbuf[size++] = crc32 & 0xFF;
  pbuf[size++] = (crc32 >> 8);

  if (ctx->conf.send(mb_context, pbuf, size) != size)
    return MBUS_ERROR;
  return MBUS_OK;
}

mbus_status_t mbus_connect(const mbus_t mb_context, stmbCallBackFunc func,
                           Modbus_ConnectFuncType type) {
#if STMODBUS_COUNT_FUNC > 0
  if (!mbus_ctx_valid(mb_context))
    return MBUS_ERROR;
  _stmodbus_context_t *ctx = &g_mbusContext[mb_context];
  for (int i = 0; i < STMODBUS_COUNT_FUNC; i++) {
    if ((ctx->func[i].code == 0)) {
      ctx->func[i].func = func;
      ctx->func[i].code = (uint8_t)type;
      return MBUS_OK;
    }
  }
#else
  (void)mb_context;
  (void)func;
  (void)type;
#endif
  return MBUS_ERROR;
}

int mbus_proto_address(Modbus_ConnectFuncType func, int *r) {
  int adr = 0;
  *r = 1;
  switch (func) {
  case MBUS_FUNC_WRITE_REG:
  case MBUS_FUNC_WRITE_REGS:
  case MBUS_FUNC_READ_WRITE_MASK_REGS:
  case MBUS_FUNC_READ_WRITE_REGS:
    *r = 0;
    /* fall through */
  case MBUS_FUNC_READ_REGS:
    adr = 40001;
    break;
  case MBUS_FUNC_READ_INPUT_REGS:
    adr = 30001;
    break;
  case MBUS_FUNC_READ_DISCRETE:
    adr = 10001;
    break;
  case MBUS_FUNC_WRITE_COILS:
  case MBUS_FUNC_WRITE_COIL:
    *r = 0;
    /* fall through */
  case MBUS_FUNC_READ_COILS:
    adr = 1;
    break;
  default:
    break;
  }
  return adr;
}

#ifdef __cplusplus
}
#endif
