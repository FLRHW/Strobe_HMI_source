#ifndef E19_DIAG_H
#define E19_DIAG_H
#define E19_DIAG 29u
#define E21_TIMING 30u
/* counters: valid, CRC, framing, type/length, loss, missing sequence,
 * duplicate/backward, heartbeat timeout. Reasons are first stop triggers. */
enum {D_RX,D_CRC,D_FRAME,D_TYPE,D_LOSS,D_GAP,D_DUP,D_TIMEOUT};
enum {D_NONE,D_HELLO,D_WIRE,D_SEQUENCE,D_UART,D_HEARTBEAT,D_COMMAND,D_CAL,D_FAULT};
#define E19_MAIN_VERSION 0x020003u
#define E19_MAIN_CAPS 7u /* diagnostics, bounded recovery, timing detail */
#endif
