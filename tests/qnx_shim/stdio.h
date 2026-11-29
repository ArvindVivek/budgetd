/* qnx_shim: stdio.h, the subset the probes and target/qnx use. */
#ifndef QNX_SHIM_STDIO_H
#define QNX_SHIM_STDIO_H

#include <stddef.h>

typedef struct __shim_file FILE;
extern FILE *stdin;
extern FILE *stdout;
extern FILE *stderr;

int printf(const char *fmt, ...);
int fprintf(FILE *f, const char *fmt, ...);
int snprintf(char *buf, size_t n, const char *fmt, ...);
int vprintf(const char *fmt, __builtin_va_list ap);
int vfprintf(FILE *f, const char *fmt, __builtin_va_list ap);
int vsnprintf(char *buf, size_t n, const char *fmt, __builtin_va_list ap);
int fflush(FILE *f);
int fputs(const char *s, FILE *f);
int puts(const char *s);
char *fgets(char *s, int n, FILE *f);
FILE *fopen(const char *path, const char *mode);
int fclose(FILE *f);
void perror(const char *s);

#endif
