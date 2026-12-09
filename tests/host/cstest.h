/* Critical-section counters for host tests.
 * Force-included via -include in the Makefile so that modbus.c sees the
 * cs_enter/cs_leave declarations when STMODBUS_USE_CRITICAL_SECTIONS=1. */
#ifndef CSTEST_H
#define CSTEST_H

extern int cs_depth;
extern int cs_max_depth;
extern int cs_calls;

void cs_enter(void);
void cs_leave(void);

#endif /* CSTEST_H */
