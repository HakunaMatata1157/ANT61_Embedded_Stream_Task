/* serial.h - interrupt-driven UART driver.
 *
 * Based on the serial module from MTRX2700 Assignment 2 (Group 9). See
 * docs/DESIGN.md for what changed and why. */
#ifndef SERIAL_PORT_HEADER
#define SERIAL_PORT_HEADER

#include <stdint.h>

typedef struct _SerialPort SerialPort;

extern SerialPort CONSOLE_PORT;   /* USART1 on PC4/PC5, through the ST-LINK to the PC */
extern SerialPort LINK_PORT;      /* USART3 on PC10 (TX) and PC11 (RX), to the other board */

void SerialInitialise(uint32_t baud, SerialPort *port);

/* These queue the data and return; they wait only if the queue is full.
 * Do not call them from an interrupt. */
void sendBytes(const uint8_t *data, uint32_t length, SerialPort *port);
void sendString(const char *text, SerialPort *port);

/* Takes one received byte. Returns 0 if there is none. */
uint8_t SerialRead(SerialPort *port, uint8_t *byte);

/* Bytes lost since start-up because they were not read in time. */
uint32_t SerialLostBytes(const SerialPort *port);

#endif
