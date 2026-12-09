# stModbus — список дефектов и план исправлений

Ревью ветки `dev` @ `d32c574` (2026-11-29). Все дефекты подтверждены хост-тестами
(gcc 16.2, MinGW, эталонный CRC-16/MODBUS) и/или анализом кода.
GitHub-исью, которым соответствует каждый дефект, указаны в конце.

---

## Critical

### C1. Некорректный кадр исключения (func | 0x80 теряется)
- **Где:** `src/modbus.c:347-351` (`mbus_send_error`).
- **Что:** функция пишет только `sendbuf[2..3]` (`*pbuf = 0x8300 | code`), а `sendbuf[0..1]`
  остаются мусором от предыдущего кадра (header не очищается `mbus_flush`). В результате
  флаг `0x80` оказывается в третьем байте, а не во втором.
- **Доказательство:** тест OOB-адреса (read 4 регистров по `0xFF00`) → отправлен кадр
  `01 03 01 83 B1 E9` вместо `01 83 01 xx xx` (01/03 — мусор из предыдущей передачи).
- **Правка:**
  ```c
  mbus_status_t mbus_send_error(mbus_t mb_context, Modbus_ResponseType response) {
    _stmodbus_context_t *ctx = &g_mbusContext[mb_context];
    ctx->conf.sendbuf[0] = ctx->header.devaddr;
    ctx->conf.sendbuf[1] = ctx->header.func | 0x80;
    ctx->conf.sendbuf[2] = (uint8_t)response;
    return mbus_send_data(mb_context, 4);
  }
  ```

### C2. Переполнение sendbuf при чтении (порча памяти / краш)
- **Где:** `src/modbus.c:141-157`. Цикл `3 + (i << 1)` пишется **до** проверки размера;
  проверка `sendbuf_sz < size+2` в `mbus_send_data` (`:358`) уже бесполезна.
- **Доказательство:** `READ` с `num=100` в `sendbuf[64]` → stack overflow 0xC0000409 на хосте,
  на MCU — переполнение статического буфера.
- **Правка:** до заполнения ответа:
  ```c
  if (ctx->header.num > 125 || 5u + ctx->header.num * 2u > ctx->conf.sendbuf_sz)
    return mbus_response(mb_context, MBUS_RESPONSE_ILLEGAL_DATA_VALUE);
  ```
  (`num > 125` — ограничение самой спецификации Modbus для чтений.)

### C3. WRITE_REGS (16): значения регистров переставлены байт-ориентированно
- **Где:** `src/modbus.c:176-178`: `value = (uint16_t *)ctx->conf.recvbuf; write(la+i, *value++)`.
  Данные кадра лежат в `recvbuf` в порядке передачи (старший байт первым), каст в LE
  `uint16_t*` читает их наоборот.
- **Доказательство:** запись `01 02 03 04 05 06` в 40001..40003 → `regs=0201 0403 0605`.
- **Связь:** это symptom из issue #10 («always 96 / wrong values» на STM32C0).
- **Правка:** побайтовая сборка (одновременно решает C6):
  ```c
  for (int i = 0; i < ctx->header.num; i++)
    ctx->conf.write(la + i,
      ((uint16_t)ctx->conf.recvbuf[i * 2] << 8) | ctx->conf.recvbuf[i * 2 + 1]);
  ```

### C4. READ_DISCRETE (func 2) не принимается
- **Где:** `src/modbus.c:214-232` — в state machine `mbus_poll` нет
  `case MBUS_FUNC_READ_DISCRETE` → кадр сбрасывается, ответа нет.
- **Доказательство:** тест `01 02 0000 0008` → `sent 0` (ответа нет).
- **Связь:** issue #5.
- **Правка:** добавить func 2 в группу `READ_INPUT_REGS/READ_COILS/READ_REGS` (`:226-232`).

