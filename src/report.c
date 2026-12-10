/*
 * report.c -- results: kept in memory, sent to the serial port as they
 * happen, printed to the console when the OS is back.
 *
 * One line a result, "KIND test: detail", so a log from a real machine
 * and one from an emulator or an FPGA can be compared with diff.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "acct.h"

static char log_buf[24 * 1024];
static unsigned log_len;
static unsigned n_pass, n_fail;

/* Paula's UART at 9600 8N1, written directly: the console is not ours
 * while the machine is taken, and the serial port is the one output a
 * logging host can catch from any Amiga. */
static int uart_dead;

static void uart_putc(char c)
{
    /* a character is about a millisecond at 9600; a transmitter still
     * not empty after far longer than that is given up on for the rest
     * of the line, and tried again on the next */
    long t = 0;
    while ((rd16(SERDATR) & 0x3000) != 0x3000)    /* TBE and TSRE */
        if (++t == 200000) {
            uart_dead = 1;
            return;
        }
    wr16(SERDAT, 0x100 | (uint8_t)c);
}

static void uart_puts(const char *s)
{
    uart_dead = 0;
    wr16(ADKCON, 0x0800);                 /* UARTBRK off */
    wr16(SERPER, mach.pal ? 368 : 371);   /* colour clock / 9600 - 1 */
    for (; *s && !uart_dead; s++) {
        if (*s == '\n')
            uart_putc('\r');
        uart_putc(*s);
    }
}

void serial_line(const char *s)
{
    uart_puts(s);
    uart_puts("\n");
}

static void emit(const char *kind, const char *test, const char *fmt, va_list ap)
{
    char line[256];
    int n = snprintf(line, sizeof line, "%s %s: ", kind, test);
    if (n < 0 || n >= (int)sizeof line)
        n = 0;
    vsnprintf(line + n, sizeof line - (unsigned)n - 1, fmt, ap);
    strcat(line, "\n");
    uart_puts(line);
    unsigned l = (unsigned)strlen(line);
    if (log_len + l < sizeof log_buf) {
        memcpy(log_buf + log_len, line, l);
        log_len += l;
        log_buf[log_len] = 0;
    }
}

#define EMIT(kind) do { va_list ap; va_start(ap, fmt); emit(kind, test, fmt, ap); va_end(ap); } while (0)

void pass(const char *test, const char *fmt, ...) { n_pass++; EMIT("PASS"); }
void fail(const char *test, const char *fmt, ...) { n_fail++; EMIT("FAIL"); }
void meas(const char *test, const char *fmt, ...) { EMIT("MEAS"); }
void info(const char *test, const char *fmt, ...) { EMIT("INFO"); }

/* Which test is running, to the serial port only: a run that stops
 * somewhere says where. And the background colour, for a machine with
 * no serial cable: each test has its own. */
void progress(const char *name, unsigned n)
{
    static const uint16_t col[] = { 0x400, 0x040, 0x004, 0x440, 0x044, 0x404, 0x840, 0x048,
                                    0x408, 0x480, 0x084, 0x804, 0x444, 0x822, 0x282, 0x228 };
    wr16(COLOR00, col[n % 16]);
    uart_puts("-- running ");
    uart_puts(name);
    uart_puts("\n");
}

void check(int ok, const char *test, const char *fmt, ...)
{
    if (ok) {
        n_pass++;
        EMIT("PASS");
    } else {
        n_fail++;
        EMIT("FAIL");
    }
}

/* The lines that are not PASS first, then the PASS lines; a page at a
 * time, the left mouse button for the next, since a console shows about
 * thirty lines and the serial port may have nothing on it. */
#define ROWS 14                 /* console rows a page, below what is there */
#define COLS 76                 /* characters a row */

static void page_line(const char *s, unsigned n, unsigned *rows)
{
    unsigned need = (n - 1 + COLS - 1) / COLS;
    if (*rows + need > ROWS) {
        printf("-- left mouse button for more --\n");
        fflush(stdout);
        while (lmb())
            ;
        while (!lmb())
            ;
        *rows = 0;
    }
    fwrite(s, 1, n, stdout);
    *rows += need;
}

void report_print(void)
{
    unsigned count = 0;
    for (int want_pass = 0; want_pass < 2; want_pass++) {
        const char *s = log_buf;
        while (*s) {
            const char *e = strchr(s, '\n');
            unsigned n = e ? (unsigned)(e - s + 1) : (unsigned)strlen(s);
            if ((strncmp(s, "PASS", 4) == 0) == want_pass)
                page_line(s, n, &count);
            s += n;
        }
    }
    fflush(stdout);
}

void report_counts(unsigned *np, unsigned *nf)
{
    *np = n_pass;
    *nf = n_fail;
}
