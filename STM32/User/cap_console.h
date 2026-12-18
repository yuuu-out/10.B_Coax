#ifndef CAP_CONSOLE_H
#define CAP_CONSOLE_H
#include <stdint.h>
void cap_console_init(void);
void cap_console_uart_rx_byte(uint8_t byte);
void cap_console_task(void);
void cap_console_execute(const char *line);
#endif
