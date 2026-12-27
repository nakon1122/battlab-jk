#pragma once
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#ifdef S3
#define UART 0x60000000
#else
#define UART 0x3FF40000
#endif
static inline unsigned cc(){unsigned c;__asm__ volatile("rsr %0,ccount":"=a"(c));return c;}
static void out(const char*f,...){char b[256];va_list a;va_start(a,f);vsnprintf(b,256,f,a);va_end(a);for(char*p=b;*p;p++)*(volatile uint32_t*)UART=*p;}
