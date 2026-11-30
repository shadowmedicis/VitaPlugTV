/*  QEMU user-mode plugin for the "Vita cost model" (scripts/vitaperf.sh): counts the guest's
 *  executed instructions and memory accesses, and writes the counts since the previous mark each
 *  time the guest calls getpid() (the benchmark's frame marker). GPL-3.0-or-later. */
#include <qemu-plugin.h>
#include <glib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

static uint64_t s_insns, s_mem, s_last_insns, s_last_mem;
static FILE *s_out;
/* profile=1: instructions per function (symbol of each translated instruction);
 * pcs=1: executions per guest instruction address (annotated disassembly, scripts/vitaperf.sh) */
static int s_profile, s_pcs;
static GHashTable *s_pc;      /* vaddr -> uint64_t* counter */
static GHashTable *s_funcs;   /* symbol -> uint64_t* counter */
static GMutex s_lock;

static uint64_t *func_counter(const char *sym)
{
	g_mutex_lock(&s_lock);
	uint64_t *c = g_hash_table_lookup(s_funcs, sym);
	if (!c) {
		c = g_new0(uint64_t, 1);
		g_hash_table_insert(s_funcs, g_strdup(sym), c);
	}
	g_mutex_unlock(&s_lock);
	return c;
}

static void tb_trans(qemu_plugin_id_t id, struct qemu_plugin_tb *tb)
{
	const size_t n = qemu_plugin_tb_n_insns(tb);
	qemu_plugin_register_vcpu_tb_exec_inline(tb, QEMU_PLUGIN_INLINE_ADD_U64, &s_insns, n);
	for (size_t i = 0; i < n; i++) {
		struct qemu_plugin_insn *insn = qemu_plugin_tb_get_insn(tb, i);
		qemu_plugin_register_vcpu_mem_inline(insn, QEMU_PLUGIN_MEM_RW, QEMU_PLUGIN_INLINE_ADD_U64, &s_mem, 1);
		if (s_profile) {
			const char *sym = qemu_plugin_insn_symbol(insn);
			qemu_plugin_register_vcpu_insn_exec_inline(insn, QEMU_PLUGIN_INLINE_ADD_U64, func_counter(sym ? sym : "?"), 1);
		}
		if (s_pcs) {
			const uint64_t va = qemu_plugin_insn_vaddr(insn);
			g_mutex_lock(&s_lock);
			uint64_t *cnt = g_hash_table_lookup(s_pc, GSIZE_TO_POINTER(va));
			if (!cnt) {
				cnt = g_new0(uint64_t, 1);
				g_hash_table_insert(s_pc, GSIZE_TO_POINTER(va), cnt);
			}
			g_mutex_unlock(&s_lock);
			qemu_plugin_register_vcpu_insn_exec_inline(insn, QEMU_PLUGIN_INLINE_ADD_U64, cnt, 1);
		}
	}
}

static void on_syscall(qemu_plugin_id_t id, unsigned int vcpu, int64_t num, uint64_t a1, uint64_t a2,
	uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7, uint64_t a8)
{
	if (num != 20)   /* ARM EABI getpid: one frame done */
		return;
	fprintf(s_out, "%llu %llu\n", (unsigned long long)(s_insns - s_last_insns), (unsigned long long)(s_mem - s_last_mem));
	s_last_insns = s_insns;
	s_last_mem = s_mem;
}

static void at_exit(qemu_plugin_id_t id, void *p)
{
	if (s_pcs) {
		GHashTableIter it;
		gpointer k, v;
		g_hash_table_iter_init(&it, s_pc);
		while (g_hash_table_iter_next(&it, &k, &v))
			fprintf(s_out, "P %lx %llu\n", (unsigned long)GPOINTER_TO_SIZE(k), (unsigned long long)*(uint64_t *)v);
	}
	if (s_profile) {
		GHashTableIter it;
		gpointer k, v;
		g_hash_table_iter_init(&it, s_funcs);
		while (g_hash_table_iter_next(&it, &k, &v))
			fprintf(s_out, "F %llu %s\n", (unsigned long long)*(uint64_t *)v, (const char *)k);
	}
	fclose(s_out);
}

QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t *info, int argc, char **argv)
{
	const char *path = "counts.txt";
	for (int i = 0; i < argc; i++)
		if (!strncmp(argv[i], "out=", 4))
			path = argv[i] + 4;
		else if (!strcmp(argv[i], "profile=1"))
			s_profile = 1;
		else if (!strcmp(argv[i], "pcs=1"))
			s_pcs = 1;
	s_pc = g_hash_table_new(g_direct_hash, g_direct_equal);
	s_funcs = g_hash_table_new(g_str_hash, g_str_equal);
	s_out = fopen(path, "w");
	if (!s_out)
		return -1;
	qemu_plugin_register_vcpu_tb_trans_cb(id, tb_trans);
	qemu_plugin_register_vcpu_syscall_cb(id, on_syscall);
	qemu_plugin_register_atexit_cb(id, at_exit, NULL);
	return 0;
}
