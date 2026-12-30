/*
 * pico-pxa: commands to a module and its answers, line by line.
 * SPDX-License-Identifier: MIT
 */
#ifndef AT_H
#define AT_H

#include "net.h"

typedef enum { AT_WAITS, AT_OK, AT_ERROR, AT_PROMPT, AT_SENT, AT_NOT_SENT, AT_BUSY, AT_SILENCE } at_answer_t;
extern at_answer_t at_answer;
extern char at_line[200];                       /* the one just read; in at_done(): the last one before the answer */

/* What a kind of module does with what it says: a line that is no answer; the head of data inside a line,
 * at each , and : (the number of bytes that follow, or -1); those bytes */
typedef struct {
    const char *end;                            /* of a command */
    at_answer_t (*line)(char *line);            /* AT_WAITS: it was no answer */
    int32_t (*head)(char *line);                /* or NULL */
    void (*data)(const uint8_t *data, uint32_t n, uint32_t left);
} at_kind_t;
extern const at_kind_t *at_kind;

void at_ask(uint32_t ms, const char *format, ...) __attribute__((format(printf, 2, 3)));       /* sends it, and waits so long */
void at_expect(uint32_t ms);                    /* another answer to the same command */
uint32_t at_more(uint32_t bytes);               /* so many more belong to the data that comes now; what is left then */
bool at_done(void);                             /* reads; the answer is there, or the time is over: at_answer */
void at_read(void);
void at_reset(void);
extern bool at_watch, at_lost;                  /* watch: noise in place of lines means that the module has started anew, at its own
                                                 * speed; lost: so it is, or its lines say so; no answer is waited for any more */
void at_quote(char *to, uint32_t cap, const char *text);        /* with \ before the characters that need one */

typedef enum { AT_FOUND_NOTHING, AT_FOUND_ESP, AT_FOUND_MODEM } at_found_t;
void at_seek(net_wire_t wire);                  /* which module is there, and at which speed: net_facts.speed */
at_found_t at_seek_poll(void);

/* A function that goes on where it waited when it is called again. Its variables are static, and no
 * WAIT stands in a switch of its own. */
#define BEGIN(at) switch (*(at_at = &(at))) { case 0:;
#define WAIT(condition) do { *at_at = __LINE__; __attribute__((fallthrough)); case __LINE__: if (!(condition)) return AT_GOES_ON; } while (0)
#define YIELD do { *at_at = __LINE__; return AT_GOES_ON; case __LINE__:; } while (0)
#define PAUSE(ms) do { pause_ends = net_ms() + (ms); WAIT((int32_t)(net_ms() - pause_ends) >= 0); } while (0)
#define ASK(ms, ...) do { at_ask(ms, __VA_ARGS__); WAIT(at_done()); } while (0)
#define END }

#endif
