/* C++ compatibility check: modbus.h must be includable from C++ and the
 * library symbols must link with C linkage (extern "C"). */
#include <modbus.h>
#include <cstring>

int main() {
  Modbus_Conf_t conf;
  memset(&conf, 0, sizeof(conf));
  mbus_t ctx = mbus_open(&conf);
  return ctx == 0;
}
