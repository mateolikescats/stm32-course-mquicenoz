/*
 * cmd_parser.h
 * Splits a text line into a command and its arguments. No hardware: it
 * compiles on a PC too. (From Tarea 3, with the Parcial command groups.)
 * Author: Mateo Quiceno Zapata
 */

#ifndef CMD_PARSER_H
#define CMD_PARSER_H

#include <stdbool.h>
#include <stdint.h>

#define CMD_MAX_ARGS 4U /* "led color 255 0 0" and "rtc settime 14:32:10" use 4 */

typedef enum
{
	CMD_HELP,
	CMD_INFO,
	CMD_BLINK,
	CMD_RTC,
	CMD_ACC,
	CMD_LED,
	CMD_I2C,
	CMD_MCO,
	CMD_UNKNOWN
} cmd_id_t;

typedef struct
{
	cmd_id_t id;                     /* which command; CMD_UNKNOWN if not in the table */
	const char *name;                /* the first word, as typed */
	uint8_t argc;                    /* number of arguments after the name */
	const char *argv[CMD_MAX_ARGS];  /* the arguments, each one ending in '\0' */
	bool too_many_args;
} cmd_t;

/* Splits 'line' in place: separators become '\0'. Returns false for an empty line. */
bool cmd_parse(char *line, cmd_t *cmd);

#endif /* CMD_PARSER_H */
