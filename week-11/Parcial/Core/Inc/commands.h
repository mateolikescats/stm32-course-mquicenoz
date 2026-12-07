/*
 * commands.h
 * What each command does (the rubric commands of the Parcial).
 * Author: Mateo Quiceno Zapata
 */

#ifndef COMMANDS_H
#define COMMANDS_H

#include <stddef.h>
#include <stdbool.h>
#include "cmd_parser.h"
#include "accel.h"

/* Runs 'cmd' and writes the answer (one line, no line ending) into 'reply'. */
void commands_execute(const cmd_t *cmd, char *reply, size_t reply_size);

/* "acc dump": call with each full buffer. Sends the lines that fit now.
   true = not finished, keep the buffer; false = give it back (accel_Release). */
bool commands_DumpStep(const acc_block_t *block);
bool commands_DumpBusy(void); /* a dump is being printed: main skips the OLED so the UART keeps up */

#endif /* COMMANDS_H */
