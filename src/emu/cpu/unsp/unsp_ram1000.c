// license:GPL-2.0+
// copyright-holders:Segher Boessenkool, Ryan Holtz, David Haywood
/*  u'nSP interpreter for a 0x1000-word work RAM (SunPlus SPG110): unsp.c compiled again with that
 *  constant, execution path only (unsp_execute_ram1000). See unsp.c. */
#define UNSP_RAM_END 0x1000
#define UNSP_EXECUTE unsp_execute_ram1000
#define UNSP_PUBLIC 0
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "unsp.c"
