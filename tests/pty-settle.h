/* Know when a program on a pseudo-terminal has finished its input, without
 * a pause: it has read everything sent to it and now waits for more.
 * A lone Esc is the exception: the program waits a moment for the rest of a
 * sequence, so wait for what Esc does on the screen instead. */
#ifndef PTY_SETTLE_H
#define PTY_SETTLE_H

#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

static inline bool pty_proc(pid_t pid, const char *name, char *out, size_t cap)
{
	char path[160];
	snprintf(path, sizeof(path), "/proc/%d/%s", (int)pid, name);
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	ssize_t n = fd < 0 ? -1 : read(fd, out, cap - 1);
	if (fd >= 0)
		close(fd);
	out[n > 0 ? n : 0] = '\0';
	return n > 0;
}

/* Every byte the program has read so far. Take this before sending. */
static inline unsigned long long pty_bytes_read(pid_t pid)
{
	char text[512];
	const char *at = pty_proc(pid, "io", text, sizeof(text)) ? strstr(text, "rchar: ") : NULL;
	return at ? strtoull(at + 7, NULL, 10) : 0;
}

/* The program has read up to `target` bytes, runs no command of its own and
 * sleeps until more input comes. */
static inline bool pty_settled(pid_t pid, unsigned long long target)
{
	char where[128], tasks[64], child[16];
	snprintf(tasks, sizeof(tasks), "task/%d/children", (int)pid);
	return !pty_proc(pid, tasks, child, sizeof(child)) && pty_bytes_read(pid) >= target && pty_proc(pid, "wchan", where, sizeof(where)) &&
		(strstr(where, "poll") || strstr(where, "wait_woken") || strstr(where, "select"));
}

#endif