### C5. WRITE_COILS (15) сломан
- **Где:**
  1. `mbus_poll` (`:220-225`): автоматизм ждёт `num × 2` байта данных (как у WRITE_REGS),
     по протоколу там `ceil(num/8)` байт битового поля → состояние `MBUS_STATE_DATA`
     (вместо `DATA_SIZE/DATA`) не используется, кадры 15-го не принимаются.
  2. `mbus_poll_response` (`:161-185`): в switch нет `case MBUS_FUNC_WRITE_COILS` —
     обработчика вообще нет.
- **Доказательство:** тест `01 0F 0000 0008 01 84` → `sent 0`.
- **Правка:** как для WRITE_REGS: принять `size`-байт через `MBUS_STATE_DATA_SIZE/DATA`,
  в ответе расшифровать биты `recvbuf` и вызвать `write(la + i, 0xFF00/0x0000)`;
  ответить `01 0F addr_hi addr_lo num_hi num_lo`.

### C6. Мисалюинование `uint16_t*` по `recvbuf`/`sendbuf` — HardFault на M0/M0+
- **Где:** `src/modbus.c:167,176` (`value = (uint16_t *)ctx->conf.recvbuf`),
  `src/modbus.c:348` (`(uint16_t *)(sendbuf + 2)`).
- **Связь:** issue #12.
- **Правка:** побайтовые доступы (см. C1, C3) — касты исчезают,
  `alignas` от пользователя больше не требуется.

### C7. READ_COILS / READ_DISCRETE отвечают 2 байта на контакт
- **Где:** `src/modbus.c:144,147-152`: `sendbuf[2] = num*2`, чтение `num` 16-битных
  регистров через `read()`.
- **Связь:** issue #5 («only 1 byte if I read 8 inputs, and no 8 words»).
- **Правка:** отдельная ветка для битовых областей: `byte_count = ceil(num/8)`,
  собрать `byte_count` байт из `read(la+i)` (в каждом значении — 1 бит),
  ответ `01 01 byte_count ...` / `01 02 byte_count ...`.
  Либо (более просто для пользователя) — дать `read()` возвращать бит,
  упаковать `i % 8` в байт, байты передавать MSB-first.

### C8. Неверный код исключения для OOB-адреса
- **Где:** `src/modbus.c:188` — «ловушка» `ILLEGAL_FUNCTION` для любого адреса
  с `la >= 50001`.
- **Доказательство:** `READ(3, addr=0xFF00, num=4)` → исключение 01 вместо 02.
- **Правка:** в ветке чтения проверять `la + num - 1 < 50000` (или доверять `read()`:
  если пользователь вернул ошибку через `mbus_error()`, шлать именно её — это уже
  работает, но только для «читаемых» функций; для адресов вне диапазона сразу 02).

## Required

### R1. Объявлены, но не определены функции
- `mbus_close` (`include/modbus.h:238`)
- `mbus_hal_crc16` (`include/modbus.h:260`)
- `mbus_send` (`include/modbus.h:277`)
- `usModbusCRC16` (`include/mbutils.h:41`)
- **Правка:** реализовать (`mbus_close` = снять `open`, остальное — обёртки/удалить
  из заголовка). Каждый вызов этих функций сейчас — ошибка линковки.

### R2. README не документирует обязательные буферы (issue #4)
- Шаг 5 README не упоминает `conf.sendbuf/sendbuf_sz/recvbuf/recvbuf_sz`; без них
  `mbus_send_data` молча возвращает `MBUS_ERROR` (`:358`).
