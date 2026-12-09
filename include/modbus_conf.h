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

#ifndef _STMODBUS_CONF_H_
#define _STMODBUS_CONF_H_

#ifdef __cplusplus
extern "C" {
#endif

//-------- <<< Use Configuration Wizard in Context Menu >>> --------------------

// <q>  Use Modbus-RTU
#define STMODBUS_USE_RTU 1
// <q>  Use Modbus-ASCII
#define STMODBUS_USE_ASCII 0
// <q>  Use critical sections (recommended)
#ifndef STMODBUS_USE_CRITICAL_SECTIONS
#define STMODBUS_USE_CRITICAL_SECTIONS 0
#endif
// <o> Count modbus context
// <i> Don't set a lot of count for memory saving
#ifndef STMODBUS_COUNT_CONTEXT
#define STMODBUS_COUNT_CONTEXT 1
#endif

// <o> Count modbus func
// <i> Don't set a lot of count for memory saving
#ifndef STMODBUS_COUNT_FUNC
#define STMODBUS_COUNT_FUNC 0
#endif

// <o> Count modbus coils (discrete output)
// <i> Don't set a lot of count for memory saving
#define STMODBUS_COUNT_COILS 10

// <o> Count modbus discrete (discrete inputs)
// <i> Don't set a lot of count for memory saving
#define STMODBUS_COUNT_DISCRETE 8

// <o> Response buffer size
// <i> Don't set a lot of count for memory saving
#define STMODBUS_MAX_RESPONSE_SIZE 255

// <o> Inter-character timeout in mbus_tickcount() ticks
// <i> Max allowed gap between two bytes of a frame; a longer gap flushes
// <i> the context. For 9600 baud, 3.5 char times ~= 40 ms; divide your
// <i> 40 ms by your tick period (ms) to get this value. Default: 40 ms at 1 ms ticks.
#define STMODBUS_CHAR_TIMEOUT 40

#include "mbutils.h"

#ifdef __cplusplus
}
#endif

#endif // _STMODBUS_CONF_H_