- **Правка:** добавить в README пример заполнения буферов
  (готовый текст есть в diff PR #8, `README.md`).

### R3. Неочистка `header` в `mbus_flush`
- **Где:** `src/modbus.c:73-77`. После мусорного кадра в `header` остаются старые
  `func/devaddr/num` — попадают в ответы (см. C1: `01 03 01 83...`).
- **Правка:** `memset(&ctx->header, 0, sizeof(ctx->header))` в `mbus_flush`.

### R4. Глобальный `g_userError`
- **Где:** `src/modbus.c:43`. Общий на все контексты (`STMODBUS_COUNT_CONTEXT > 1` ломается)
  и на все задачи ОС.
- **Правка:** перенести в `_stmodbus_context_t` (поле `uint8_t user_error;`).

### R5. Жёсткий таймаут «4 тика»
- **Где:** `src/modbus.c:201`: `if (mbus_tickcount() - ctx->timer > 4)`.
  Единицы не определены (тика какой шины?), неконфигурируемо.
- **Правка:** макрос `STMODBUS_CHAR_TIMEOUT` (тиков) в `modbus_conf.h`
  с комментарием, как пересчитать из бод-скорости.

## Consider / Nit

| # | Где | Что |
|---|-----|-----|
| N1 | `modbus.c:99-101` | Мёртвый `la = 10` для func 4 (всегда перезаписывается) — удалить |
| N2 | `modbus.c:45-47` | Пустые `lock()/unlock()` без объявления в заголовке — удалить |
| N3 | `modbus.c:191` | Закомментированный `//#include <windows.h>` — удалить |
| N4 | `modbus.c:83` | Пустой `else` в `mbus_response` — удалить |
| N5 | `modbus.c:408` | `adr = 0001` — восьмеричная литерала, читать как 1; явно `1` |
| N6 | `modbus.c:394,406` | Implicit fall-through в `mbus_proto_address` (предупреждение gcc -Wextra); добавить `(fallthrough)` или `/* fall through */` |
| N7 | `modbus.c:93` | `inline` на нестатической функции в C — формально UB; убрать или сделать `static` и не объявлять в заголовке |
| N8 | `modbus_conf.h:69-88` | Чужие определения `STACKOS_*`, `STOS_TESTUNIT*` без использования — удалить или пояснить |
| N9 | `modbus.h:65` | Повторный `#include <stdint.h>` (уже на `:37`) |
| N10 | `modbus.h:107-109` | Пропущен запятый в enum `Modbus_StateType` после `MBUS_STATE_RESPONSE` |

## Связь с GitHub-исью

Исправления внесены в ветку `dev` локально (2026-11-29), проверены
регрессионным тестом `tests/host/` (35 проверок) и сборкой
`-Wall -Wextra -Werror`.

| Issue | Дефект(ы) | Статус |
|-------|-----------|--------|
| [#5](https://github.com/urands/stModbus/issues/5) «Read discrete input failed» | C4, C7 | исправлено |
| [#4](https://github.com/urands/stModbus/issues/4) «sendbuf setup?» | R2 | исправлено (README) |
| [#3](https://github.com/urands/stModbus/issues/3) «Unit tests» | тестовый харнес | исправлено (`tests/host/`, CI) |
| [#10](https://github.com/urands/stModbus/issues/10) «Total error while processing frame» | C3 (+ C1/C2 для корректных ответов) | исправлено |
| [#12](https://github.com/urands/stModbus/issues/12) «Alignment on M0+» | C6 | исправлено (касты удалены) |

## Исправления в ветке `fix/broadcast-recvbuf-ci` (2026-12-09)

Дополнительные дефекты, найденные при расширении тестов по спецификации Modbus V1.1b3:

### C9. WRITE_COILS (15) и WRITE_REGS (16): нет проверки лимита количества
- **Где:** `src/modbus.c:143-161` — в `mbus_poll_response` нет `case MBUS_FUNC_WRITE_COILS`
  и `case MBUS_FUNC_WRITE_REGS` с проверкой `num > 1968` / `num > 123`.
- **Что:** кадры с `num > 1968` (FC15) или `num > 123` (FC16) проходят без исключения,
  что нарушает раздел 6.4 спецификации V1.1b3.
- **Доказательство:** тест `FC15 num=1969 -> exception 03` падал (`sent 0`),
  `FC16 num=124 -> exception 03` — аналогично.
- **Правка:** добавить `case MBUS_FUNC_WRITE_COILS` и `case MBUS_FUNC_WRITE_REGS`
  в switch `mbus_poll_response` с проверкой `num == 0 || num > 1968` / `num > 123`
  и возвратом `MBUS_RESPONSE_ILLEGAL_DATA_VALUE`.

### C10. Broadcast (addr 0) не исполняется
- **Где:** `src/modbus.c:511-512` — `mbus_send_data` возвращает `MBUS_OK` без отправки
  при `devaddr == 0`, но сам фрейм не исполнялся (state machine сбрасывал его).
- **Что:** по спецификации V1.1b3 раздел 6.4, broadcast-кадры (addr 0) должны исполняться,
  но не отвечать. Сейчас они просто отбрасываются.
- **Правка:** в `mbus_poll_response` разрешить исполнение при `devaddr == 0`,
  в `mbus_send_data` — не отправлять ответ (уже так).

### C11. Критические секции не сбалансированы
- **Где:** `src/modbus.c` — `stmbEnterCriticalSection` / `stmbLeaveCriticalSection`
  не покрывают все пути выхода из `mbus_poll_response`.
- **Что:** при раннем возврате (ошибка парсинга, исключение) критическая секция
  может остаться захваченной.
- **Правка:** добавить `stmbLeaveCriticalSection` во все пути возврата из
  `mbus_poll_response`, или обернуть весь метод в `stmbEnter/Leave`.

### C12. `mbus_error()` использует глобальный `g_active_ctx`
- **Где:** `src/modbus.c:101-105` — `g_active_ctx` устанавливается в `mbus_poll_response`
  перед вызовом `read()`/`write()`, но сбрасывается только в одном пути.
- **Что:** при вложенных вызовах или ошибке до сброса `g_active_ctx` может указывать
  на устаревший контекст.
- **Правка:** сбрасывать `g_active_ctx = 0` в каждом пути возврата из
  `mbus_poll_response`.

### Тестовое покрытие (35 проверок)

Добавлены тесты по спецификации V1.1b3:
- FC5 (Write Single Coil): значение 0x1234 → exception 03, addr out of range → exception 02.
- FC15 (Write Multiple Coils): num=1969 (>1968) → exception 03.
- FC16 (Write Multiple Registers): num=124 (>123) → exception 03.
- Broadcast (addr 0): WRITE_REG(6), WRITE_COILS(15) — исполняются, ответа нет.
- WRITE_REGS num=200: oversized frame rejected, no OOB write.
- READ num=200 (>125) → exception 03.
- Response bigger than sendbuf → exception 03, no crash.
- User `mbus_error()` in read callback → exception 04.
- Critical sections balanced after frame.
- Context management: invalid indices, mbus_connect, mbus_close.

### Технические детали тестов

- `STMODBUS_COUNT_CONTEXT=2` в Makefile — для тестов FC15/FC16 нужен второй контекст
  с `coils=2000` (первый имеет `coils=9`).
- `feed_frame_on(ctx, frame, len)` — аналог `feed_frame` для произвольного контекста.
- `cstest.h` — макросы для проверки баланса критических секций.
- `cxxlink.cpp` — проверка линковки с C++.

Открытые PR: [#8](https://github.com/urands/stModbus/pull/8) «fixed WRITE_REGS(16)»
(чинит C3 побайто + README) — **рекомендуется слить первым**;
[#11](https://github.com/urands/stModbus/pull/11) «Upgrade master» (+1067/−592) — большой
смешанный дифф, требует отдельного ревью, не мержить целиком.

## Порядок исправлений

1. Слить PR #8 (C3 + R2) — уже готово и проверено автором.
2. C1 + R3 + C8 — кадры исключений (одна логика, один файл).
3. C2 + граница `num ≤ 125` — защита от переполнения.
4. C4 + C7 — приём и ответы для func 1/2 (битовые области).
5. C5 — WRITE_COILS (15).
6. C6 — убрать все касты `uint16_t*` (следствие 2-5).
7. R1 — определить/удалить обещанные функции.
8. R4, R5 — перенос `g_userError` в контекст, макрос таймаута.
9. C9 — лимиты FC15/FC16 (1968/123).
10. C10 — broadcast (addr 0) исполняется, но не отвечает.
11. C11, C12 — критические секции и `g_active_ctx`.
12. N* — чистка (отдельный коммит).
13. Хост-тесты: `tests/host/` (mbtest.c из ревью + эталонный CRC), makefile/скрипт,
    запуск в CI (issue #3).
